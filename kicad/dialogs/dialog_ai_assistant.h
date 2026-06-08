#pragma once

#include <wx/dialog.h>
#include <wx/textctrl.h>

class DIALOG_AI_ASSISTANT : public wxDialog
{
public:
    DIALOG_AI_ASSISTANT( wxWindow* parent, const wxString& aProjectInfo );

private:
    void OnSend( wxCommandEvent& event );
    void OnInputEnter( wxCommandEvent& event );

    wxTextCtrl* m_chatDisplay;
    wxTextCtrl* m_inputBox;
};