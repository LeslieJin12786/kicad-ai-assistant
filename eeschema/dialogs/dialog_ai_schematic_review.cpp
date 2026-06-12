/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "dialog_ai_schematic_review.h"

#include <algorithm>
#include <erc/erc_settings.h>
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
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>


DIALOG_AI_SCHEMATIC_REVIEW::DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Schematic Review" ),
                     wxDefaultPosition, wxSize( 600, 500 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent ),
        m_contextLoaded( false )
{
    m_settings = ai_settings_load();
    m_llm.setSettings( m_settings );

    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    m_chatDisplay = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                    wxDefaultPosition, wxDefaultSize,
                                    wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );
    m_chatDisplay->SetFont( wxFont( 10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL,
                                    wxFONTWEIGHT_NORMAL ) );
    m_chatDisplay->SetValue( _( "Click \"Load Schematic Context\" to begin.\n"
                                "Commands: find <ref>, net <name>, pin <ref> <num>, "
                                "help, summary\n"
                                "Or type any question to ask the AI.\n" ) );
    m_chatDisplay->SetMinSize( wxSize( -1, 250 ) );
    mainSizer->Add( m_chatDisplay, 1, wxEXPAND | wxALL, 10 );

    // Input
    wxBoxSizer* inputSizer = new wxBoxSizer( wxHORIZONTAL );
    m_inputBox = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                 wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER );
    m_inputBox->SetHint( _( "Type a command or question..." ) );
    inputSizer->Add( m_inputBox, 1, wxEXPAND | wxRIGHT, 5 );
    m_sendBtn = new wxButton( this, wxID_ANY, _( "Send" ) );
    inputSizer->Add( m_sendBtn, 0, wxEXPAND );
    mainSizer->Add( inputSizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10 );

    // Buttons
    wxBoxSizer* btnSizer = new wxBoxSizer( wxHORIZONTAL );
    m_loadBtn = new wxButton( this, wxID_ANY, _( "Load Schematic Context" ) );
    m_loadBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onLoadClicked, this );
    btnSizer->Add( m_loadBtn, 0, wxRIGHT, 10 );

    wxButton* jsonBtn = new wxButton( this, wxID_ANY, _( "Show JSON" ) );
    jsonBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        if( !m_contextLoaded )
            appendChat( _( "AI" ), _( "Context not loaded. Click \"Load Schematic Context\" first." ) );
        else
            appendChat( _( "JSON" ), buildContextJson() );
    } );
    btnSizer->Add( jsonBtn, 0, wxRIGHT, 10 );

    wxButton* settingsBtn = new wxButton( this, wxID_ANY, _( "Settings" ) );
    settingsBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onSettingsClicked, this );
    btnSizer->Add( settingsBtn, 0, wxRIGHT, 10 );

    wxButton* clearBtn = new wxButton( this, wxID_ANY, _( "Clear History" ) );
    clearBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onClearHistoryClicked, this );
    btnSizer->Add( clearBtn, 0, wxRIGHT, 10 );

    wxButton* closeBtn = new wxButton( this, wxID_CLOSE, _( "Close" ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { EndModal( wxID_CLOSE ); } );
    btnSizer->Add( closeBtn, 0 );
    mainSizer->Add( btnSizer, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    m_sendBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onSendClicked, this );
    m_inputBox->Bind( wxEVT_TEXT_ENTER, &DIALOG_AI_SCHEMATIC_REVIEW::onInputEnter, this );

    SetSizer( mainSizer );
    Layout();
    m_inputBox->SetFocus();
    finishDialogSettings();
}


DIALOG_AI_SCHEMATIC_REVIEW::~DIALOG_AI_SCHEMATIC_REVIEW() {}


