/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "dialog_ai_schematic_review.h"

#include <algorithm>
#include <connection_graph.h>
#include <erc/erc_settings.h>
#include <kicad_curl/kicad_curl_easy.h>
#include <marker_base.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <sch_line.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <template_fieldnames.h>
#include <title_block.h>

#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>


DIALOG_AI_SCHEMATIC_REVIEW::DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Schematic Review" ),
                     wxDefaultPosition, wxSize( 600, 500 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent ),
        m_contextLoaded( false )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    // Chat display area
    m_chatDisplay = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                    wxDefaultPosition, wxDefaultSize,
                                    wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );

    wxFont monoFont( 10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
    m_chatDisplay->SetFont( monoFont );
    m_chatDisplay->SetValue( _( "Click \"Load Schematic Context\" to begin.\n"
                                "Then try commands: find <ref>, net <name>, pin <ref> <num>, "
                                "help, summary\n" ) );
    m_chatDisplay->SetMinSize( wxSize( -1, 250 ) );

    mainSizer->Add( m_chatDisplay, 1, wxEXPAND | wxALL, 10 );

    // Input area
    wxBoxSizer* inputSizer = new wxBoxSizer( wxHORIZONTAL );

    m_inputBox = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                 wxDefaultPosition, wxDefaultSize,
                                 wxTE_PROCESS_ENTER );
    m_inputBox->SetHint( _( "Type a command (help for list)..." ) );
    inputSizer->Add( m_inputBox, 1, wxEXPAND | wxRIGHT, 5 );

    m_sendBtn = new wxButton( this, wxID_ANY, _( "Send" ) );
    inputSizer->Add( m_sendBtn, 0, wxEXPAND );

    mainSizer->Add( inputSizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10 );

    // Bottom buttons
    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );

    m_analyzeBtn = new wxButton( this, wxID_ANY, _( "Load Schematic Context" ) );
    m_analyzeBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onAnalyzeClicked, this );
    buttonSizer->Add( m_analyzeBtn, 0, wxRIGHT, 10 );

    wxButton* jsonBtn = new wxButton( this, wxID_ANY, _( "Show JSON" ) );
    jsonBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        if( !m_contextLoaded )
            appendChat( _( "AI" ), _( "Context not loaded. Click \"Load Schematic Context\" first." ) );
        else
            appendChat( _( "JSON" ), buildSchematicContextJson() );
    } );
    buttonSizer->Add( jsonBtn, 0, wxRIGHT, 10 );

    m_settingsBtn = new wxButton( this, wxID_ANY, _( "Settings" ) );
    m_settingsBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onSettingsClicked, this );
    buttonSizer->Add( m_settingsBtn, 0, wxRIGHT, 10 );

    wxButton* closeBtn = new wxButton( this, wxID_CLOSE, _( "Close" ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        EndModal( wxID_CLOSE );
    } );
    buttonSizer->Add( closeBtn, 0 );

    mainSizer->Add( buttonSizer, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    // Events
    m_sendBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onSendClicked, this );
    m_inputBox->Bind( wxEVT_TEXT_ENTER, &DIALOG_AI_SCHEMATIC_REVIEW::onInputEnter, this );

    loadSettings();

    SetSizer( mainSizer );
    Layout();
    m_inputBox->SetFocus();

    finishDialogSettings();
}


DIALOG_AI_SCHEMATIC_REVIEW::~DIALOG_AI_SCHEMATIC_REVIEW()
{
}


void DIALOG_AI_SCHEMATIC_REVIEW::appendChat( const wxString& aRole, const wxString& aMessage )
{
    m_chatDisplay->AppendText( wxString::Format( wxT( "%s> %s\n\n" ), aRole, aMessage ) );
}


