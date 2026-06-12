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

#include "dialog_ai_layout_analysis.h"

#include <board.h>
#include <board_design_settings.h>
#include <footprint.h>
#include <marker_base.h>
#include <pcb_edit_frame.h>
#include <pcb_marker.h>
#include <pcb_track.h>
#include <zone.h>

#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>


DIALOG_AI_LAYOUT_ANALYSIS::DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Layout Analysis" ),
                     wxDefaultPosition, wxSize( 600, 500 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent ),
        m_board( nullptr ),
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
    m_chatDisplay->SetValue( _( "Click \"Load Board Context\" to begin.\n"
                                "Commands: find <ref>, net <name>, help, summary.\n"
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
    m_loadBtn = new wxButton( this, wxID_ANY, _( "Load Board Context" ) );
    m_loadBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onLoadClicked, this );
    btnSizer->Add( m_loadBtn, 0, wxRIGHT, 10 );

    wxButton* jsonBtn = new wxButton( this, wxID_ANY, _( "Show JSON" ) );
    jsonBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        if( !m_contextLoaded )
            appendChat( _( "AI" ), _( "Load board context first." ) );
        else
            appendChat( _( "JSON" ), buildContextJson() );
    } );
    btnSizer->Add( jsonBtn, 0, wxRIGHT, 10 );

    wxButton* settingsBtn = new wxButton( this, wxID_ANY, _( "Settings" ) );
    settingsBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onSettingsClicked, this );
    btnSizer->Add( settingsBtn, 0, wxRIGHT, 10 );

    wxButton* clearBtn = new wxButton( this, wxID_ANY, _( "Clear History" ) );
    clearBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onClearHistoryClicked, this );
    btnSizer->Add( clearBtn, 0, wxRIGHT, 10 );

    wxButton* closeBtn = new wxButton( this, wxID_CLOSE, _( "Close" ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { EndModal( wxID_CLOSE ); } );
    btnSizer->Add( closeBtn, 0 );
    mainSizer->Add( btnSizer, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    m_sendBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onSendClicked, this );
    m_inputBox->Bind( wxEVT_TEXT_ENTER, &DIALOG_AI_LAYOUT_ANALYSIS::onInputEnter, this );

    SetSizer( mainSizer );
    Layout();
    m_inputBox->SetFocus();
    finishDialogSettings();
}


DIALOG_AI_LAYOUT_ANALYSIS::~DIALOG_AI_LAYOUT_ANALYSIS() {}


void DIALOG_AI_LAYOUT_ANALYSIS::appendChat( const wxString& aRole, const wxString& aMsg )
{
    m_chatDisplay->AppendText( wxString::Format( wxT( "%s> %s\n\n" ), aRole, aMsg ) );
}


void DIALOG_AI_LAYOUT_ANALYSIS::onSettingsClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    if( ai_settings_show_dialog( this, m_settings ) )
    {
        m_llm.setSettings( m_settings );
        m_llm.clearHistory();
        appendChat( _( "AI" ), _( "Settings updated. History cleared." ) );
    }
}


void DIALOG_AI_LAYOUT_ANALYSIS::onClearHistoryClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    m_llm.clearHistory();
    appendChat( _( "AI" ), _( "Conversation history cleared." ) );
}


