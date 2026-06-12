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

#ifndef DIALOG_AI_LAYOUT_ANALYSIS_H
#define DIALOG_AI_LAYOUT_ANALYSIS_H

#include <ai/ai_api_client.h>
#include <ai/ai_settings.h>
#include <dialog_shim.h>

#include <wx/event.h>

class PCB_EDIT_FRAME;
class BOARD;
class wxButton;
class wxTextCtrl;


class DIALOG_AI_LAYOUT_ANALYSIS : public DIALOG_SHIM
{
public:
    DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* aParent );
    ~DIALOG_AI_LAYOUT_ANALYSIS();

private:
    void onLoadClicked( wxCommandEvent& aEvent );
    void onSendClicked( wxCommandEvent& aEvent );
    void onInputEnter( wxCommandEvent& aEvent );
    void onSettingsClicked( wxCommandEvent& aEvent );
    void onClearHistoryClicked( wxCommandEvent& aEvent );

    void appendChat( const wxString& aRole, const wxString& aMsg );

    wxString buildContextSummary() const;
    wxString buildContextJson() const;

    // Command handlers
    wxString handleHelp() const;
    wxString handleSummary() const;
    wxString handleFind( const wxString& aRef ) const;
    wxString handleNet(  const wxString& aNetName ) const;

    AI_SETTINGS   m_settings;
    AI_API_CLIENT m_llm;

    wxTextCtrl*     m_chatDisplay;
    wxTextCtrl*     m_inputBox;
    wxButton*       m_loadBtn;
    wxButton*       m_sendBtn;
    PCB_EDIT_FRAME* m_frame;
    BOARD*          m_board;
    bool            m_contextLoaded;
};

#endif