void DIALOG_AI_SCHEMATIC_REVIEW::rebuildContextCache()
{
    m_symbolCache.clear();
    m_netCache.clear();

    SCHEMATIC& sch = m_frame->Schematic();
    SCH_SHEET_LIST sheetList = sch.Hierarchy();

    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_SYMBOL_T )
                continue;

            SCH_SYMBOL* sym = static_cast<SCH_SYMBOL*>( item );

            wxString ref = sym->GetField( FIELD_T::REFERENCE )->GetText();
            wxString key = ref.Upper();

            // For power symbols, use value as the key (e.g. "VCC", "GND")
            if( ref.StartsWith( wxT( "#PWR" ) ) )
                key = sym->GetField( FIELD_T::VALUE )->GetText().Upper();

            CachedSymbol cached;
            cached.ref       = ref;
            cached.value     = sym->GetField( FIELD_T::VALUE )->GetText();
            cached.footprint = sym->GetField( FIELD_T::FOOTPRINT )->GetText();
            cached.libId     = sym->GetSymbolIDAsString();
            cached.sheet     = sheetPath.GetPageNumber();
            cached.unitCount = sym->GetUnitCount();

            for( SCH_PIN* pin : sym->GetPins( &sheetPath ) )
            {
                CachedPin cp;
                cp.number = pin->GetNumber();
                cp.name   = pin->GetName();
                cp.type   = pin->GetElectricalTypeName();
                cp.net    = pin->GetDefaultNetName( sheetPath );
                cached.pins.push_back( cp );

                // Add to net cache
                m_netCache[cp.net].name = cp.net;
                m_netCache[cp.net].pins.push_back( cp );
                m_netCache[cp.net].pinsByRef[key].push_back( cp );
            }

            m_symbolCache[key] = cached;
        }
    }

    m_contextLoaded = true;
}


