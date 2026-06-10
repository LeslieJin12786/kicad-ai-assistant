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
#include <marker_base.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <template_fieldnames.h>
#include <sch_line.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <title_block.h>

#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>


DIALOG_AI_SCHEMATIC_REVIEW::DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Schematic Review" ),
                     wxDefaultPosition, wxSize( 550, 450 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    m_resultText = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );

    wxFont monoFont( 10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
    m_resultText->SetFont( monoFont );
    m_resultText->SetValue( _( "Click \"Analyze Current Schematic\" to start.\n"
                               "It will extract schematic context data for future AI review." ) );

    mainSizer->Add( m_resultText, 1, wxEXPAND | wxALL, 10 );

    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );

    m_analyzeBtn = new wxButton( this, wxID_ANY, _( "Analyze Current Schematic" ) );
    m_analyzeBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_SCHEMATIC_REVIEW::onAnalyzeClicked, this );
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


DIALOG_AI_SCHEMATIC_REVIEW::~DIALOG_AI_SCHEMATIC_REVIEW()
{
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildSchematicContextJson() const
{
    SCHEMATIC& sch = m_frame->Schematic();

    nlohmann::json j;
    j["type"] = "schematic_context";

    // ---- Basic info ----
    wxFileName fn( sch.GetFileName() );
    j["schematic"]["filename"] = fn.GetFullName().ToStdString();

    const TITLE_BLOCK& tb = sch.RootScreen()->GetTitleBlock();
    j["schematic"]["title"]     = tb.GetTitle().ToStdString();
    j["schematic"]["date"]      = tb.GetDate().ToStdString();
    j["schematic"]["revision"]  = tb.GetRevision().ToStdString();

    // ---- Sheet hierarchy ----
    SCH_SHEET_LIST sheetList = sch.Hierarchy();
    int sheetCount = static_cast<int>( sheetList.size() );
    j["schematic"]["sheet_count"] = sheetCount;

    nlohmann::json sheetsArr = nlohmann::json::array();
    int totalSymbols  = 0;
    int totalWires    = 0;
    int totalBuses    = 0;
    int totalJunctions = 0;
    int totalLabels   = 0;
    int totalGlabels   = 0;
    int totalHlabels   = 0;
    int totalSheetPins = 0;
    int totalPins      = 0;

    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        nlohmann::json sheetObj;
        sheetObj["page"]       = sheetPath.GetPageNumber().ToStdString();

        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        int symCount = 0;
        int wireCount = 0;
        int busCount  = 0;
        int junctionCount = 0;
        int labelCount = 0;
        int glabelCount = 0;
        int hlabelCount = 0;
        int sheetPinCount = 0;
        int pinCount   = 0;

        for( SCH_ITEM* item : screen->Items() )
        {
            switch( item->Type() )
            {
            case SCH_SYMBOL_T:
            {
                SCH_SYMBOL* sym = static_cast<SCH_SYMBOL*>( item );
                symCount++;
                pinCount += static_cast<int>( sym->GetPins().size() );
                break;
            }
            case SCH_LINE_T:
            {
                SCH_LINE* line = static_cast<SCH_LINE*>( item );
                if( line->GetLayer() == LAYER_WIRE )
                    wireCount++;
                else if( line->GetLayer() == LAYER_BUS )
                    busCount++;
                break;
            }
            case SCH_JUNCTION_T:
                junctionCount++;
                break;
            case SCH_LABEL_T:
                labelCount++;
                totalLabels++;
                break;
            case SCH_GLOBAL_LABEL_T:
                glabelCount++;
                totalGlabels++;
                break;
            case SCH_HIER_LABEL_T:
                hlabelCount++;
                totalHlabels++;
                break;
            case SCH_SHEET_PIN_T:
                sheetPinCount++;
                totalSheetPins++;
                break;
            case SCH_SHEET_T:
                // Sub-sheet symbol — not counted here, handled by sheet list
                break;
            default:
                break;
            }
        }

        sheetObj["symbols"]   = symCount;
        sheetObj["wires"]     = wireCount;
        sheetObj["buses"]     = busCount;
        sheetObj["junctions"] = junctionCount;
        sheetObj["labels"]    = labelCount;
        sheetObj["global_labels"]      = glabelCount;
        sheetObj["hierarchical_labels"] = hlabelCount;
        sheetObj["sheet_pins"] = sheetPinCount;
        sheetObj["pins"]       = pinCount;

        sheetsArr.push_back( sheetObj );

        totalSymbols   += symCount;
        totalWires     += wireCount;
        totalBuses     += busCount;
        totalJunctions += junctionCount;
        totalPins      += pinCount;
    }
    j["sheets"] = sheetsArr;

    j["schematic"]["total_symbols"]   = totalSymbols;
    j["schematic"]["total_pins"]      = totalPins;
    j["schematic"]["total_wires"]     = totalWires;
    j["schematic"]["total_buses"]     = totalBuses;
    j["schematic"]["total_junctions"] = totalJunctions;
    j["schematic"]["total_labels"]    = totalLabels;
    j["schematic"]["total_global_labels"]     = totalGlabels;
    j["schematic"]["total_hier_labels"]      = totalHlabels;
    j["schematic"]["total_sheet_pins"]       = totalSheetPins;

    // ---- Symbol list with pin details ----
    nlohmann::json symArr = nlohmann::json::array();
    // Collect net → pin connections map
    struct PinConnection
    {
        wxString ref;
        wxString pinNumber;
        wxString pinName;
        wxString pinType;
    };
    std::map<wxString, std::vector<PinConnection>> netPinMap;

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

            nlohmann::json symObj;
            symObj["ref"]       = sym->GetField( FIELD_T::REFERENCE )->GetText().ToStdString();
            symObj["value"]     = sym->GetField( FIELD_T::VALUE )->GetText().ToStdString();
            symObj["footprint"] = sym->GetField( FIELD_T::FOOTPRINT )->GetText().ToStdString();
            symObj["lib_id"]    = sym->GetSymbolIDAsString().ToStdString();
            symObj["unit_count"] = sym->GetUnitCount();
            symObj["sheet"]     = sheetPath.GetPageNumber().ToStdString();

            // ---- Pin details ----
            nlohmann::json pinsArr = nlohmann::json::array();
            std::vector<SCH_PIN*> symPins = sym->GetPins( &sheetPath );

            for( SCH_PIN* pin : symPins )
            {
                nlohmann::json pinObj;
                pinObj["number"] = pin->GetNumber().ToStdString();
                pinObj["name"]   = pin->GetName().ToStdString();
                pinObj["type"]   = pin->GetElectricalTypeName().ToStdString();

                wxString netName = pin->GetDefaultNetName( sheetPath );
                pinObj["net"]    = netName.ToStdString();

                pinsArr.push_back( pinObj );

                // Aggregate into net map (use value for power symbols)
                wxString symRef = sym->GetField( FIELD_T::REFERENCE )->GetText();
                if( symRef.StartsWith( wxT( "#PWR" ) ) )
                    symRef = sym->GetField( FIELD_T::VALUE )->GetText();

                netPinMap[netName].push_back( {
                        symRef,
                        pin->GetNumber(),
                        pin->GetName(),
                        pin->GetElectricalTypeName()
                } );
            }

            symObj["pins"] = pinsArr;
            symObj["pin_count"] = static_cast<int>( symPins.size() );

            symArr.push_back( symObj );
        }
    }
    j["symbols"] = symArr;

    // ---- Net connectivity ----
    nlohmann::json netArr = nlohmann::json::array();
    for( const auto& [netName, connections] : netPinMap )
    {
        nlohmann::json netObj;
        netObj["name"]    = netName.ToStdString();
        netObj["pin_count"] = static_cast<int>( connections.size() );

        nlohmann::json connArr = nlohmann::json::array();
        for( const PinConnection& pc : connections )
        {
            nlohmann::json connObj;
            connObj["ref"]       = pc.ref.ToStdString();
            connObj["pin"]       = pc.pinNumber.ToStdString();
            connObj["pin_name"]  = pc.pinName.ToStdString();
            connObj["pin_type"]  = pc.pinType.ToStdString();
            connArr.push_back( connObj );
        }
        netObj["connections"] = connArr;
        netArr.push_back( netObj );
    }
    j["nets"] = netArr;

    // ---- Global labels list ----
    nlohmann::json glabelArr = nlohmann::json::array();
    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_GLOBAL_LABEL_T )
                continue;

            SCH_GLOBALLABEL* glabel = static_cast<SCH_GLOBALLABEL*>( item );
            glabelArr.push_back( glabel->GetText().ToStdString() );
        }
    }
    j["global_labels"] = glabelArr;

    // ---- ERC summary ----
    int ercErrors     = 0;
    int ercWarnings   = 0;
    int ercExclusions = 0;

    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_MARKER_T )
                continue;

            SCH_MARKER* marker = static_cast<SCH_MARKER*>( item );

            if( marker->IsTreatedAsExcluded() )
                ercExclusions++;
            else
            {
                SEVERITY sev = marker->GetSeverity();
                if( sev == RPT_SEVERITY_ERROR )
                    ercErrors++;
                else if( sev == RPT_SEVERITY_WARNING )
                    ercWarnings++;
            }
        }
    }

    j["erc_summary"]["total"]      = ercErrors + ercWarnings + ercExclusions;
    j["erc_summary"]["errors"]     = ercErrors;
    j["erc_summary"]["warnings"]   = ercWarnings;
    j["erc_summary"]["exclusions"] = ercExclusions;

    return wxString::FromUTF8( j.dump( 2 ) );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onAnalyzeClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    SCHEMATIC& sch = m_frame->Schematic();

    SCH_SHEET_LIST sheetList = sch.Hierarchy();
    int sheetCount = static_cast<int>( sheetList.size() );

    int totalSymbols   = 0;
    int totalWires     = 0;
    int totalBuses     = 0;
    int totalJunctions = 0;
    int totalLabels    = 0;
    int totalGlabels   = 0;
    int totalHlabels   = 0;
    int totalSheetPins = 0;
    int totalPins      = 0;

    // Per-sheet data
    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            switch( item->Type() )
            {
            case SCH_SYMBOL_T:
                totalSymbols++;
                totalPins += static_cast<int>(
                        static_cast<SCH_SYMBOL*>( item )->GetPins().size() );
                break;
            case SCH_LINE_T:
            {
                SCH_LINE* line = static_cast<SCH_LINE*>( item );
                if( line->GetLayer() == LAYER_WIRE )
                    totalWires++;
                else if( line->GetLayer() == LAYER_BUS )
                    totalBuses++;
                break;
            }
            case SCH_JUNCTION_T:
                totalJunctions++;
                break;
            case SCH_LABEL_T:
                totalLabels++;
                break;
            case SCH_GLOBAL_LABEL_T:
                totalGlabels++;
                break;
            case SCH_HIER_LABEL_T:
                totalHlabels++;
                break;
            case SCH_SHEET_PIN_T:
                totalSheetPins++;
                break;
            default:
                break;
            }
        }
    }

    // Title block
    const TITLE_BLOCK& tb = sch.RootScreen()->GetTitleBlock();

    wxString msg;
    msg.Printf( "%s\n"
                "  %-28s %s\n"
                "  %-28s %s\n"
                "  %-28s %s\n",
                _( "Schematic Analysis Results" ),
                _( "Title:" ), tb.GetTitle().IsEmpty() ? _( "(none)" ) : tb.GetTitle(),
                _( "Date:" ), tb.GetDate().IsEmpty() ? _( "(none)" ) : tb.GetDate(),
                _( "Revision:" ), tb.GetRevision().IsEmpty() ? _( "(none)" ) : tb.GetRevision() );

    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n"
                                  "  %-28s %d\n" ),
                             _( "Overview:" ),
                             _( "Sheets:" ), sheetCount,
                             _( "Symbols:" ), totalSymbols,
                             _( "Pins:" ), totalPins,
                             _( "Wires:" ), totalWires,
                             _( "Buses:" ), totalBuses,
                             _( "Junctions:" ), totalJunctions,
                             _( "Local labels:" ), totalLabels,
                             _( "Global labels:" ), totalGlabels,
                             _( "Hierarchical labels:" ), totalHlabels,
                             _( "Sheet pins:" ), totalSheetPins );

    // Per-sheet breakdown
    msg += wxT( "\n" ) + _( "Sheet breakdown:" ) + wxT( "\n" );
    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        int ss = 0, sw = 0, sb = 0, sj = 0, sl = 0, sg = 0, sh = 0, sp = 0, sk = 0;
        for( SCH_ITEM* item : screen->Items() )
        {
            switch( item->Type() )
            {
            case SCH_SYMBOL_T:
                ss++;
                sk += static_cast<int>( static_cast<SCH_SYMBOL*>( item )->GetPins().size() );
                break;
            case SCH_LINE_T:
            {
                SCH_LINE* line = static_cast<SCH_LINE*>( item );
                if( line->GetLayer() == LAYER_WIRE ) sw++;
                else if( line->GetLayer() == LAYER_BUS ) sb++;
                break;
            }
            case SCH_JUNCTION_T:    sj++; break;
            case SCH_LABEL_T:       sl++; break;
            case SCH_GLOBAL_LABEL_T: sg++; break;
            case SCH_HIER_LABEL_T:  sh++; break;
            case SCH_SHEET_PIN_T:   sp++; break;
            default: break;
            }
        }

        msg += wxString::Format(
                wxT( "  %-20s page %-4s | sym: %3d  wire: %3d  bus: %2d  "
                     "jct: %3d  lbl: %2d  glbl: %2d  hlbl: %2d  shpin: %2d  pins: %3d\n" ),
                sheetPath.GetPageNumber(),
                sheetPath.GetPageNumber(),
                ss, sw, sb, sj, sl, sg, sh, sp, sk );
    }

    // Show global labels
    msg += wxT( "\n" ) + _( "Global labels:" ) + wxT( "\n" );
    int glabelShown = 0;
    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_GLOBAL_LABEL_T )
                continue;

            if( glabelShown >= 30 )
                break;

            SCH_GLOBALLABEL* gl = static_cast<SCH_GLOBALLABEL*>( item );
            msg += wxString::Format( wxT( "  %-30s [%s]\n" ),
                                     gl->GetText(),
                                     sheetPath.GetPageNumber() );
            glabelShown++;
        }
    }
    if( glabelShown >= 30 && totalGlabels > 30 )
        msg += wxString::Format( wxT( "  ... (%d more)\n" ), totalGlabels - 30 );

    // ERC summary
    int ercErrors     = 0;
    int ercWarnings   = 0;
    int ercExclusions = 0;
    for( const SCH_SHEET_PATH& sheetPath : sheetList )
    {
        SCH_SCREEN* screen = sheetPath.LastScreen();
        if( !screen )
            continue;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() != SCH_MARKER_T )
                continue;

            SCH_MARKER* marker = static_cast<SCH_MARKER*>( item );
            if( marker->IsTreatedAsExcluded() )
                ercExclusions++;
            else
            {
                SEVERITY sev = marker->GetSeverity();
                if( sev == RPT_SEVERITY_ERROR )
                    ercErrors++;
                else if( sev == RPT_SEVERITY_WARNING )
                    ercWarnings++;
            }
        }
    }

    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n"
                                  "  %-20s %d\n" ),
                             _( "ERC Summary:" ),
                             _( "Total violations:" ), ercErrors + ercWarnings + ercExclusions,
                             _( "Errors:" ), ercErrors,
                             _( "Warnings:" ), ercWarnings,
                             _( "Exclusions:" ), ercExclusions );

    // ---- Pin connectivity summary ----
    // Collect net info from all symbols
    struct ConnInfo { wxString ref; wxString pinNum; wxString pinName; wxString pinType; };
    std::map<wxString, std::vector<ConnInfo>> netConns;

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
            wxString symRef = sym->GetField( FIELD_T::REFERENCE )->GetText();
            // For power symbols with no real reference, use the value field instead
            if( symRef.StartsWith( wxT( "#PWR" ) ) )
                symRef = sym->GetField( FIELD_T::VALUE )->GetText();

            for( SCH_PIN* pin : sym->GetPins( &sheetPath ) )
            {
                wxString netName = pin->GetDefaultNetName( sheetPath );
                netConns[netName].push_back( {
                        symRef,
                        pin->GetNumber(),
                        pin->GetName(),
                        pin->GetElectricalTypeName()
                } );
            }
        }
    }

    msg += wxString::Format( wxT( "\n%s\n"
                                  "  %-20s %d\n" ),
                             _( "Pin Connectivity:" ),
                             _( "Signal nets:" ),
                             static_cast<int>( netConns.size() ) );

    // Show top nets by pin count (up to 15)
    std::vector<std::pair<wxString, std::vector<ConnInfo>>> sortedNets(
            netConns.begin(), netConns.end() );
    std::sort( sortedNets.begin(), sortedNets.end(),
               []( const auto& a, const auto& b )
               { return a.second.size() > b.second.size(); } );

    int netShown = 0;
    for( const auto& [netName, conns] : sortedNets )
    {
        if( netShown >= 15 )
            break;

        msg += wxString::Format( wxT( "  %-20s %d pins: " ),
                                 netName, static_cast<int>( conns.size() ) );

        // Show first few connections
        for( size_t ci = 0; ci < conns.size() && ci < 6; ci++ )
        {
            msg += wxString::Format( wxT( "%s.%s" ),
                                     conns[ci].ref, conns[ci].pinNum );
            if( ci + 1 < conns.size() && ci < 5 )
                msg += wxT( ", " );
        }
        if( conns.size() > 6 )
            msg += wxString::Format( wxT( " ..." ) );

        msg += wxT( "\n" );
        netShown++;
    }
    if( netShown < static_cast<int>( netConns.size() ) )
        msg += wxString::Format( wxT( "  ... (%d more nets)\n" ),
                                 static_cast<int>( netConns.size() ) - netShown );

    wxString jsonStr = buildSchematicContextJson();
    msg += wxT( "\n\nJSON Context:\n" ) + jsonStr;

    m_resultText->SetValue( msg );
}
