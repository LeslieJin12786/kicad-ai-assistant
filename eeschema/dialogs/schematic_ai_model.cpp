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

#include "schematic_ai_model.h"

#include <sch_connection.h>
#include <sch_field.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <template_fieldnames.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <wx/regex.h>


namespace
{
wxString shownField( SCH_SYMBOL* aSymbol, FIELD_T aField, const SCH_SHEET_PATH& aPath )
{
    if( SCH_FIELD* field = aSymbol->GetField( aField ) )
        return field->GetShownText( &aPath, false );

    return wxEmptyString;
}


wxString symbolKey( const wxString& aRef, const wxString& aSheetPath )
{
    // References are normally globally unique. The path suffix also preserves repeated-sheet
    // instances and unannotated symbols without silently overwriting an earlier instance.
    return aRef.Upper() + wxT( "@" ) + aSheetPath;
}


bool isGeneratedNet( const wxString& aNet )
{
    return aNet.StartsWith( wxT( "Net-(" ) ) || aNet.StartsWith( wxT( "unconnected-(" ) )
           || aNet.StartsWith( wxT( "Unconnected-(" ) );
}


double prefixMultiplier( wxChar aPrefix )
{
    switch( aPrefix )
    {
    case 'G': return 1e9;
    case 'M': return 1e6;
    case 'K': return 1e3;
    case 'R': return 1.0;
    case 'U': return 1e-6;
    case 'N': return 1e-9;
    case 'P': return 1e-12;
    default:  return 1.0;
    }
}
}


AI_COMPONENT_VALUE SCHEMATIC_AI_MODEL::ParseValue( const wxString& aReference,
                                                    const wxString& aValue )
{
    AI_COMPONENT_VALUE result;
    result.raw = aValue;

    wxString prefix = aReference.Left( 1 ).Upper();

    if( prefix == wxT( "R" ) )
        result.quantity = wxT( "resistance" );
    else if( prefix == wxT( "C" ) )
        result.quantity = wxT( "capacitance" );
    else if( prefix == wxT( "L" ) )
        result.quantity = wxT( "inductance" );
    else
        return result;

    const bool lowercaseMilli = result.quantity != wxT( "resistance" )
                                && aValue.Find( 'm' ) != wxNOT_FOUND;
    wxString text = aValue.Upper().Strip( wxString::both );
    text.Replace( wxT( "Ω" ), wxEmptyString );
    text.Replace( wxT( "OHMS" ), wxEmptyString );
    text.Replace( wxT( "OHM" ), wxEmptyString );
    text.Replace( wxT( "µ" ), wxT( "U" ) );
    text.Replace( wxT( "Μ" ), wxT( "U" ) );
    text.Replace( wxT( "UF" ), wxT( "U" ) );
    text.Replace( wxT( "NF" ), wxT( "N" ) );
    text.Replace( wxT( "PF" ), wxT( "P" ) );
    text.Replace( wxT( "UH" ), wxT( "U" ) );
    text.Replace( wxT( "NH" ), wxT( "N" ) );
    text.Replace( wxT( "MH" ), wxT( "M" ) );
    text.Replace( wxT( "F" ), wxEmptyString );
    text.Replace( wxT( "H" ), wxEmptyString );

    // Ignore common tolerance, voltage and package suffixes after the primary value.
    text = text.BeforeFirst( '/' );
    text = text.BeforeFirst( ',' );
    text = text.BeforeFirst( ';' );

    wxRegEx valuePattern(
            wxT( "^([0-9]+(?:\\.[0-9]+)?)[ ]*([GRKMUNP]?)[ ]*([0-9]*)(?:[ ]+.*)?$" ) );
    if( !valuePattern.Matches( text ) )
        return result;

    wxString leading = valuePattern.GetMatch( text, 1 );
    wxString scaleText = valuePattern.GetMatch( text, 2 );
    wxString trailing = valuePattern.GetMatch( text, 3 );
    double number = 0.0;

    if( !leading.ToDouble( &number ) )
        return result;

    wxChar scale = scaleText.IsEmpty() ? '\0' : scaleText[0];
    if( !trailing.IsEmpty() )
    {
        double fraction = 0.0;
        if( !trailing.ToDouble( &fraction ) )
            return result;

        number += fraction / std::pow( 10.0, static_cast<double>( trailing.length() ) );
    }

    result.value = number * ( lowercaseMilli && scale == 'M' ? 1e-3
                                                                : prefixMultiplier( scale ) );
    result.parsed = true;

    wxString unit = result.quantity == wxT( "resistance" ) ? wxT( "ohm" )
                    : result.quantity == wxT( "capacitance" ) ? wxT( "F" ) : wxT( "H" );
    result.normalized = wxString::Format( wxT( "%.9g %s" ), result.value, unit );
    return result;
}