void DIALOG_AI_SCHEMATIC_REVIEW::onAnalyzeClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    rebuildContextCache();

    wxString msg;
    msg.Printf( _( "Schematic context loaded.\n"
                   "%d symbols, %d nets indexed.\n"
                   "Try: find <ref>, net <name>, pin <ref> <num>, help, summary" ),
                static_cast<int>( m_symbolCache.size() ),
                static_cast<int>( m_netCache.size() ) );
    appendChat( _( "AI" ), msg );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleHelp() const
{
    return _( "Available commands:\n"
              "  find <ref>     — Show component details and pin connections\n"
              "  net <name>     — Show all connections on a net\n"
              "  pin <ref> <num> — Show a specific pin's details\n"
              "  summary        — Show schematic overview\n"
              "  json           — Output full JSON context\n"
              "  clear          — Clear display\n"
              "  help           — Show this help" );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleSummary() const
{
    SCHEMATIC& sch = m_frame->Schematic();
    SCH_SHEET_LIST sheetList = sch.Hierarchy();

    int totalSyms = 0, totalWires = 0, totalPins = 0;
    for( const SCH_SHEET_PATH& sp : sheetList )
    {
        SCH_SCREEN* sc = sp.LastScreen();
        if( !sc ) continue;
        for( SCH_ITEM* item : sc->Items() )
        {
            switch( item->Type() )
            {
            case SCH_SYMBOL_T:
                totalSyms++;
                totalPins += static_cast<int>(
                        static_cast<SCH_SYMBOL*>( item )->GetPins().size() );
                break;
            case SCH_LINE_T:
                if( static_cast<SCH_LINE*>( item )->GetLayer() == LAYER_WIRE )
                    totalWires++;
                break;
            default: break;
            }
        }
    }

    return wxString::Format(
            _( "Schematic overview:\n"
               "  Sheets:  %d\n"
               "  Symbols: %d (%d cached)\n"
               "  Pins:    %d\n"
               "  Wires:   %d\n"
               "  Nets:    %d" ),
            static_cast<int>( sheetList.size() ),
            totalSyms,
            static_cast<int>( m_symbolCache.size() ),
            totalPins,
            totalWires,
            static_cast<int>( m_netCache.size() ) );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleFind( const wxString& aRef ) const
{
    auto it = m_symbolCache.find( aRef.Upper() );
    if( it == m_symbolCache.end() )
        return wxString::Format( _( "Symbol '%s' not found." ), aRef );

    const CachedSymbol& s = it->second;

    wxString result;
    result.Printf( wxT( "%s: %s\n  Footprint: %-30s  Lib: %s\n  Sheet: %-8s  Pins: %d" ),
                   s.ref, s.value, s.footprint.IsEmpty() ? _( "(none)" ) : s.footprint,
                   s.libId, s.sheet, static_cast<int>( s.pins.size() ) );

    result += wxT( "\n\n  Pin connections:" );
    for( const CachedPin& p : s.pins )
    {
        result += wxString::Format( wxT( "\n    %-6s %-20s [%s] → %s" ),
                                    p.number, p.name, p.type, p.net );
    }

    return result;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleNet( const wxString& aNetName ) const
{
    auto it = m_netCache.find( aNetName );
    if( it == m_netCache.end() )
        return wxString::Format( _( "Net '%s' not found." ), aNetName );

    const CachedNet& n = it->second;

    wxString result;
    const int maxShow = 30;
    int shown = 0;

    result.Printf( _( "Net %s: %d pins" ),
                   n.name, static_cast<int>( n.pins.size() ) );

    // Show connections grouped by reference
    for( const auto& [ref, pins] : n.pinsByRef )
    {
        if( shown >= maxShow ) break;

        // Use display name (try to find cached symbol for value)
        wxString displayRef = ref;
        auto symIt = m_symbolCache.find( ref );
        if( symIt != m_symbolCache.end() && !symIt->second.value.IsEmpty() )
            displayRef = symIt->second.ref;

        for( const CachedPin& p : pins )
        {
            if( shown >= maxShow ) break;
            result += wxString::Format( wxT( "\n    %s.%-4s %-16s [%s]" ),
                                        displayRef, p.number, p.name, p.type );
            shown++;
        }
    }

    if( shown < static_cast<int>( n.pins.size() ) )
        result += wxString::Format( wxT( "\n    ... (%d more pins)" ),
                                    static_cast<int>( n.pins.size() ) - shown );

    return result;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handlePin( const wxString& aRef, const wxString& aPinNum ) const
{
    auto it = m_symbolCache.find( aRef.Upper() );
    if( it == m_symbolCache.end() )
        return wxString::Format( _( "Symbol '%s' not found." ), aRef );

    const CachedSymbol& s = it->second;

    for( const CachedPin& p : s.pins )
    {
        if( p.number == aPinNum )
            return wxString::Format( wxT( "%s Pin %s:\n"
                                          "  Name: %s\n"
                                          "  Type: %s\n"
                                          "  Net:  %s" ),
                                     s.ref, p.number, p.name, p.type, p.net );
    }

    return wxString::Format( _( "Pin %s not found on %s." ), aPinNum, s.ref );
}


// ---- LLM API ----

void DIALOG_AI_SCHEMATIC_REVIEW::loadSettings()
{
    wxFileName cfgFile( wxStandardPaths::Get().GetUserConfigDir(), wxT( "kicad_ai_settings.json" ) );
    cfgFile.AppendDir( wxT( "kicad" ) );

    if( !cfgFile.FileExists() )
    {
        m_apiEndpoint = wxT( "https://api.openai.com/v1/chat/completions" );
        m_apiModel    = wxT( "gpt-4o" );
        m_apiKey.Clear();
        return;
    }

    wxFile file( cfgFile.GetFullPath() );
    wxString content;
    if( file.ReadAll( &content ) )
    {
        try
        {
            nlohmann::json j = nlohmann::json::parse( content.ToStdString() );
            m_apiEndpoint = wxString::FromUTF8( j.value( "endpoint", "https://api.openai.com/v1/chat/completions" ) );
            m_apiModel    = wxString::FromUTF8( j.value( "model", "gpt-4o" ) );
            m_apiKey      = wxString::FromUTF8( j.value( "api_key", "" ) );
        }
        catch( ... )
        {
            m_apiEndpoint = wxT( "https://api.openai.com/v1/chat/completions" );
            m_apiModel    = wxT( "gpt-4o" );
        }
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::saveSettings()
{
    nlohmann::json j;
    j["endpoint"] = m_apiEndpoint.ToStdString();
    j["model"]    = m_apiModel.ToStdString();
    j["api_key"]  = m_apiKey.ToStdString();

    wxFileName cfgFile( wxStandardPaths::Get().GetUserConfigDir(), wxT( "kicad_ai_settings.json" ) );
    cfgFile.AppendDir( wxT( "kicad" ) );
    cfgFile.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    wxFile file( cfgFile.GetFullPath(), wxFile::write );
    file.Write( wxString::FromUTF8( j.dump( 2 ) ) );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onSettingsClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    wxDialog dlg( this, wxID_ANY, _( "AI API Settings" ), wxDefaultPosition, wxSize( 450, 220 ) );
    wxBoxSizer* sz = new wxBoxSizer( wxVERTICAL );

    wxFlexGridSizer* grid = new wxFlexGridSizer( 2, 5, 10 );
    grid->AddGrowableCol( 1 );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Endpoint:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* epCtrl = new wxTextCtrl( &dlg, wxID_ANY, m_apiEndpoint );
    grid->Add( epCtrl, 1, wxEXPAND );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "Model:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* mdCtrl = new wxTextCtrl( &dlg, wxID_ANY, m_apiModel );
    grid->Add( mdCtrl, 1, wxEXPAND );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Key:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* keyCtrl = new wxTextCtrl( &dlg, wxID_ANY, m_apiKey, wxDefaultPosition,
                                          wxDefaultSize, wxTE_PASSWORD );
    grid->Add( keyCtrl, 1, wxEXPAND );

    sz->Add( grid, 0, wxEXPAND | wxALL, 10 );

    wxBoxSizer* btnSz = new wxBoxSizer( wxHORIZONTAL );
    wxButton* saveBtn = new wxButton( &dlg, wxID_OK, _( "Save" ) );
    btnSz->Add( saveBtn, 0, wxRIGHT, 10 );
    btnSz->Add( new wxButton( &dlg, wxID_CANCEL, _( "Cancel" ) ), 0 );
    sz->Add( btnSz, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    dlg.SetSizer( sz );
    if( dlg.ShowModal() == wxID_OK )
    {
        m_apiEndpoint = epCtrl->GetValue().Strip();
        m_apiModel    = mdCtrl->GetValue().Strip();
        m_apiKey      = keyCtrl->GetValue().Strip();
        saveSettings();
        appendChat( _( "AI" ), _( "Settings saved." ) );
    }
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildSchematicContextSummary() const
{
    SCHEMATIC& sch = m_frame->Schematic();
    SCH_SHEET_LIST sheetList = sch.Hierarchy();

    wxString summary;
    summary.Printf( _( "Schematic: %s\n"
                       "Sheets: %d, Symbols: %d, Nets: %d\n\n" ),
                    sch.GetFileName(),
                    static_cast<int>( sheetList.size() ),
                    static_cast<int>( m_symbolCache.size() ),
                    static_cast<int>( m_netCache.size() ) );

    summary += _( "--- Symbols ---\n" );
    int count = 0;
    for( const auto& [key, s] : m_symbolCache )
    {
        if( count++ >= 100 ) { summary += _( "... (truncated)\n" ); break; }
        summary += wxString::Format( wxT( "%s: %s, %d pins, fp=%s, lib=%s\n" ),
                                     s.ref, s.value,
                                     static_cast<int>( s.pins.size() ),
                                     s.footprint, s.libId );
    }

    summary += _( "\n--- Nets ---\n" );
    count = 0;
    for( const auto& [name, net] : m_netCache )
    {
        if( count++ >= 50 ) { summary += _( "... (truncated)\n" ); break; }
        summary += wxString::Format( wxT( "%s: %d pins → " ), name,
                                     static_cast<int>( net.pins.size() ) );
        int pc = 0;
        for( const auto& [ref, pins] : net.pinsByRef )
        {
            for( const CachedPin& cp : pins )
            {
                if( pc++ >= 10 ) break;
                wxString dr = m_symbolCache.count( ref ) ?
                        m_symbolCache.at( ref ).ref : ref;
                summary += wxString::Format( wxT( "%s.%s " ), dr, cp.number );
            }
            if( pc >= 10 ) break;
        }
        summary += wxT( "\n" );
    }

    return summary;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::callLlmApi( const wxString& aUserMessage )
{
    if( m_apiKey.IsEmpty() )
        return _( "API key not configured. Click Settings to set your API key." );

    if( !m_contextLoaded )
        return _( "Load schematic context first (click \"Load Schematic Context\")." );

    wxString systemPrompt = _( "You are a PCB schematic analysis assistant. "
                               "Analyze the following schematic data and answer questions about it." );

    nlohmann::json request;
    request["model"]       = m_apiModel.ToStdString();
    request["temperature"] = 0.3;
    request["max_tokens"]  = 2000;
    request["messages"]    = nlohmann::json::array();
    request["messages"].push_back( {
            { "role", "system" },
            { "content", systemPrompt.ToStdString()
                    + "\n\n" + buildSchematicContextSummary().ToStdString() }
    } );
    request["messages"].push_back( {
            { "role", "user" },
            { "content", aUserMessage.ToStdString() }
    } );

    std::string requestBody = request.dump();

    KICAD_CURL_EASY curl;
    curl.SetURL( m_apiEndpoint.ToStdString() );
    curl.SetHeader( "Content-Type", "application/json" );
    curl.SetHeader( "Authorization", "Bearer " + m_apiKey.ToStdString() );
    curl.SetPostFields( requestBody );
    curl.SetTimeout( 60 );

    int result = curl.Perform();
    if( result != 0 )
        return wxString::Format( _( "API request failed: %s" ), curl.GetErrorText( result ) );

    int httpCode = curl.GetResponseStatusCode();
    if( httpCode != 200 )
        return wxString::Format( _( "API error (HTTP %d):\n%s" ),
                                 httpCode,
                                 wxString::FromUTF8( curl.GetBuffer() ) );

    try
    {
        nlohmann::json response = nlohmann::json::parse( curl.GetBuffer() );
        wxString content = wxString::FromUTF8(
                response["choices"][0]["message"]["content"].get<std::string>() );
        return content;
    }
    catch( const std::exception& e )
    {
        return wxString::Format( _( "Failed to parse API response: %s" ), e.what() );
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::onSendClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    wxString input = m_inputBox->GetValue().Strip( wxString::both );

    if( input.IsEmpty() )
        return;

    appendChat( _( "You" ), input );
    m_inputBox->Clear();

    if( !m_contextLoaded )
    {
        appendChat( _( "AI" ), _( "Context not loaded. Click \"Load Schematic Context\" first." ) );
        return;
    }

    // Parse command
    wxString cmd = input.BeforeFirst( ' ' ).Lower();
    wxString args = input.AfterFirst( ' ' );
    args.Trim( false );

    wxString response;

    if( cmd == wxT( "help" ) )
    {
        response = handleHelp();
    }
    else if( cmd == wxT( "summary" ) || cmd == wxT( "overview" ) )
    {
        response = handleSummary();
    }
    else if( cmd == wxT( "find" ) || cmd == wxT( "ref" ) || cmd == wxT( "symbol" ) )
    {
        if( args.IsEmpty() )
            response = _( "Usage: find <reference>  (e.g. find U1)" );
        else
            response = handleFind( args );
    }
    else if( cmd == wxT( "net" ) )
    {
        if( args.IsEmpty() )
            response = _( "Usage: net <name>  (e.g. net VCC)" );
        else
            response = handleNet( args );
    }
    else if( cmd == wxT( "pin" ) )
    {
        wxString ref = args.BeforeFirst( ' ' );
        wxString pinNum = args.AfterFirst( ' ' );
        pinNum.Trim( false );
        if( ref.IsEmpty() || pinNum.IsEmpty() )
            response = _( "Usage: pin <ref> <number>  (e.g. pin U1 14)" );
        else
            response = handlePin( ref, pinNum );
    }
    else if( cmd == wxT( "json" ) )
    {
        response = buildSchematicContextJson();
    }
    else if( cmd == wxT( "clear" ) )
    {
        m_chatDisplay->Clear();
        return;
    }
    else
    {
        // Unrecognized — send to LLM API if configured
        if( m_apiKey.IsEmpty() )
        {
            // No API key: fall back to single-word find
            if( !input.Contains( wxT( " " ) ) )
                response = handleFind( input );
            else
                response = _( "Unknown command. Configure LLM in Settings, or type 'help'." );
        }
        else
        {
            appendChat( _( "AI" ), _( "Thinking..." ) );
            response = callLlmApi( input );
        }
    }

    appendChat( _( "AI" ), response );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onInputEnter( wxCommandEvent& aEvent )
{
    onSendClicked( aEvent );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildSchematicContextJson() const
{
    SCHEMATIC& sch = m_frame->Schematic();

    nlohmann::json j;
    j["type"] = "schematic_context";

    wxFileName fn( sch.GetFileName() );
    j["schematic"]["filename"] = fn.GetFullName().ToStdString();

    const TITLE_BLOCK& tb = sch.RootScreen()->GetTitleBlock();
    j["schematic"]["title"]     = tb.GetTitle().ToStdString();
    j["schematic"]["date"]      = tb.GetDate().ToStdString();
    j["schematic"]["revision"]  = tb.GetRevision().ToStdString();

    SCH_SHEET_LIST sheetList = sch.Hierarchy();
    int sheetCount = static_cast<int>( sheetList.size() );
    j["schematic"]["sheet_count"] = sheetCount;

    // Sheet hierarchy
    nlohmann::json sheetsArr = nlohmann::json::array();
    int totalSymbols = 0, totalWires = 0, totalBuses = 0, totalJunctions = 0;
    int totalLabels = 0, totalGlabels = 0, totalHlabels = 0, totalSheetPins = 0, totalPins = 0;

    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        nlohmann::json sheetObj;
        sheetObj["page"] = sheetPath.GetPageNumber().ToStdString();

        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        int symCount = 0, wireCount = 0, busCount = 0, junctionCount = 0;
        int labelCount = 0, glabelCount = 0, hlabelCount = 0, sheetPinCount = 0, pinCount = 0;

        for( SCH_ITEM* item : screen->Items() )
        {
            switch( item->Type() )
            {
            case SCH_SYMBOL_T:
                symCount++;
                pinCount += static_cast<int>(
                        static_cast<SCH_SYMBOL*>( item )->GetPins().size() );
                break;
            case SCH_LINE_T:
                if( static_cast<SCH_LINE*>( item )->GetLayer() == LAYER_WIRE ) wireCount++;
                else if( static_cast<SCH_LINE*>( item )->GetLayer() == LAYER_BUS ) busCount++;
                break;
            case SCH_JUNCTION_T:      junctionCount++;  break;
            case SCH_LABEL_T:         labelCount++;     totalLabels++;    break;
            case SCH_GLOBAL_LABEL_T:  glabelCount++;    totalGlabels++;   break;
            case SCH_HIER_LABEL_T:    hlabelCount++;    totalHlabels++;   break;
            case SCH_SHEET_PIN_T:     sheetPinCount++;  totalSheetPins++; break;
            default: break;
            }
        }

        sheetObj["symbols"] = symCount;  sheetObj["wires"] = wireCount;
        sheetObj["buses"] = busCount;    sheetObj["junctions"] = junctionCount;
        sheetObj["labels"] = labelCount; sheetObj["global_labels"] = glabelCount;
        sheetObj["hierarchical_labels"] = hlabelCount;
        sheetObj["sheet_pins"] = sheetPinCount;
        sheetObj["pins"] = pinCount;

        sheetsArr.push_back( sheetObj );
        totalSymbols += symCount;   totalWires += wireCount;   totalBuses += busCount;
        totalJunctions += junctionCount;  totalPins += pinCount;
    }
    j["sheets"] = sheetsArr;

    j["schematic"]["total_symbols"] = totalSymbols;
    j["schematic"]["total_pins"] = totalPins;
    j["schematic"]["total_wires"] = totalWires;
    j["schematic"]["total_buses"] = totalBuses;
    j["schematic"]["total_junctions"] = totalJunctions;
    j["schematic"]["total_labels"] = totalLabels;
    j["schematic"]["total_global_labels"] = totalGlabels;
    j["schematic"]["total_hier_labels"] = totalHlabels;
    j["schematic"]["total_sheet_pins"] = totalSheetPins;

    // Symbol list with pins (from cache for speed)
    nlohmann::json symArr = nlohmann::json::array();
    for( const auto& [key, s] : m_symbolCache )
    {
        nlohmann::json symObj;
        symObj["ref"]       = s.ref.ToStdString();
        symObj["value"]     = s.value.ToStdString();
        symObj["footprint"] = s.footprint.ToStdString();
        symObj["lib_id"]    = s.libId.ToStdString();
        symObj["sheet"]     = s.sheet.ToStdString();
        symObj["unit_count"] = s.unitCount;

        nlohmann::json pinsArr = nlohmann::json::array();
        for( const CachedPin& cp : s.pins )
        {
            nlohmann::json pinObj;
            pinObj["number"] = cp.number.ToStdString();
            pinObj["name"]   = cp.name.ToStdString();
            pinObj["type"]   = cp.type.ToStdString();
            pinObj["net"]    = cp.net.ToStdString();
            pinsArr.push_back( pinObj );
        }
        symObj["pins"] = pinsArr;
        symObj["pin_count"] = static_cast<int>( s.pins.size() );
        symArr.push_back( symObj );
    }
    j["symbols"] = symArr;

    // Net connectivity (from cache)
    nlohmann::json netArr = nlohmann::json::array();
    for( const auto& [name, net] : m_netCache )
    {
        nlohmann::json netObj;
        netObj["name"]      = name.ToStdString();
        netObj["pin_count"] = static_cast<int>( net.pins.size() );

        nlohmann::json connArr = nlohmann::json::array();
        for( const auto& [refKey, pins] : net.pinsByRef )
        {
            wxString displayRef = refKey;
            auto symIt = m_symbolCache.find( refKey );
            if( symIt != m_symbolCache.end() )
                displayRef = symIt->second.ref;

            for( const CachedPin& cp : pins )
            {
                nlohmann::json connObj;
                connObj["ref"]       = displayRef.ToStdString();
                connObj["pin"]       = cp.number.ToStdString();
                connObj["pin_name"]  = cp.name.ToStdString();
                connObj["pin_type"]  = cp.type.ToStdString();
                connArr.push_back( connObj );
            }
        }
        netObj["connections"] = connArr;
        netArr.push_back( netObj );
    }
    j["nets"] = netArr;

    // Global labels
    nlohmann::json glabelArr = nlohmann::json::array();
    for( const SCH_SHEET_PATH& sp : sheetList )
    {
        SCH_SCREEN* screen = sp.LastScreen();
        if( !screen ) continue;
        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() == SCH_GLOBAL_LABEL_T )
                glabelArr.push_back(
                        static_cast<SCH_GLOBALLABEL*>( item )->GetText().ToStdString() );
        }
    }
    j["global_labels"] = glabelArr;

    // ERC summary
    int ercErrors = 0, ercWarnings = 0, ercExclusions = 0;
    for( const SCH_SHEET_PATH& sp : sheetList )
    {
        SCH_SCREEN* screen = sp.LastScreen();
        if( !screen ) continue;
        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_MARKER_T ) continue;
            SCH_MARKER* marker = static_cast<SCH_MARKER*>( item );
            if( marker->IsTreatedAsExcluded() ) ercExclusions++;
            else if( marker->GetSeverity() == RPT_SEVERITY_ERROR ) ercErrors++;
            else if( marker->GetSeverity() == RPT_SEVERITY_WARNING ) ercWarnings++;
        }
    }
    j["erc_summary"]["total"]      = ercErrors + ercWarnings + ercExclusions;
    j["erc_summary"]["errors"]     = ercErrors;
    j["erc_summary"]["warnings"]   = ercWarnings;
    j["erc_summary"]["exclusions"] = ercExclusions;

    return wxString::FromUTF8( j.dump( 2 ) );
}