void DIALOG_AI_LAYOUT_ANALYSIS::onLoadClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    if( !m_frame || !m_frame->GetBoard() )
    {
        appendChat( _( "AI" ), _( "No board loaded." ) );
        return;
    }

    m_board = m_frame->GetBoard();
    wxString context = buildContextSummary();

    m_llm.setSystemPrompt( _( "You are a PCB layout analysis assistant. "
                              "Analyze the following board data and answer questions about it." )
                           + wxT( "\n\n" ) + context );

    int sysTokens = AI_API_CLIENT::estimateTokens( context );
    m_llm.trimHistory( 6000, sysTokens );

    wxString msg;
    msg.Printf( _( "Board context loaded.\n%s\n%d footprints, %d nets, %d tracks, %d zones." ),
                m_board->GetFileName(),
                static_cast<int>( m_board->Footprints().size() ),
                static_cast<int>( m_board->GetNetCount() ),
                static_cast<int>( m_board->Tracks().size() ),
                static_cast<int>( m_board->Zones().size() ) );
    appendChat( _( "AI" ), msg );
    m_contextLoaded = true;
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::buildContextSummary() const
{
    if( !m_board ) return _( "No board loaded." );

    wxString sum;
    sum.Printf( _( "Board: %s, Copper layers: %d\n\n" ),
                m_board->GetFileName(),
                m_board->GetCopperLayerCount() );

    // Layer stackup
    sum += _( "Layer stackup:\n" );
    for( int i = 0; i < m_board->GetCopperLayerCount(); i++ )
    {
        PCB_LAYER_ID lid = static_cast<PCB_LAYER_ID>( i );
        sum += wxString::Format( wxT( "  %s (%s)\n" ),
                                 m_board->GetLayerName( lid ),
                                 LAYER::ShowType( m_board->GetLayerType( lid ) ) );
    }

    // Board dimensions
    BOX2I bb = m_board->ComputeBoundingBox( false, false );
    sum += wxString::Format( wxT( "\nSize: %.1f x %.1f mm\n" ),
                             pcbIUScale.IUTomm( bb.GetWidth() ),
                             pcbIUScale.IUTomm( bb.GetHeight() ) );

    // Design rules
    BOARD_DESIGN_SETTINGS& ds = m_board->GetDesignSettings();
    sum += wxString::Format( _( "\nDesign rules: min track %.3fmm, clearance %.3fmm, "
                                "via %.3fmm, drill %.3fmm\n" ),
                             pcbIUScale.IUTomm( ds.m_TrackMinWidth ),
                             pcbIUScale.IUTomm( ds.m_MinClearance ),
                             pcbIUScale.IUTomm( ds.m_ViasMinSize ),
                             pcbIUScale.IUTomm( ds.m_MinThroughDrill ) );

    // Footprints (top 50)
    int fpCount = static_cast<int>( m_board->Footprints().size() );
    sum += wxString::Format( _( "\nFootprints (%d total):\n" ), fpCount );
    int shown = 0;
    for( FOOTPRINT* fp : m_board->Footprints() )
    {
        if( shown++ >= 50 ) { sum += _( "  ... (truncated)\n" ); break; }
        const char* attr = ( fp->GetAttributes() & FP_SMD ) ? "SMD"
                : ( fp->GetAttributes() & FP_THROUGH_HOLE ) ? "THT" : "Other";
        sum += wxString::Format( wxT( "  %s: %s [%s] on %s, %d pads\n" ),
                                 fp->GetReference(), fp->GetValue(), attr,
                                 m_board->GetLayerName( fp->GetLayer() ),
                                 static_cast<int>( fp->Pads().size() ) );
    }

    // Nets (top 30)
    unsigned netCount = m_board->GetNetCount();
    sum += wxString::Format( _( "\nNets (%u total):\n" ), netCount );
    int netShown = 0;
    for( NETINFO_ITEM* netItem : m_board->GetNetInfo() )
    {
        if( netShown++ >= 30 ) { sum += _( "  ... (truncated)\n" ); break; }
        wxString nc = netItem->GetNetClass() ? netItem->GetNetClass()->GetName() : _( "Default" );
        sum += wxString::Format( wxT( "  %s [%s] %d nodes\n" ),
                                 netItem->GetNetname(), nc,
                                 static_cast<int>( m_board->GetNodesCount( netItem->GetNetCode() ) ) );
    }

    // Zone summary
    int zoneCount = static_cast<int>( m_board->Zones().size() );
    sum += wxString::Format( _( "\nZones (%d total):\n" ), zoneCount );
    for( ZONE* zone : m_board->Zones() )
    {
        sum += wxString::Format( wxT( "  %s on %s, net=%s%s\n" ),
                                 zone->GetZoneName(),
                                 m_board->GetLayerName( zone->GetLayer() ),
                                 zone->GetNetname().IsEmpty() ? _( "(none)" ) : zone->GetNetname(),
                                 zone->GetIsRuleArea() ? _( " [rule area]" ) : wxT( "" ) );
    }

    // DRC
    int drcErr = 0, drcWarn = 0, drcExc = 0;
    for( PCB_MARKER* m : m_board->Markers() )
    {
        if( m->IsTreatedAsExcluded() ) drcExc++;
        else if( m->GetSeverity() == RPT_SEVERITY_ERROR ) drcErr++;
        else if( m->GetSeverity() == RPT_SEVERITY_WARNING ) drcWarn++;
    }
    sum += wxString::Format( _( "\nDRC: %d errors, %d warnings, %d exclusions" ),
                             drcErr, drcWarn, drcExc );

    return sum;
}