void DIALOG_AI_SCHEMATIC_REVIEW::appendChat( const wxString& aRole, const wxString& aMsg )
{
    m_chatDisplay->AppendText( wxString::Format( wxT( "%s> %s\n\n" ), aRole, aMsg ) );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onSettingsClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    if( ai_settings_show_dialog( this, m_settings ) )
    {
        m_llm.setSettings( m_settings );
        m_llm.clearHistory();
        appendChat( _( "AI" ), _( "Settings updated. History cleared." ) );
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::onClearHistoryClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    m_llm.clearHistory();
    appendChat( _( "AI" ), _( "Conversation history cleared." ) );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onLoadClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    rebuildContextCache();

    wxString context = buildContextSummary();
    m_llm.setSystemPrompt( _( "You are a PCB schematic analysis assistant. "
                              "Analyze the following schematic data and answer questions about it." )
                           + wxT( "\n\n" ) + context );

    // Trim to ~6000 tokens leaving room for conversation
    int sysTokens = AI_API_CLIENT::estimateTokens( m_llm.settings().endpoint );
    m_llm.trimHistory( 6000, sysTokens );

    wxString msg;
    msg.Printf( _( "Schematic context loaded.\n%d symbols, %d nets indexed.\n"
                   "Try: find <ref>, net <name>, pin <ref> <num>, or ask any question." ),
                static_cast<int>( m_symbolCache.size() ),
                static_cast<int>( m_netCache.size() ) );
    appendChat( _( "AI" ), msg );
    m_contextLoaded = true;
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
        if( !screen ) continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_SYMBOL_T ) continue;

            SCH_SYMBOL* sym = static_cast<SCH_SYMBOL*>( item );
            wxString ref = sym->GetField( FIELD_T::REFERENCE )->GetText();
            wxString key = ref.Upper();
            if( ref.StartsWith( wxT( "#PWR" ) ) )
                key = sym->GetField( FIELD_T::VALUE )->GetText().Upper();

            CachedSymbol cs;
            cs.ref = ref; cs.value = sym->GetField( FIELD_T::VALUE )->GetText();
            cs.footprint = sym->GetField( FIELD_T::FOOTPRINT )->GetText();
            cs.libId = sym->GetSymbolIDAsString();
            cs.sheet = sheetPath.GetPageNumber();
            cs.unitCount = sym->GetUnitCount();

            for( SCH_PIN* pin : sym->GetPins( &sheetPath ) )
            {
                CachedPin cp;
                cp.number = pin->GetNumber(); cp.name = pin->GetName();
                cp.type = pin->GetElectricalTypeName();
                cp.net = pin->GetDefaultNetName( sheetPath );
                cs.pins.push_back( cp );
                m_netCache[cp.net].name = cp.net;
                m_netCache[cp.net].pins.push_back( cp );
                m_netCache[cp.net].pinsByRef[key].push_back( cp );
            }
            m_symbolCache[key] = cs;
        }
    }
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildContextSummary() const
{
    SCHEMATIC& sch = m_frame->Schematic();
    wxString sum;
    sum.Printf( _( "Schematic: %s, Sheets: %d, Symbols: %d, Nets: %d\n\n" ),
                sch.GetFileName(),
                static_cast<int>( sch.Hierarchy().size() ),
                static_cast<int>( m_symbolCache.size() ),
                static_cast<int>( m_netCache.size() ) );

    sum += _( "--- Symbols ---\n" );
    int count = 0;
    for( const auto& [key, s] : m_symbolCache )
    {
        if( count++ >= 80 ) { sum += _( "... (truncated)\n" ); break; }
        sum += wxString::Format( wxT( "%s: %s, %d pins, fp=%s\n" ),
                                 s.ref, s.value, static_cast<int>( s.pins.size() ), s.footprint );
    }

    sum += _( "\n--- Nets (top 30) ---\n" );
    count = 0;
    for( const auto& [name, net] : m_netCache )
    {
        if( count++ >= 30 ) { sum += _( "... (truncated)\n" ); break; }
        sum += wxString::Format( wxT( "%s: %d pins → " ), name,
                                 static_cast<int>( net.pins.size() ) );
        int pc = 0;
        for( const auto& [ref, pins] : net.pinsByRef )
        {
            wxString dr = m_symbolCache.count( ref ) ? m_symbolCache.at( ref ).ref : ref;
            for( const CachedPin& cp : pins )
            {
                if( pc++ >= 8 ) break;
                sum += wxString::Format( wxT( "%s.%s " ), dr, cp.number );
            }
            if( pc >= 8 ) break;
        }
        sum += wxT( "\n" );
    }
    return sum;
}