void SCHEMATIC_AI_MODEL::Rebuild( SCHEMATIC& aSchematic )
{
    m_symbols.clear();
    m_nets.clear();
    m_findings.clear();
    m_pinCount = 0;
    m_parsedValueCount = 0;
    m_sheetCount = 0;

    for( const SCH_SHEET_PATH& path : aSchematic.Hierarchy() )
    {
        SCH_SCREEN* screen = path.LastScreen();
        if( !screen )
            continue;

        ++m_sheetCount;

        for( SCH_ITEM* item : screen->Items() )
        {
            if( item->Type() == SCH_MARKER_T )
            {
                auto* marker = static_cast<SCH_MARKER*>( item );
                if( marker->GetMarkerType() == MARKER_BASE::MARKER_ERC
                    && !marker->IsTreatedAsExcluded() )
                {
                    std::shared_ptr<RC_ITEM> ercItem = marker->GetRCItem();
                    if( ercItem )
                    {
                        wxString severity = marker->GetSeverity() == RPT_SEVERITY_ERROR
                                                    ? wxT( "error" )
                                            : marker->GetSeverity() == RPT_SEVERITY_WARNING
                                                    ? wxT( "warning" )
                                                    : wxT( "info" );
                        m_findings.push_back(
                                { severity, wxT( "kicad-erc:" ) + ercItem->GetSettingsKey(),
                                  path.PathHumanReadable( false ),
                                  ercItem->GetErrorMessage( true ),
                                  wxT( "Resolve or explicitly exclude this KiCad ERC marker." ) } );
                    }
                }

                continue;
            }

            if( item->Type() != SCH_SYMBOL_T )
                continue;

            auto* symbol = static_cast<SCH_SYMBOL*>( item );
            AI_SCHEMATIC_SYMBOL info;
            info.ref = symbol->GetRef( &path );
            info.value = shownField( symbol, FIELD_T::VALUE, path );
            info.footprint = shownField( symbol, FIELD_T::FOOTPRINT, path );
            info.datasheet = shownField( symbol, FIELD_T::DATASHEET, path );
            info.description = shownField( symbol, FIELD_T::DESCRIPTION, path );
            info.libId = symbol->GetSymbolIDAsString();
            info.sheet = path.GetPageNumber();
            info.sheetPath = path.PathHumanReadable( false );
            info.uuid = symbol->m_Uuid.AsString();
            info.unit = symbol->GetUnitSelection( &path );
            info.unitCount = symbol->GetUnitCount();
            info.dnp = symbol->GetDNP( &path, aSchematic.GetCurrentVariant() )
                       || path.GetDNP( aSchematic.GetCurrentVariant() );
            info.excludedFromBom = symbol->GetExcludedFromBOM( &path,
                                                                aSchematic.GetCurrentVariant() )
                                   || path.GetExcludedFromBOM( aSchematic.GetCurrentVariant() );
            info.excludedFromBoard = symbol->GetExcludedFromBoard(
                                             &path, aSchematic.GetCurrentVariant() )
                                     || path.GetExcludedFromBoard(
                                             aSchematic.GetCurrentVariant() );
            info.parsedValue = ParseValue( info.ref, info.value );

            for( const SCH_FIELD& field : symbol->GetFields() )
            {
                if( field.IsPrivate() )
                    continue;

                wxString name = field.GetCanonicalName();
                wxString value = field.GetShownText( &path, false );
                if( !name.IsEmpty() && !value.IsEmpty() )
                    info.fields[name] = value;
            }

            for( SCH_PIN* pin : symbol->GetPins( &path ) )
            {
                AI_SCHEMATIC_PIN endpoint;
                endpoint.ref = info.ref;
                endpoint.sheet = info.sheetPath;
                endpoint.number = pin->GetNumber();
                endpoint.name = pin->GetName();
                endpoint.type = pin->GetElectricalTypeName();
                endpoint.canonicalType = pin->GetCanonicalElectricalTypeName();
                // GetDefaultNetName() only creates a pin-derived fallback name. It does not
                // represent the resolved connection graph and therefore loses labels and wires.
                // Use the same resolved connection name as KiCad's netlist exporter.
                if( SCH_CONNECTION* connection = pin->Connection( &path ) )
                    endpoint.net = connection->Name();

                if( endpoint.net.IsEmpty() || endpoint.net == wxT( "<NO NET>" ) )
                    endpoint.net = pin->GetDefaultNetName( path );
                endpoint.visible = pin->IsVisible();
                endpoint.dnp = info.dnp;
                info.pins.push_back( endpoint );
                m_nets[endpoint.net].name = endpoint.net;
                m_nets[endpoint.net].pins.push_back( endpoint );
                ++m_pinCount;
            }

            wxString key = symbolKey( info.ref, path.PathAsString() );
            auto existing = m_symbols.find( key );
            if( existing == m_symbols.end() )
            {
                if( info.parsedValue.parsed )
                    ++m_parsedValueCount;

                m_symbols.emplace( key, std::move( info ) );
            }
            else
            {
                AI_SCHEMATIC_SYMBOL& combined = existing->second;
                if( combined.unitCount > 1 && info.unitCount > 1
                    && combined.libId == info.libId )
                {
                    // Multi-unit symbols are separate SCH_SYMBOL items but one reviewed
                    // component. Preserve every unit's pins.
                    combined.unit = 0;
                    combined.unitCount = std::max( combined.unitCount, info.unitCount );
                    combined.uuid += wxT( "," ) + info.uuid;
                    combined.pins.insert( combined.pins.end(), info.pins.begin(),
                                          info.pins.end() );
                    combined.fields.insert( info.fields.begin(), info.fields.end() );
                }
                else
                {
                    // Keep accidental duplicate references as separate review objects so the
                    // deterministic checker can report them.
                    m_symbols.emplace( key + wxT( "#" ) + info.uuid, std::move( info ) );
                }
            }
        }
    }

    runChecks();
}