void DIALOG_AI_LAYOUT_ANALYSIS::onSendClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );
    wxString input = m_inputBox->GetValue().Strip( wxString::both );
    if( input.IsEmpty() ) return;

    appendChat( _( "You" ), input );
    m_inputBox->Clear();

    if( !m_contextLoaded )
    {
        appendChat( _( "AI" ), _( "Load board context first." ) );
        return;
    }

    wxString cmd = input.BeforeFirst( ' ' ).Lower();
    wxString args = input.AfterFirst( ' ' ); args.Trim( false );

    if( cmd == wxT( "help" ) )
        appendChat( _( "AI" ), handleHelp() );
    else if( cmd == wxT( "summary" ) || cmd == wxT( "overview" ) )
        appendChat( _( "AI" ), handleSummary() );
    else if( cmd == wxT( "find" ) || cmd == wxT( "ref" ) || cmd == wxT( "symbol" ) )
        appendChat( _( "AI" ), args.IsEmpty() ? _( "Usage: find <reference>" ) : handleFind( args ) );
    else if( cmd == wxT( "net" ) )
        appendChat( _( "AI" ), args.IsEmpty() ? _( "Usage: net <name>" ) : handleNet( args ) );
    else if( cmd == wxT( "json" ) )
        appendChat( _( "JSON" ), buildContextJson() );
    else if( cmd == wxT( "clear" ) )
        m_chatDisplay->Clear();
    else if( !m_llm.isConfigured() )
    {
        if( !input.Contains( wxT( " " ) ) )
            appendChat( _( "AI" ), handleFind( input ) );
        else
            appendChat( _( "AI" ), _( "LLM not configured. Click Settings, or type 'help'." ) );
    }
    else
    {
        appendChat( _( "AI" ), _( "Thinking..." ) );

        wxString sysPrompt = _( "You are a PCB layout analysis assistant." )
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


void DIALOG_AI_LAYOUT_ANALYSIS::onInputEnter( wxCommandEvent& aEvent ) { onSendClicked( aEvent ); }


wxString DIALOG_AI_LAYOUT_ANALYSIS::handleHelp() const
{
    return _( "Commands: find <ref>, net <name>, summary, help, json, clear\n"
              "Any other input is sent to LLM (if API key configured in Settings)." );
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::handleSummary() const
{
    if( !m_board ) return _( "No board loaded." );

    int fpc = static_cast<int>( m_board->Footprints().size() );
    int trk = 0, via = 0;
    for( PCB_TRACK* t : m_board->Tracks() )
        ( t->Type() == PCB_VIA_T ) ? via++ : trk++;

    return wxString::Format( _( "Board: %s, Layers: %d\n"
                                "Footprints: %d, Tracks: %d, Vias: %d, Nets: %u, Zones: %d" ),
                             m_board->GetFileName(),
                             m_board->GetCopperLayerCount(),
                             fpc, trk, via, m_board->GetNetCount(),
                             static_cast<int>( m_board->Zones().size() ) );
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::handleFind( const wxString& aRef ) const
{
    if( !m_board ) return _( "No board loaded." );

    FOOTPRINT* fp = m_board->FindFootprintByReference( aRef );
    if( !fp )
        return wxString::Format( _( "Footprint '%s' not found." ), aRef );

    wxString r;
    const char* attr = ( fp->GetAttributes() & FP_SMD ) ? "SMD"
            : ( fp->GetAttributes() & FP_THROUGH_HOLE ) ? "THT" : "Other";
    r.Printf( wxT( "%s: %s [%s] on %s, %d pads, lib=%s" ),
              fp->GetReference(), fp->GetValue(), attr,
              m_board->GetLayerName( fp->GetLayer() ),
              static_cast<int>( fp->Pads().size() ),
              fp->GetFPIDAsString() );
    return r;
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::handleNet( const wxString& aNetName ) const
{
    if( !m_board ) return _( "No board loaded." );

    NETINFO_ITEM* netItem = m_board->FindNet( aNetName );
    if( !netItem )
        return wxString::Format( _( "Net '%s' not found." ), aNetName );

    int nodes = static_cast<int>( m_board->GetNodesCount( netItem->GetNetCode() ) );
    wxString nc = netItem->GetNetClass() ? netItem->GetNetClass()->GetName() : _( "Default" );
    return wxString::Format( _( "Net %s: netclass=%s, %d nodes" ),
                             netItem->GetNetname(), nc, nodes );
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::buildContextJson() const
{
    if( !m_board ) return wxT( "{}" );

    nlohmann::json j;
    j["type"] = "pcb_context";
    j["board"]["filename"] = m_board->GetFileName().ToStdString();
    j["board"]["layer_count"] = m_board->GetCopperLayerCount();
    j["board"]["footprint_count"] = static_cast<int>( m_board->Footprints().size() );
    j["board"]["net_count"] = m_board->GetNetCount();
    j["board"]["zone_count"] = static_cast<int>( m_board->Zones().size() );

    BOX2I bb = m_board->ComputeBoundingBox( false, false );
    j["board"]["width_mm"] = pcbIUScale.IUTomm( bb.GetWidth() );
    j["board"]["height_mm"] = pcbIUScale.IUTomm( bb.GetHeight() );

    BOARD_DESIGN_SETTINGS& ds = m_board->GetDesignSettings();
    j["board"]["design_rules"]["min_track_mm"] = pcbIUScale.IUTomm( ds.m_TrackMinWidth );
    j["board"]["design_rules"]["min_clearance_mm"] = pcbIUScale.IUTomm( ds.m_MinClearance );
    j["board"]["design_rules"]["min_via_mm"] = pcbIUScale.IUTomm( ds.m_ViasMinSize );
    j["board"]["design_rules"]["min_drill_mm"] = pcbIUScale.IUTomm( ds.m_MinThroughDrill );

    nlohmann::json fpArr = nlohmann::json::array();
    for( FOOTPRINT* fp : m_board->Footprints() )
    {
        nlohmann::json fo;
        fo["ref"] = fp->GetReference().ToStdString();
        fo["value"] = fp->GetValue().ToStdString();
        fo["layer"] = m_board->GetLayerName( fp->GetLayer() ).ToStdString();
        fo["pads"] = static_cast<int>( fp->Pads().size() );
        fo["lib"] = fp->GetFPIDAsString().ToStdString();
        fpArr.push_back( fo );
    }
    j["footprints"] = fpArr;

    nlohmann::json netArr = nlohmann::json::array();
    for( NETINFO_ITEM* netItem : m_board->GetNetInfo() )
    {
        nlohmann::json no;
        no["name"] = netItem->GetNetname().ToStdString();
        no["code"] = netItem->GetNetCode();
        no["netclass"] = netItem->GetNetClass() ? netItem->GetNetClass()->GetName().ToStdString() : "Default";
        no["nodes"] = static_cast<int>( m_board->GetNodesCount( netItem->GetNetCode() ) );
        netArr.push_back( no );
    }
    j["nets"] = netArr;

    int drcErr = 0, drcWarn = 0, drcExc = 0;
    for( PCB_MARKER* m : m_board->Markers() )
    {
        if( m->IsTreatedAsExcluded() ) drcExc++;
        else if( m->GetSeverity() == RPT_SEVERITY_ERROR ) drcErr++;
        else if( m->GetSeverity() == RPT_SEVERITY_WARNING ) drcWarn++;
    }
    j["drc"]["errors"] = drcErr; j["drc"]["warnings"] = drcWarn;
    j["drc"]["exclusions"] = drcExc; j["drc"]["total"] = drcErr + drcWarn + drcExc;

    return wxString::FromUTF8( j.dump( 2 ) );
}