void DIALOG_AI_SCHEMATIC_REVIEW::onSendClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    wxString input = m_inputBox->GetValue().Strip( wxString::both );
    if( input.IsEmpty() ) return;

    appendChat( _( "You" ), input );
    m_inputBox->Clear();

    if( !m_contextLoaded )
    {
        appendChat( _( "AI" ), _( "Load context first: click \"Load Schematic Context\"." ) );
        return;
    }

    wxString cmd = input.BeforeFirst( ' ' ).Lower();
    wxString args = input.AfterFirst( ' ' ); args.Trim( false );

    // Built-in commands
    if( cmd == wxT( "help" ) )                         { appendChat( _( "AI" ), handleHelp() ); }
    else if( cmd == wxT( "summary" ) || cmd == wxT( "overview" ) )
                                                       { appendChat( _( "AI" ), handleSummary() ); }
    else if( cmd == wxT( "find" ) || cmd == wxT( "ref" ) || cmd == wxT( "symbol" ) )
    {
        if( args.IsEmpty() ) appendChat( _( "AI" ), _( "Usage: find <reference>" ) );
        else                 appendChat( _( "AI" ), handleFind( args ) );
    }
    else if( cmd == wxT( "net" ) )
    {
        if( args.IsEmpty() ) appendChat( _( "AI" ), _( "Usage: net <name>" ) );
        else                 appendChat( _( "AI" ), handleNet( args ) );
    }
    else if( cmd == wxT( "pin" ) )
    {
        wxString r = args.BeforeFirst( ' ' ), pn = args.AfterFirst( ' ' ); pn.Trim( false );
        if( r.IsEmpty() || pn.IsEmpty() ) appendChat( _( "AI" ), _( "Usage: pin <ref> <number>" ) );
        else                               appendChat( _( "AI" ), handlePin( r, pn ) );
    }
    else if( cmd == wxT( "json" ) )
    {
        appendChat( _( "JSON" ), buildContextJson() );
    }
    else if( cmd == wxT( "clear" ) )
    {
        m_chatDisplay->Clear();
    }
    else if( !m_llm.isConfigured() )
    {
        // Fallback: single-word → find, otherwise → no API key
        if( !input.Contains( wxT( " " ) ) )
            appendChat( _( "AI" ), handleFind( input ) );
        else
            appendChat( _( "AI" ), _( "LLM not configured. Click Settings to set API key, "
                                     "or use built-in commands: help" ) );
    }
    else
    {
        // Send to LLM
        appendChat( _( "AI" ), _( "Thinking..." ) );

        wxString sysPrompt = _( "You are a PCB schematic analysis assistant." )
                             + wxT( "\n\n" ) + buildContextSummary();
        m_llm.setSystemPrompt( sysPrompt );

        int sysTokens = AI_API_CLIENT::estimateTokens( sysPrompt );
        m_llm.trimHistory( 6000, sysTokens );

        wxString response = m_llm.callBlocking( input );
        m_chatDisplay->Remove( m_chatDisplay->GetLastPosition()
                               - _( "AI> Thinking...\n\n" ).Length(),
                               m_chatDisplay->GetLastPosition() );

        if( response.IsEmpty() )
            appendChat( _( "AI" ), m_llm.lastError() );
        else
            appendChat( _( "AI" ), response );
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::onInputEnter( wxCommandEvent& aEvent )
{
    onSendClicked( aEvent );
}


// ---- Built-in command handlers ----

wxString DIALOG_AI_SCHEMATIC_REVIEW::handleHelp() const
{
    return _( "Commands: find <ref>, net <name>, pin <ref> <num>, summary, help, json, clear\n"
              "Any other input is sent to LLM (if API key configured in Settings)." );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleSummary() const
{
    SCHEMATIC& sch = m_frame->Schematic();
    int wires = 0;
    for( const SCH_SHEET_PATH& sp : sch.Hierarchy() )
        if( SCH_SCREEN* sc = sp.LastScreen() )
            for( SCH_ITEM* item : sc->Items() )
                if( item->Type() == SCH_LINE_T
                    && static_cast<SCH_LINE*>( item )->GetLayer() == LAYER_WIRE )
                    wires++;

    return wxString::Format( _( "Sheets: %d, Symbols: %d, Nets: %d, Wires: %d" ),
                             static_cast<int>( sch.Hierarchy().size() ),
                             static_cast<int>( m_symbolCache.size() ),
                             static_cast<int>( m_netCache.size() ), wires );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleFind( const wxString& aRef ) const
{
    auto it = m_symbolCache.find( aRef.Upper() );
    if( it == m_symbolCache.end() )
        return wxString::Format( _( "Symbol '%s' not found." ), aRef );

    const CachedSymbol& s = it->second;
    wxString r;
    r.Printf( wxT( "%s: %s\n  FP: %s  Lib: %s  Sheet: %s  Pins: %d\n\n  Pins:" ),
              s.ref, s.value, s.footprint.IsEmpty() ? _( "(none)" ) : s.footprint,
              s.libId, s.sheet, static_cast<int>( s.pins.size() ) );
    for( const CachedPin& p : s.pins )
        r += wxString::Format( wxT( "\n    %-6s %-20s [%s] → %s" ),
                               p.number, p.name, p.type, p.net );
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handleNet( const wxString& aNetName ) const
{
    auto it = m_netCache.find( aNetName );
    if( it == m_netCache.end() )
        return wxString::Format( _( "Net '%s' not found." ), aNetName );

    const CachedNet& n = it->second;
    wxString r;
    r.Printf( _( "Net %s: %d pins" ), n.name, static_cast<int>( n.pins.size() ) );

    int shown = 0;
    for( const auto& [ref, pins] : n.pinsByRef )
    {
        wxString dr = m_symbolCache.count( ref ) ? m_symbolCache.at( ref ).ref : ref;
        for( const CachedPin& p : pins )
        {
            if( shown++ >= 20 ) break;
            r += wxString::Format( wxT( "\n    %s.%-4s %-16s [%s]" ),
                                   dr, p.number, p.name, p.type );
        }
        if( shown >= 20 ) break;
    }
    if( shown < static_cast<int>( n.pins.size() ) )
        r += wxString::Format( wxT( "\n    ... (%d more)" ),
                               static_cast<int>( n.pins.size() ) - shown );
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::handlePin( const wxString& aRef, const wxString& aPinNum ) const
{
    auto it = m_symbolCache.find( aRef.Upper() );
    if( it == m_symbolCache.end() )
        return wxString::Format( _( "Symbol '%s' not found." ), aRef );

    for( const CachedPin& p : it->second.pins )
        if( p.number == aPinNum )
            return wxString::Format( wxT( "%s Pin %s: Name=%s, Type=%s, Net=%s" ),
                                     it->second.ref, p.number, p.name, p.type, p.net );

    return wxString::Format( _( "Pin %s not found on %s." ), aPinNum, it->second.ref );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildContextJson() const
{
    SCHEMATIC& sch = m_frame->Schematic();
    nlohmann::json j;
    j["type"] = "schematic_context";

    SCH_SHEET_LIST sheetList = sch.Hierarchy();
    j["schematic"]["sheet_count"] = static_cast<int>( sheetList.size() );
    j["schematic"]["symbol_count"] = static_cast<int>( m_symbolCache.size() );
    j["schematic"]["net_count"] = static_cast<int>( m_netCache.size() );

    j["schematic"]["title"]  = sch.RootScreen()->GetTitleBlock().GetTitle().ToStdString();
    j["schematic"]["date"]   = sch.RootScreen()->GetTitleBlock().GetDate().ToStdString();
    j["schematic"]["revision"] = sch.RootScreen()->GetTitleBlock().GetRevision().ToStdString();

    nlohmann::json symArr = nlohmann::json::array();
    for( const auto& [key, s] : m_symbolCache )
    {
        nlohmann::json so;
        so["ref"] = s.ref.ToStdString(); so["value"] = s.value.ToStdString();
        so["footprint"] = s.footprint.ToStdString(); so["lib_id"] = s.libId.ToStdString();
        so["sheet"] = s.sheet.ToStdString(); so["unit_count"] = s.unitCount;
        nlohmann::json pa = nlohmann::json::array();
        for( const CachedPin& cp : s.pins )
        {
            nlohmann::json po;
            po["number"] = cp.number.ToStdString(); po["name"] = cp.name.ToStdString();
            po["type"] = cp.type.ToStdString(); po["net"] = cp.net.ToStdString();
            pa.push_back( po );
        }
        so["pins"] = pa; so["pin_count"] = static_cast<int>( s.pins.size() );
        symArr.push_back( so );
    }
    j["symbols"] = symArr;

    nlohmann::json netArr = nlohmann::json::array();
    for( const auto& [name, net] : m_netCache )
    {
        nlohmann::json no;
        no["name"] = name.ToStdString(); no["pin_count"] = static_cast<int>( net.pins.size() );
        nlohmann::json ca = nlohmann::json::array();
        for( const auto& [refKey, pins] : net.pinsByRef )
        {
            wxString dr = m_symbolCache.count( refKey ) ? m_symbolCache.at( refKey ).ref : refKey;
            for( const CachedPin& cp : pins )
            {
                nlohmann::json co;
                co["ref"] = dr.ToStdString(); co["pin"] = cp.number.ToStdString();
                co["pin_name"] = cp.name.ToStdString(); co["pin_type"] = cp.type.ToStdString();
                ca.push_back( co );
            }
        }
        no["connections"] = ca; netArr.push_back( no );
    }
    j["nets"] = netArr;

    // Global labels + ERC
    nlohmann::json glArr = nlohmann::json::array();
    int ercErr = 0, ercWarn = 0, ercExc = 0;
    for( const SCH_SHEET_PATH& sp : sheetList )
    {
        SCH_SCREEN* sc = sp.LastScreen(); if( !sc ) continue;
        for( SCH_ITEM* item : sc->Items() )
        {
            if( item->Type() == SCH_GLOBAL_LABEL_T )
                glArr.push_back( static_cast<SCH_GLOBALLABEL*>( item )->GetText().ToStdString() );
            else if( item->Type() == SCH_MARKER_T )
            {
                SCH_MARKER* m = static_cast<SCH_MARKER*>( item );
                if( m->IsTreatedAsExcluded() ) ercExc++;
                else if( m->GetSeverity() == RPT_SEVERITY_ERROR ) ercErr++;
                else if( m->GetSeverity() == RPT_SEVERITY_WARNING ) ercWarn++;
            }
        }
    }
    j["global_labels"] = glArr;
    j["erc_summary"]["errors"] = ercErr; j["erc_summary"]["warnings"] = ercWarn;
    j["erc_summary"]["exclusions"] = ercExc;
    j["erc_summary"]["total"] = ercErr + ercWarn + ercExc;

    return wxString::FromUTF8( j.dump( 2 ) );
}
