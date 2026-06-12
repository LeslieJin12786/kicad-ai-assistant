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

#ifndef DIALOG_AI_SCHEMATIC_REVIEW_H
#define DIALOG_AI_SCHEMATIC_REVIEW_H

#include <ai/ai_api_client.h>
#include <ai/ai_settings.h>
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


/// Cached pin data
struct CachedPin
{
    wxString number, name, type, net;
};

/// Cached symbol data
struct CachedSymbol
{
    wxString ref, value, footprint, libId, sheet;
    int unitCount = 0;
    std::vector<CachedPin> pins;
};

/// Cached net data
struct CachedNet
{
    wxString name;
    std::vector<CachedPin> pins;
    std::map<wxString, std::vector<CachedPin>> pinsByRef;
};


class DIALOG_AI_SCHEMATIC_REVIEW : public DIALOG_SHIM
{
public:
    DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent );
    ~DIALOG_AI_SCHEMATIC_REVIEW();

private:
    void onLoadClicked( wxCommandEvent& aEvent );
    void onSendClicked( wxCommandEvent& aEvent );
    void onInputEnter( wxCommandEvent& aEvent );
    void onSettingsClicked( wxCommandEvent& aEvent );
    void onClearHistoryClicked( wxCommandEvent& aEvent );

    void rebuildContextCache();
    void appendChat( const wxString& aRole, const wxString& aMessage );

    wxString handleHelp() const;
    wxString handleSummary() const;
    wxString handleFind( const wxString& aRef ) const;
    wxString handleNet(  const wxString& aNetName ) const;
    wxString handlePin(  const wxString& aRef, const wxString& aPinNum ) const;

    wxString buildContextSummary() const;
    wxString buildContextJson() const;

    // In-memory caches
    std::map<wxString, CachedSymbol> m_symbolCache;
    std::map<wxString, CachedNet>    m_netCache;

    AI_SETTINGS m_settings;
    AI_API_CLIENT m_llm;

    wxTextCtrl*     m_chatDisplay;
    wxTextCtrl*     m_inputBox;
    wxButton*       m_loadBtn;
    wxButton*       m_sendBtn;
    SCH_EDIT_FRAME* m_frame;
    bool            m_contextLoaded;
};

#endif