const AI_SCHEMATIC_SYMBOL* SCHEMATIC_AI_MODEL::FindSymbol( const wxString& aReference ) const
{
    wxString wanted = aReference.Upper();

    for( const auto& [key, symbol] : m_symbols )
    {
        if( symbol.ref.Upper() == wanted )
            return &symbol;
    }

    return nullptr;
}


const AI_SCHEMATIC_NET* SCHEMATIC_AI_MODEL::FindNet( const wxString& aName ) const
{
    auto exact = m_nets.find( aName );
    if( exact != m_nets.end() )
        return &exact->second;

    for( const auto& [name, net] : m_nets )
    {
        if( name.CmpNoCase( aName ) == 0 )
            return &net;
    }

    return nullptr;
}


void SCHEMATIC_AI_MODEL::runChecks()
{
    std::map<wxString, std::vector<wxString>> references;

    for( const auto& [key, symbol] : m_symbols )
    {
        if( symbol.ref.StartsWith( wxT( "#" ) ) || symbol.dnp )
            continue;

        references[symbol.ref.Upper()].push_back( symbol.sheetPath );

        if( symbol.ref.Contains( wxT( "?" ) ) )
        {
            m_findings.push_back( { wxT( "error" ), wxT( "unannotated-symbol" ), symbol.ref,
                                   wxT( "The reference still contains '?'." ),
                                   wxT( "Annotate the schematic before release." ) } );
        }

        if( symbol.value.IsEmpty() || symbol.value == wxT( "~" ) )
        {
            m_findings.push_back( { wxT( "warning" ), wxT( "missing-value" ), symbol.ref,
                                   wxT( "Value field is empty." ),
                                   wxT( "Set a meaningful value or part number." ) } );
        }

        if( symbol.footprint.IsEmpty() && !symbol.excludedFromBoard )
        {
            m_findings.push_back( { wxT( "warning" ), wxT( "missing-footprint" ), symbol.ref,
                                   wxT( "No footprint is assigned." ),
                                   wxT( "Assign a footprint or exclude the symbol from the board." ) } );
        }

        wxString prefix = symbol.ref.Left( 1 ).Upper();

        if( ( prefix == wxT( "R" ) || prefix == wxT( "C" ) || prefix == wxT( "L" ) )
            && !symbol.parsedValue.parsed )
        {
            m_findings.push_back( { wxT( "info" ), wxT( "unparsed-passive-value" ), symbol.ref,
                                   wxString::Format( wxT( "Value '%s' could not be normalized." ),
                                                     symbol.value ),
                                   wxT( "Use a standard value such as 4K7, 100nF, or 10uH." ) } );
        }
    }

    for( const auto& [reference, sheets] : references )
    {
        if( sheets.size() > 1 )
        {
            wxString locations;
            for( const wxString& sheet : sheets )
            {
                if( !locations.IsEmpty() )
                    locations += wxT( ", " );
                locations += sheet;
            }

            m_findings.push_back( { wxT( "error" ), wxT( "duplicate-reference" ), reference,
                                   wxT( "The same reference occurs at: " ) + locations,
                                   wxT( "Re-annotate or correct the duplicate reference." ) } );
        }
    }

    for( const auto& [name, net] : m_nets )
    {
        if( name.IsEmpty() )
            continue;

        std::vector<const AI_SCHEMATIC_PIN*> activePins;
        for( const AI_SCHEMATIC_PIN& pin : net.pins )
        {
            if( !pin.dnp )
                activePins.push_back( &pin );
        }

        if( activePins.size() == 1 && isGeneratedNet( name ) )
        {
            const AI_SCHEMATIC_PIN& pin = *activePins.front();
            m_findings.push_back( { wxT( "warning" ), wxT( "single-pin-net" ),
                                   pin.ref + wxT( "." ) + pin.number,
                                   wxString::Format( wxT( "%s only contains one pin." ), name ),
                                   wxT( "Connect the pin or place an explicit no-connect marker." ) } );
        }

        std::vector<wxString> outputs;
        for( const AI_SCHEMATIC_PIN* pin : activePins )
        {
            wxString type = pin->canonicalType.Lower();
            if( type == wxT( "output" ) || type == wxT( "power output" ) )
                outputs.push_back( pin->ref + wxT( "." ) + pin->number );
        }

        if( outputs.size() > 1 )
        {
            wxString outputList;
            for( const wxString& output : outputs )
            {
                if( !outputList.IsEmpty() )
                    outputList += wxT( ", " );
                outputList += output;
            }

            m_findings.push_back( { wxT( "error" ), wxT( "multiple-outputs" ), name,
                                   wxString::Format( wxT( "%zu output pins share this net: %s" ),
                                                     outputs.size(), outputList ),
                                   wxT( "Verify that the outputs may be tied together." ) } );
        }
    }
}
