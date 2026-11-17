/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <sch_history_diff.h>
#include <string_utils.h>
#include <sexpr/sexpr_parser.h>
#include <wx/filename.h>
#include <wx/intl.h>

#include <algorithm>
#include <cctype>
#include <functional>
#include <iomanip>
#include <locale>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>

namespace
{
using NODE = SEXPR::SEXPR;

wxString atom( const NODE* aNode )
{
    if( !aNode )
        return wxEmptyString;

    if( aNode->IsString() )
    {
        wxString value = wxString::FromUTF8( aNode->GetString() );
        value.Replace( wxS( "\\\"" ), wxS( "\"" ) );
        value.Replace( wxS( "\\n" ), wxS( "\n" ) );
        value.Replace( wxS( "\\\\" ), wxS( "\\" ) );
        return value;
    }

    if( aNode->IsSymbol() )
        return wxString::FromUTF8( aNode->GetSymbol() );

    if( aNode->IsInteger() )
        return wxString::Format( wxS( "%lld" ), static_cast<long long>( aNode->GetLongInteger() ) );

    if( aNode->IsDouble() )
    {
        std::ostringstream number;
        number.imbue( std::locale::classic() );
        number << std::setprecision( 17 ) << aNode->GetDouble();
        return wxString::FromUTF8( number.str() );
    }

    return wxEmptyString;
}

wxString name( const NODE* aNode )
{
    return aNode && aNode->IsList() && aNode->GetNumberOfChildren()
                   ? atom( aNode->GetChild( 0 ) ) : wxEmptyString;
}

const NODE* child( const NODE* aNode, const wxString& aName )
{
    if( aNode && aNode->IsList() )
    {
        for( const NODE* node : *aNode->GetChildren() )
        {
            if( name( node ) == aName )
                return node;
        }
    }

    return nullptr;
}

wxString value( const NODE* aNode, size_t aIndex = 1 )
{
    return aNode && aNode->IsList() && aNode->GetNumberOfChildren() > aIndex
                   ? atom( aNode->GetChild( aIndex ) ) : wxEmptyString;
}

std::string canonical( const NODE* aNode )
{
    if( !aNode )
        return {};

    if( !aNode->IsList() )
        return aNode->IsString() ? "\"" + aNode->GetString() + "\"" : atom( aNode ).ToStdString();

    std::string result = "(";

    for( const NODE* node : *aNode->GetChildren() )
        result += canonical( node ) + " ";

    return result + ")";
}

// Named properties are unordered, while point sequences and other positional lists are ordered.
std::string canonicalObject( const NODE* aNode )
{
    std::vector<std::string> properties;
    std::string prefix;

    for( const NODE* node : *aNode->GetChildren() )
    {
        if( node->IsList() )
            properties.push_back( canonical( node ) );
        else
            prefix += canonical( node ) + " ";
    }

    std::sort( properties.begin(), properties.end() );

    for( const std::string& property : properties )
        prefix += property;

    return prefix;
}

std::string namedContents( const NODE* aRoot, const wxString& aName )
{
    std::vector<std::string> entries;

    if( aRoot )
    {
        for( const NODE* node : *aRoot->GetChildren() )
        {
            if( name( node ) == aName ) entries.push_back( canonicalObject( node ) );
        }
    }

    std::sort( entries.begin(), entries.end() );
    std::string result;
    for( const std::string& entry : entries ) result += entry;
    return result;
}

std::unique_ptr<NODE> parse( const std::string& aContent )
{
    // The generic s-expression parser accepts incomplete lists. History must never
    // report a corrupt/truncated snapshot as a valid, empty comparison.
    int depth = 0;
    bool quoted = false;
    bool closed = false;

    for( size_t i = 0; i < aContent.size(); ++i )
    {
        char c = aContent[i];

        if( quoted && c == '\\' )
        {
            ++i;
            continue;
        }

        if( c == '"' ) quoted = !quoted;
        if( quoted ) continue;
        if( c == '(' )
        {
            if( closed ) throw std::runtime_error( "Invalid schematic version data" );
            ++depth;
        }
        else if( c == ')' )
        {
            if( --depth < 0 ) throw std::runtime_error( "Invalid schematic version data" );
            if( depth == 0 ) closed = true;
        }
        else if( closed && !std::isspace( static_cast<unsigned char>( c ) ) )
            throw std::runtime_error( "Invalid schematic version data" );
    }

    if( quoted || depth != 0 || !closed )
        throw std::runtime_error( "Invalid schematic version data" );

    SEXPR::PARSER parser;
    auto root = parser.Parse( aContent );

    if( !root || name( root.get() ) != wxS( "kicad_sch" ) )
        throw std::runtime_error( "Invalid schematic version data" );

    return root;
}

using PROPERTIES = std::map<wxString, const NODE*>;

PROPERTIES fields( const NODE* aNode )
{
    PROPERTIES result;

    for( const NODE* node : *aNode->GetChildren() )
    {
        if( name( node ) == wxS( "property" ) )
            result[value( node )] = node;
    }

    return result;
}

wxString fieldValue( const NODE* aNode, const wxString& aName )
{
    PROPERTIES properties = fields( aNode );
    auto it = properties.find( aName );
    return it == properties.end() ? wxEmptyString : value( it->second, 2 );
}

wxString itemName( const NODE* aNode )
{
    wxString type = name( aNode );

    if( type == wxS( "symbol" ) )
    {
        wxString reference = fieldValue( aNode, wxS( "Reference" ) );
        wxString unit = value( child( aNode, wxS( "unit" ) ) );
        wxString result = reference.IsEmpty() ? value( child( aNode, wxS( "lib_id" ) ) ) : reference;

        if( !unit.IsEmpty() && unit != wxS( "1" ) )
            result += wxString::Format( _( " (unit %s)" ), unit );

        return result;
    }

    if( type == wxS( "wire" ) ) return _( "Wire" );
    if( type == wxS( "bus" ) ) return _( "Bus" );
    if( type == wxS( "junction" ) ) return _( "Junction" );
    if( type == wxS( "no_connect" ) ) return _( "No-connect marker" );
    if( type == wxS( "bus_entry" ) ) return _( "Bus entry" );
    if( type == wxS( "sheet" ) )
        return wxString::Format( _( "Sheet %s" ), fieldValue( aNode, wxS( "Sheetname" ) ) );
    if( type == wxS( "label" ) ) return wxString::Format( _( "Label %s" ), value( aNode ) );
    if( type == wxS( "global_label" ) ) return wxString::Format( _( "Global label %s" ), value( aNode ) );
    if( type == wxS( "hierarchical_label" ) ) return wxString::Format( _( "Hierarchical label %s" ), value( aNode ) );
    if( type == wxS( "text" ) || type == wxS( "text_box" ) )
        return wxString::Format( _( "Text %s" ), value( aNode ).Left( 60 ) );
    if( type == wxS( "image" ) ) return _( "Image" );
    if( type == wxS( "table" ) ) return _( "Table" );
    if( type == wxS( "group" ) ) return _( "Group" );
    if( type == wxS( "rule_area" ) ) return _( "Rule area" );
    if( type == wxS( "directive_label" ) || type == wxS( "netclass_flag" ) ) return _( "Directive label" );

    return _( "Graphic" );
}

wxString position( const NODE* aNode )
{
    const NODE* at = child( aNode, wxS( "at" ) );

    if( at )
        return wxS( "(" ) + value( at ) + wxS( ", " ) + value( at, 2 ) + wxS( ") mm" );

    return wxEmptyString;
}

wxString endpoints( const NODE* aNode )
{
    wxString result;
    const NODE* points = child( aNode, wxS( "pts" ) );

    if( points )
    {
        for( const NODE* point : *points->GetChildren() )
        {
            if( name( point ) != wxS( "xy" ) ) continue;
            if( !result.IsEmpty() ) result += wxS( " — " );
            result += wxS( "(" ) + value( point ) + wxS( ", " ) + value( point, 2 ) + wxS( ")" );
        }
    }

    return result;
}

void appendDetail( wxString& aDetails, const wxString& aLine )
{
    if( !aDetails.IsEmpty() )
        aDetails += wxS( "\n" );

    aDetails += aLine;
}

wxString modifiedDetails( const NODE* aBefore, const NODE* aAfter )
{
    wxString details;
    PROPERTIES oldFields = fields( aBefore );
    PROPERTIES newFields = fields( aAfter );
    std::set<wxString> fieldNames;

    for( const auto& [key, node] : oldFields ) fieldNames.insert( key );
    for( const auto& [key, node] : newFields ) fieldNames.insert( key );

    for( const wxString& key : fieldNames )
    {
        const NODE* oldField = oldFields.count( key ) ? oldFields.at( key ) : nullptr;
        const NODE* newField = newFields.count( key ) ? newFields.at( key ) : nullptr;
        wxString before = value( oldField, 2 );
        wxString after = value( newField, 2 );
        wxString label = key;
        if( key == wxS( "Value" ) ) label = _( "Value" );
        if( key == wxS( "Reference" ) ) label = _( "Reference" );
        if( key == wxS( "Footprint" ) ) label = _( "Footprint" );
        if( key == wxS( "Datasheet" ) ) label = _( "Datasheet" );

        if( !oldField )
            appendDetail( details, wxString::Format( _( "Added %s: %s" ), label, after ) );
        else if( !newField )
            appendDetail( details, wxString::Format( _( "Removed %s: %s" ), label, before ) );
        else if( before != after )
            appendDetail( details, label + wxS( ": " ) + before + wxS( " → " ) + after );
        else if( canonicalObject( oldField ) != canonicalObject( newField ) )
            appendDetail( details, wxString::Format( _( "%s position or appearance changed" ), label ) );
    }

    if( position( aBefore ) != position( aAfter ) )
        appendDetail( details, _( "Position" ) + wxS( ": " ) + position( aBefore )
                               + wxS( " → " ) + position( aAfter ) );

    if( value( child( aBefore, wxS( "at" ) ), 3 ) != value( child( aAfter, wxS( "at" ) ), 3 )
        || canonical( child( aBefore, wxS( "mirror" ) ) ) != canonical( child( aAfter, wxS( "mirror" ) ) ) )
        appendDetail( details, _( "Rotation or mirroring changed" ) );

    if( value( aBefore ) != value( aAfter ) )
        appendDetail( details, _( "Text" ) + wxS( ": " ) + value( aBefore ) + wxS( " → " ) + value( aAfter ) );

    if( canonical( child( aBefore, wxS( "pts" ) ) ) != canonical( child( aAfter, wxS( "pts" ) ) ) )
        appendDetail( details, _( "Endpoints or path changed" ) + wxS( ": " )
                               + endpoints( aBefore ) + wxS( " → " ) + endpoints( aAfter ) );

    const std::pair<const char*, wxString> attributes[] = {
        { "lib_id", _( "Symbol" ) }, { "unit", _( "Unit" ) },
        { "in_bom", _( "Include in bill of materials" ) },
        { "on_board", _( "Include on board" ) }, { "exclude_from_sim", _( "Exclude from simulation" ) },
        { "dnp", _( "Do not populate" ) }, { "instances", _( "Sheet instances or references" ) },
        { "pin", _( "Sheet pins" ) }, { "stroke", _( "Line appearance" ) },
        { "size", _( "Size" ) }, { "effects", _( "Text appearance" ) }, { "shape", _( "Shape" ) }
    };

    for( const auto& [key, label] : attributes )
    {
        const NODE* before = child( aBefore, wxString::FromUTF8( key ) );
        const NODE* after = child( aAfter, wxString::FromUTF8( key ) );

        if( canonical( before ) != canonical( after ) )
        {
            wxString oldValue = value( before );
            wxString newValue = value( after );

            if( !oldValue.IsEmpty() || !newValue.IsEmpty() )
                appendDetail( details, label + wxS( ": " ) + oldValue + wxS( " → " ) + newValue );
            else
                appendDetail( details, wxString::Format( _( "%s changed" ), label ) );
        }
    }

    return details.IsEmpty() ? _( "Properties or graphics changed" ) : details;
}

using OBJECTS = std::map<wxString, const NODE*>;

OBJECTS objects( const NODE* aRoot )
{
    OBJECTS result;

    if( !aRoot ) return result;

    for( const NODE* node : *aRoot->GetChildren() )
    {
        wxString uuid = value( child( node, wxS( "uuid" ) ) );

        if( !uuid.IsEmpty() )
        {
            if( !result.emplace( uuid, node ).second )
                throw std::runtime_error( "Duplicate schematic object UUID" );
        }
    }

    return result;
}

std::map<wxString, std::string> librarySymbols( const NODE* aRoot )
{
    std::map<wxString, std::string> result;
    const NODE* symbols = child( aRoot, wxS( "lib_symbols" ) );

    if( symbols )
    {
        for( const NODE* symbol : *symbols->GetChildren() )
        {
            if( name( symbol ) == wxS( "symbol" ) )
                result[value( symbol )] = canonicalObject( symbol );
        }
    }

    return result;
}
}


