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
#include <map>
#include <vector>

#include <wx/event.h>
#include <wx/string.h>

class SCH_EDIT_FRAME;
class SCH_PIN;
class SCH_SYMBOL;
class SCH_SHEET_PATH;
class wxButton;
class wxTextCtrl;


/// Cached pin data for a single pin
struct CachedPin
{
    wxString number;
    wxString name;
    wxString type;
    wxString net;
};


/// Cached symbol data
struct CachedSymbol
{
    wxString ref;
    wxString value;
    wxString footprint;
    wxString libId;
    wxString sheet;
    int      unitCount = 0;
    std::vector<CachedPin> pins;
};


/// Cached net data
struct CachedNet
{
    wxString name;
    std::vector<CachedPin> pins;
    /// ref → pin list, for per-net lookup
    std::map<wxString, std::vector<CachedPin>> pinsByRef;
};


/**
 * Dialog for AI-powered analysis of the current schematic.
 *
 * Provides a conversational interface: user can query symbols, nets, and pins.
 */
class DIALOG_AI_SCHEMATIC_REVIEW : public DIALOG_SHIM
{
public:
    DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent );
    ~DIALOG_AI_SCHEMATIC_REVIEW();

private:
    void onAnalyzeClicked( wxCommandEvent& aEvent );
    void onSendClicked( wxCommandEvent& aEvent );
    void onInputEnter( wxCommandEvent& aEvent );

    /// Rebuild all in-memory caches from the current schematic
    void rebuildContextCache();

    /// Display chat-style message in result area
    void appendChat( const wxString& aRole, const wxString& aMessage );

    /// Command handlers (return response text)
    wxString handleHelp() const;
    wxString handleSummary() const;
    wxString handleFind( const wxString& aRef ) const;
    wxString handleNet(  const wxString& aNetName ) const;
    wxString handlePin(  const wxString& aRef, const wxString& aPinNum ) const;

    wxString buildSchematicContextJson() const;
    wxString buildSchematicContextSummary() const;

    void onSettingsClicked( wxCommandEvent& aEvent );

    /// Call LLM API with the given user message, return response text
    wxString callLlmApi( const wxString& aUserMessage );

    void loadSettings();
    void saveSettings();

    // ---- In-memory caches ----
    std::map<wxString, CachedSymbol>  m_symbolCache;  // key = reference (uppercased)
    std::map<wxString, CachedNet>     m_netCache;     // key = net name

    // ---- LLM settings ----
    wxString m_apiEndpoint;
    wxString m_apiKey;
    wxString m_apiModel;

    wxTextCtrl*     m_chatDisplay;
    wxTextCtrl*     m_inputBox;
    wxButton*       m_analyzeBtn;
    wxButton*       m_settingsBtn;
    wxButton*       m_sendBtn;
    SCH_EDIT_FRAME* m_frame;
    bool            m_contextLoaded;
};

#endif // DIALOG_AI_SCHEMATIC_REVIEW_H
