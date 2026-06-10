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
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

#ifndef DIALOG_AI_SCHEMATIC_REVIEW_H
#define DIALOG_AI_SCHEMATIC_REVIEW_H

#include <dialog_shim.h>

#include <wx/event.h>

class SCH_EDIT_FRAME;
class wxButton;
class wxTextCtrl;


/**
 * Dialog for AI-powered analysis of the current schematic.
 *
 * Extracts and displays schematic context data (sheet hierarchy, symbols,
 * labels, nets, ERC status) for future AI-assisted review features.
 */
class DIALOG_AI_SCHEMATIC_REVIEW : public DIALOG_SHIM
{
public:
    DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent );
    ~DIALOG_AI_SCHEMATIC_REVIEW();

private:
    void onAnalyzeClicked( wxCommandEvent& aEvent );

    wxString buildSchematicContextJson() const;

    wxTextCtrl*     m_resultText;
    wxButton*       m_analyzeBtn;
    SCH_EDIT_FRAME* m_frame;
};

#endif // DIALOG_AI_SCHEMATIC_REVIEW_H