std::vector<SCH_HISTORY_CHANGE> CompareSchematicVersions( const SCH_HISTORY_FILES& aBefore,
                                                          const SCH_HISTORY_FILES& aAfter )
{
    std::vector<SCH_HISTORY_CHANGE> changes;
    std::set<wxString> files;
    for( const auto& [path, content] : aBefore ) files.insert( path );
    for( const auto& [path, content] : aAfter ) files.insert( path );

    for( const wxString& file : files )
    {
        if( aBefore.count( file ) && aAfter.count( file ) && aBefore.at( file ) == aAfter.at( file ) )
            continue;

        auto before = aBefore.count( file ) ? parse( aBefore.at( file ) ) : nullptr;
        auto after = aAfter.count( file ) ? parse( aAfter.at( file ) ) : nullptr;
        OBJECTS oldObjects = objects( before.get() );
        OBJECTS newObjects = objects( after.get() );
        auto oldSymbols = librarySymbols( before.get() );
        auto newSymbols = librarySymbols( after.get() );

        for( const auto& [uuid, node] : oldObjects )
        {
            if( !newObjects.count( uuid ) )
                changes.push_back( { SCH_HISTORY_CHANGE_KIND::REMOVED, file, uuid, itemName( node ),
                                     _( "Removed" ) + wxS( " " ) + itemName( node )
                                     + ( position( node ).IsEmpty() ? wxEmptyString : wxS( " · " ) + position( node ) ) } );
        }

        for( const auto& [uuid, node] : newObjects )
        {
            auto old = oldObjects.find( uuid );

            if( old == oldObjects.end() )
            {
                wxString details = _( "Added" ) + wxS( " " ) + itemName( node );
                wxString symbolValue = fieldValue( node, wxS( "Value" ) );

                if( !symbolValue.IsEmpty() ) details += wxS( " · " ) + symbolValue;
                if( !position( node ).IsEmpty() ) details += wxS( " · " ) + position( node );

                changes.push_back( { SCH_HISTORY_CHANGE_KIND::ADDED, file, uuid, itemName( node ), details } );
            }
            else
            {
                wxString libId = value( child( node, wxS( "lib_id" ) ) );
                bool libraryChanged = name( node ) == wxS( "symbol" )
                                      && oldSymbols[libId] != newSymbols[libId];
                bool objectChanged = canonicalObject( old->second ) != canonicalObject( node );

                if( libraryChanged || objectChanged )
                {
                    wxString details = objectChanged ? modifiedDetails( old->second, node ) : wxEmptyString;
                    if( libraryChanged ) appendDetail( details, _( "Symbol graphics or pin definitions changed" ) );
                    changes.push_back( { SCH_HISTORY_CHANGE_KIND::MODIFIED, file, uuid, itemName( node ), details } );
                }
            }
        }

        const std::pair<const char*, wxString> settings[] = {
            { "paper", _( "Page size" ) }, { "title_block", _( "Title block" ) },
            { "bus_alias", _( "Bus definitions" ) }, { "net_chain", _( "Net chains" ) },
            { "embedded_files", _( "Embedded files" ) }, { "embedded_fonts", _( "Embedded fonts" ) },
            { "sheet_instances", _( "Sheet instances or references" ) },
            { "symbol_instances", _( "Sheet instances or references" ) }
        };

        for( const auto& [key, label] : settings )
        {
            if( namedContents( before.get(), wxString::FromUTF8( key ) )
                != namedContents( after.get(), wxString::FromUTF8( key ) ) )
                changes.push_back( { before && after ? SCH_HISTORY_CHANGE_KIND::MODIFIED
                                                    : after ? SCH_HISTORY_CHANGE_KIND::ADDED
                                                            : SCH_HISTORY_CHANGE_KIND::REMOVED,
                                     file, wxEmptyString, label, wxString::Format( _( "%s changed" ), label ) } );
        }
    }

    std::stable_sort( changes.begin(), changes.end(),
            []( const SCH_HISTORY_CHANGE& a, const SCH_HISTORY_CHANGE& b )
            {
                if( a.file != b.file ) return a.file < b.file;
                return StrNumCmp( a.item, b.item, true ) < 0;
            } );

    return changes;
}


