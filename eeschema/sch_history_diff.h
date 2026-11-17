/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <map>
#include <string>
#include <vector>
#include <wx/string.h>

using SCH_HISTORY_FILES = std::map<wxString, std::string>;

enum class SCH_HISTORY_CHANGE_KIND
{
    ADDED,
    REMOVED,
    MODIFIED
};

struct SCH_HISTORY_CHANGE
{
    SCH_HISTORY_CHANGE_KIND kind;
    wxString               file;
    wxString               uuid;
    wxString               item;
    wxString               details;
};

/** Compare saved objects by UUID, ignoring file formatting and object ordering.
 *  Throws on invalid schematic data; callers must show the error instead of an empty diff. */
std::vector<SCH_HISTORY_CHANGE> CompareSchematicVersions( const SCH_HISTORY_FILES& aBefore,
                                                          const SCH_HISTORY_FILES& aAfter );

/** Select the saved hierarchy reachable from the top-level schematic files.
 *  External sheets are rejected so preview/restore never reads outside the snapshot. */
SCH_HISTORY_FILES SelectSchematicHistoryHierarchy( const SCH_HISTORY_FILES& aFiles,
                                                    const std::vector<wxString>& aRootFiles );
