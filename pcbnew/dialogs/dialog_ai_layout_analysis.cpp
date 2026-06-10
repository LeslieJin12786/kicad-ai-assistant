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

#include "dialog_ai_layout_analysis.h"

#include <board.h>
#include <board_design_settings.h>
#include <core/typeinfo.h>
#include <pcb_edit_frame.h>
#include <pcb_track.h>

#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>


DIALOG_AI_LAYOUT_ANALYSIS::DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Layout Analysis" ),
                     wxDefaultPosition, wxSize( 500, 400 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    m_resultText = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );

    wxFont monoFont( 10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
    m_resultText->SetFont( monoFont );
    m_resultText->SetValue( _( "Click \"Analyze Current Board\" to start.\n"
                               "It will return basic layout statistics." ) );

    mainSizer->Add( m_resultText, 1, wxEXPAND | wxALL, 10 );

    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );

    m_analyzeBtn = new wxButton( this, wxID_ANY, _( "Analyze Current Board" ) );
    m_analyzeBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onAnalyzeClicked, this );
    buttonSizer->Add( m_analyzeBtn, 0, wxRIGHT, 10 );

    wxButton* closeBtn = new wxButton( this, wxID_CLOSE, _( "Close" ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        EndModal( wxID_CLOSE );
    } );
    buttonSizer->Add( closeBtn, 0 );

    mainSizer->Add( buttonSizer, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    SetSizer( mainSizer );
    Layout();

    finishDialogSettings();
}


DIALOG_AI_LAYOUT_ANALYSIS::~DIALOG_AI_LAYOUT_ANALYSIS()
{
}


wxString DIALOG_AI_LAYOUT_ANALYSIS::buildBoardContextJson( BOARD* aBoard ) const
{
    int footprintCount = static_cast<int>( aBoard->Footprints().size() );

    int trackCount = 0;
    int viaCount   = 0;

    for( PCB_TRACK* t : aBoard->Tracks() )
        ( t->Type() == PCB_VIA_T ) ? viaCount++ : trackCount++;

    unsigned netCount = aBoard->GetNetCount();

    nlohmann::json j;
    j["type"] = "pcb_context";
    j["board"]["footprint_count"] = footprintCount;
    j["board"]["track_count"]     = trackCount;
    j["board"]["via_count"]       = viaCount;
    j["board"]["net_count"]       = netCount;

    wxFileName fn = aBoard->GetFileName();
    j["board"]["filename"] = fn.GetFullName().ToStdString();

    // ---- A1: Layer stackup ----
    int copperLayerCount = aBoard->GetCopperLayerCount();
    j["board"]["layer_count"] = copperLayerCount;

    nlohmann::json layersArr = nlohmann::json::array();
    for( int i = 0; i < copperLayerCount; i++ )
    {
        PCB_LAYER_ID layerId = static_cast<PCB_LAYER_ID>( i );

        nlohmann::json layerObj;
        layerObj["name"] = aBoard->GetLayerName( layerId ).ToStdString();
        layerObj["type"] = LAYER::ShowType( aBoard->GetLayerType( layerId ) );

        layersArr.push_back( layerObj );
    }
    j["board"]["layers"] = layersArr;

    // ---- A2: Board dimensions ----
    BOX2I bbox = aBoard->ComputeBoundingBox( false, false );
    j["board"]["board_width_mm"]  = pcbIUScale.IUTomm( bbox.GetWidth() );
    j["board"]["board_height_mm"] = pcbIUScale.IUTomm( bbox.GetHeight() );

    // ---- A3: Design rules summary ----
    BOARD_DESIGN_SETTINGS& dsnSettings = aBoard->GetDesignSettings();
    j["board"]["design_rules"]["min_track_width_mm"]  = pcbIUScale.IUTomm( dsnSettings.m_TrackMinWidth );
    j["board"]["design_rules"]["min_clearance_mm"]    = pcbIUScale.IUTomm( dsnSettings.m_MinClearance );
    j["board"]["design_rules"]["min_via_diameter_mm"] = pcbIUScale.IUTomm( dsnSettings.m_ViasMinSize );
    j["board"]["design_rules"]["min_via_drill_mm"]    = pcbIUScale.IUTomm( dsnSettings.m_MinThroughDrill );

    return wxString::FromUTF8( j.dump( 2 ) );
}


void DIALOG_AI_LAYOUT_ANALYSIS::onAnalyzeClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    if( !m_frame )
    {
        m_resultText->SetValue( _( "Error: No PCB editor frame available." ) );
        return;
    }

    BOARD* board = m_frame->GetBoard();

    if( !board )
    {
        m_resultText->SetValue( _( "Error: No board loaded." ) );
        return;
    }

    int footprintCount = static_cast<int>( board->Footprints().size() );

    int trackCount = 0;
    int viaCount   = 0;

    for( PCB_TRACK* t : board->Tracks() )
    {
        if( t->Type() == PCB_VIA_T )
            viaCount++;
        else
            trackCount++;
    }

    unsigned netCount = board->GetNetCount();

    wxString msg;
    msg.Printf( "%s\n\n"
                "  %-20s %d\n"
                "  %-20s %d\n"
                "  %-20s %d\n"
                "  %-20s %u\n"
                "  %-20s %d\n",
                _( "Board Analysis Results" ),
                _( "Footprint count:" ), footprintCount,
                _( "Track count:" ), trackCount,
                _( "Via count:" ), viaCount,
                _( "Net count:" ), netCount,
                _( "Copper layers:" ), board->GetCopperLayerCount() );

    // Layer details
    msg += wxT( "\n" ) + _( "Layer stackup:" ) + wxT( "\n" );
    for( int i = 0; i < board->GetCopperLayerCount(); i++ )
    {
        PCB_LAYER_ID layerId = static_cast<PCB_LAYER_ID>( i );
        msg += wxString::Format( wxT( "  %-20s (%s)\n" ),
                                 board->GetLayerName( layerId ),
                                 LAYER::ShowType( board->GetLayerType( layerId ) ) );
    }

    // Board dimensions
    BOX2I bbox = board->ComputeBoundingBox( false, false );
    msg += wxString::Format( wxT( "\n%s %.2f x %.2f mm\n" ),
                             _( "Board size:" ),
                             pcbIUScale.IUTomm( bbox.GetWidth() ),
                             pcbIUScale.IUTomm( bbox.GetHeight() ) );

    // Design rules
    BOARD_DESIGN_SETTINGS& dsnSettings = board->GetDesignSettings();
    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-28s %.3f mm\n"
                                  "  %-28s %.3f mm\n"
                                  "  %-28s %.3f mm\n"
                                  "  %-28s %.3f mm\n" ),
                             _( "Design rules:" ),
                             _( "Min track width:" ),
                             pcbIUScale.IUTomm( dsnSettings.m_TrackMinWidth ),
                             _( "Min clearance:" ),
                             pcbIUScale.IUTomm( dsnSettings.m_MinClearance ),
                             _( "Min via diameter:" ),
                             pcbIUScale.IUTomm( dsnSettings.m_ViasMinSize ),
                             _( "Min via drill:" ),
                             pcbIUScale.IUTomm( dsnSettings.m_MinThroughDrill ) );

    wxString jsonStr = buildBoardContextJson( board );
    msg += wxT( "\n\nJSON Context:\n" ) + jsonStr;

    m_resultText->SetValue( msg );
}
