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

    // ---- A4: Footprint list ----
    nlohmann::json footprintArr = nlohmann::json::array();
    for( FOOTPRINT* fp : aBoard->Footprints() )
    {
        nlohmann::json fpObj;
        fpObj["ref"]  = fp->GetReference().ToStdString();
        fpObj["value"] = fp->GetValue().ToStdString();
        fpObj["layer"] = aBoard->GetLayerName( fp->GetLayer() ).ToStdString();
        fpObj["pads"]  = static_cast<int>( fp->Pads().size() );
        fpObj["lib"]   = fp->GetFPIDAsString().ToStdString();

        int attrs = fp->GetAttributes();
        if( attrs & FP_SMD )
            fpObj["attr"] = "SMD";
        else if( attrs & FP_THROUGH_HOLE )
            fpObj["attr"] = "THT";
        else
            fpObj["attr"] = "Other";

        if( attrs & FP_DNP )
            fpObj["dnp"] = true;
        if( attrs & FP_EXCLUDE_FROM_BOM )
            fpObj["exclude_from_bom"] = true;
        if( attrs & FP_EXCLUDE_FROM_POS_FILES )
            fpObj["exclude_from_pos"] = true;

        footprintArr.push_back( fpObj );
    }
    j["footprints"] = footprintArr;

    // ---- A5: Net details ----
    nlohmann::json netArr = nlohmann::json::array();
    for( NETINFO_ITEM* netItem : aBoard->GetNetInfo() )
    {
        nlohmann::json netObj;
        netObj["name"]      = netItem->GetNetname().ToStdString();
        netObj["code"]      = netItem->GetNetCode();

        if( netItem->GetNetClass() )
            netObj["netclass"] = netItem->GetNetClass()->GetName().ToStdString();
        else
            netObj["netclass"] = "Default";

        netObj["node_count"] = static_cast<int>( aBoard->GetNodesCount( netItem->GetNetCode() ) );

        netArr.push_back( netObj );
    }
    j["nets"] = netArr;

    // ---- A6: Via type summary ----
    int viaThrough    = 0;
    int viaBlind      = 0;
    int viaBuried     = 0;
    int viaMicrovia   = 0;

    for( PCB_TRACK* t : aBoard->Tracks() )
    {
        if( t->Type() != PCB_VIA_T )
            continue;

        PCB_VIA* via = static_cast<PCB_VIA*>( t );

        switch( via->GetViaType() )
        {
        case VIATYPE::THROUGH:   viaThrough++;  break;
        case VIATYPE::BLIND:     viaBlind++;    break;
        case VIATYPE::BURIED:    viaBuried++;   break;
        case VIATYPE::MICROVIA:  viaMicrovia++; break;
        default:                                  break;
        }
    }

    j["via_summary"]["total"]       = viaThrough + viaBlind + viaBuried + viaMicrovia;
    j["via_summary"]["through"]     = viaThrough + viaBlind + viaBuried;
    j["via_summary"]["microvia"]    = viaMicrovia;

    // ---- A7: Zone summary ----
    nlohmann::json zoneArr = nlohmann::json::array();
    int zoneCount = 0;
    for( ZONE* zone : aBoard->Zones() )
    {
        nlohmann::json zoneObj;
        zoneObj["name"]         = zone->GetZoneName().ToStdString();
        zoneObj["layer"]        = aBoard->GetLayerName( zone->GetLayer() ).ToStdString();
        zoneObj["net"]          = zone->GetNetname().ToStdString();
        zoneObj["is_copper"]    = zone->IsOnCopperLayer();
        zoneObj["is_rule_area"] = zone->GetIsRuleArea();

        zoneArr.push_back( zoneObj );
        zoneCount++;
    }
    j["zone_summary"]["total"] = zoneCount;
    j["zone_summary"]["zones"] = zoneArr;

    // ---- A8: DRC summary ----
    int drcErrors     = 0;
    int drcWarnings   = 0;
    int drcExclusions = 0;

    for( PCB_MARKER* marker : aBoard->Markers() )
    {
        SEVERITY severity = marker->GetSeverity();

        if( marker->IsTreatedAsExcluded() )
            drcExclusions++;
        else if( severity == RPT_SEVERITY_ERROR )
            drcErrors++;
        else if( severity == RPT_SEVERITY_WARNING )
            drcWarnings++;
    }

    j["drc_summary"]["total"]      = drcErrors + drcWarnings + drcExclusions;
    j["drc_summary"]["errors"]     = drcErrors;
    j["drc_summary"]["warnings"]   = drcWarnings;
    j["drc_summary"]["exclusions"] = drcExclusions;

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

    // ---- A4: Footprint overview ----
    int fpSMD = 0;
    int fpTHT = 0;
    for( FOOTPRINT* fp : board->Footprints() )
    {
        if( fp->GetAttributes() & FP_SMD )
            fpSMD++;
        else if( fp->GetAttributes() & FP_THROUGH_HOLE )
            fpTHT++;
    }
    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-20s %d (%d SMD, %d THT)\n" ),
                             _( "Footprint overview:" ),
                             _( "Total:" ), footprintCount, fpSMD, fpTHT );

    // Show first 15 footprints
    int fpCount = 0;
    for( FOOTPRINT* fp : board->Footprints() )
    {
        if( fpCount >= 15 )
        {
            msg += wxString::Format( wxT( "  ... (%d more)\n" ),
                                     footprintCount - 15 );
            break;
        }
        msg += wxString::Format( wxT( "  %-12s %-20s %s (%d pads)\n" ),
                                 fp->GetReference(), fp->GetValue(),
                                 board->GetLayerName( fp->GetLayer() ),
                                 static_cast<int>( fp->Pads().size() ) );
        fpCount++;
    }

    // ---- A5-A6: Net & via info ----
    // Count vias by type
    int viaThr = 0;
    int viaBb  = 0;
    int viaUv  = 0;
    for( PCB_TRACK* t : board->Tracks() )
    {
        if( t->Type() != PCB_VIA_T )
            continue;
        PCB_VIA* via = static_cast<PCB_VIA*>( t );
        switch( via->GetViaType() )
        {
        case VIATYPE::THROUGH:   viaThr++;  break;
        case VIATYPE::BLIND:     viaBb++;   break;
        case VIATYPE::BURIED:    viaBb++;   break;
        case VIATYPE::MICROVIA:  viaUv++;   break;
        }
    }
    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-28s %u (%d nodes)\n"
                                  "  %-28s %d (through/blind: %d, microvia: %d)\n" ),
                             _( "Connectivity:" ),
                             _( "Nets:" ), netCount, board->GetNodesCount(),
                             _( "Vias:" ), viaCount, viaThr + viaBb, viaUv );

    // Show first 10 nets
    int netShown = 0;
    for( NETINFO_ITEM* netItem : board->GetNetInfo() )
    {
        if( netShown >= 10 )
            break;
        wxString ncName = netItem->GetNetClass() ? netItem->GetNetClass()->GetName() : _( "Default" );
        msg += wxString::Format( wxT( "  %-20s  %-12s  %d pads\n" ),
                                 netItem->GetNetname(),
                                 ncName,
                                 static_cast<int>( board->GetNodesCount( netItem->GetNetCode() ) ) );
        netShown++;
    }
    if( static_cast<unsigned>( netShown ) < netCount )
        msg += wxString::Format( wxT( "  ... (%d more nets)\n" ), netCount - netShown );

    // ---- A7: Zone summary ----
    int zoneCount = static_cast<int>( board->Zones().size() );
    int copperZones = 0;
    for( ZONE* zone : board->Zones() )
    {
        if( zone->IsOnCopperLayer() )
            copperZones++;
    }
    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-20s %d (%d copper, %d other)\n" ),
                             _( "Zones:" ),
                             _( "Total:" ), zoneCount, copperZones, zoneCount - copperZones );

    // Show zone list
    for( ZONE* zone : board->Zones() )
    {
        msg += wxString::Format( wxT( "  %-20s %-12s net: %s%s\n" ),
                                 zone->GetZoneName(),
                                 board->GetLayerName( zone->GetLayer() ),
                                 zone->GetNetname().IsEmpty() ? _( "(none)" ) : zone->GetNetname(),
                                 zone->GetIsRuleArea() ? _( " [rule area]" ) : wxT( "" ) );
    }

    // ---- A8: DRC summary ----
    int drcErrors     = 0;
    int drcWarnings   = 0;
    int drcExclusions = 0;
    for( PCB_MARKER* marker : board->Markers() )
    {
        if( marker->IsTreatedAsExcluded() )
            drcExclusions++;
        else
        {
            SEVERITY sev = marker->GetSeverity();
            if( sev == RPT_SEVERITY_ERROR )
                drcErrors++;
            else if( sev == RPT_SEVERITY_WARNING )
                drcWarnings++;
        }
    }
    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n" ),
                             _( "DRC Summary:" ),
                             _( "Total violations:" ), drcErrors + drcWarnings + drcExclusions,
                             _( "Errors:" ), drcErrors,
                             _( "Warnings:" ), drcWarnings,
                             _( "Exclusions:" ), drcExclusions );

    wxString jsonStr = buildBoardContextJson( board );
    msg += wxT( "\n\nJSON Context:\n" ) + jsonStr;

    m_resultText->SetValue( msg );
}