SCH_HISTORY_FILES SelectSchematicHistoryHierarchy( const SCH_HISTORY_FILES& aFiles,
                                                    const std::vector<wxString>& aRootFiles )
{
    SCH_HISTORY_FILES result;
    std::set<wxString> visiting;

    std::function<void( wxString )> visit = [&]( wxString file )
    {
        file.Replace( wxS( "\\" ), wxS( "/" ) );

        if( visiting.count( file ) )
            throw std::runtime_error( "Circular sheet references in this schematic version" );

        if( result.count( file ) ) return;

        auto it = aFiles.find( file );

        if( it == aFiles.end() )
            throw std::runtime_error( "A sheet is missing from this schematic version: " + file.ToStdString() );

        result.emplace( *it );
        visiting.insert( file );
        auto root = parse( it->second );

        for( const NODE* node : *root->GetChildren() )
        {
            if( name( node ) != wxS( "sheet" ) ) continue;

            wxString sheetFile = fieldValue( node, wxS( "Sheetfile" ) );
            wxFileName path( sheetFile );

            if( sheetFile.IsEmpty() || path.IsAbsolute() )
                throw std::runtime_error( "An external sheet cannot be loaded from version history" );

            // Normalize against a synthetic root and reject traversal outside it.
            wxFileName rooted( wxS( "/snapshot/" ) + wxFileName( file ).GetPathWithSep( wxPATH_UNIX ) + sheetFile,
                               wxPATH_UNIX );
            rooted.Normalize( wxPATH_NORM_DOTS, wxEmptyString, wxPATH_UNIX );
            wxString relative = rooted.GetFullPath( wxPATH_UNIX );

            if( !relative.StartsWith( wxS( "/snapshot/" ) ) )
                throw std::runtime_error( "An external sheet cannot be loaded from version history" );

            visit( relative.Mid( 10 ) );
        }

        visiting.erase( file );
    };

    for( const wxString& file : aRootFiles ) visit( file );

    return result;
}
