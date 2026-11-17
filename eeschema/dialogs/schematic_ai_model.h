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

#pragma once

#include <map>
#include <vector>
#include <wx/string.h>

class SCHEMATIC;


/** A normalized value extracted from a schematic symbol's Value field. */
struct AI_COMPONENT_VALUE
{
    wxString raw;
    wxString normalized;
    wxString quantity;
    double   value = 0.0;
    bool     parsed = false;
};


/** One symbol pin endpoint in the project-level connectivity model. */
struct AI_SCHEMATIC_PIN
{
    wxString ref;
    wxString sheet;
    wxString number;
    wxString name;
    wxString type;
    wxString canonicalType;
    wxString net;
    bool     visible = true;
    bool     dnp = false;
};


/** One symbol instance, including all fields required for design review. */
struct AI_SCHEMATIC_SYMBOL
{
    wxString ref;
    wxString value;
    wxString footprint;
    wxString datasheet;
    wxString description;
    wxString libId;
    wxString sheet;
    wxString sheetPath;
    wxString uuid;
    int      unit = 0;
    int      unitCount = 0;
    bool     dnp = false;
    bool     excludedFromBom = false;
    bool     excludedFromBoard = false;
    AI_COMPONENT_VALUE parsedValue;
    std::map<wxString, wxString> fields;
    std::vector<AI_SCHEMATIC_PIN> pins;
};


/** A complete net. Endpoints are never truncated in this model. */
struct AI_SCHEMATIC_NET
{
    wxString name;
    std::vector<AI_SCHEMATIC_PIN> pins;
};


/** A deterministic review finding backed by project data. */
struct AI_SCHEMATIC_FINDING
{
    wxString severity;
    wxString rule;
    wxString location;
    wxString evidence;
    wxString recommendation;
};


/**
 * Project-level schematic snapshot for AI review and local queries.
 *
 * The snapshot resolves hierarchical instances and preserves complete component fields and
 * connectivity. It deliberately contains no UI or LLM code so both schematic AI entry points
 * can share it.
 */
class SCHEMATIC_AI_MODEL
{
public:
    void Rebuild( SCHEMATIC& aSchematic );

    const AI_SCHEMATIC_SYMBOL* FindSymbol( const wxString& aReference ) const;
    const AI_SCHEMATIC_NET* FindNet( const wxString& aName ) const;

    const std::map<wxString, AI_SCHEMATIC_SYMBOL>& Symbols() const { return m_symbols; }
    const std::map<wxString, AI_SCHEMATIC_NET>& Nets() const { return m_nets; }
    const std::vector<AI_SCHEMATIC_FINDING>& Findings() const { return m_findings; }

    int PinCount() const { return m_pinCount; }
    int ParsedValueCount() const { return m_parsedValueCount; }
    int SheetCount() const { return m_sheetCount; }

    static AI_COMPONENT_VALUE ParseValue( const wxString& aReference,
                                          const wxString& aValue );

private:
    void runChecks();

    std::map<wxString, AI_SCHEMATIC_SYMBOL> m_symbols;
    std::map<wxString, AI_SCHEMATIC_NET>    m_nets;
    std::vector<AI_SCHEMATIC_FINDING>       m_findings;
    int m_pinCount = 0;
    int m_parsedValueCount = 0;
    int m_sheetCount = 0;
};
