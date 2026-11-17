/* KiCad AI 助手 */
#include "dialog_ai_assistant.h"
#include <wx/sizer.h>

DIALOG_AI_ASSISTANT::DIALOG_AI_ASSISTANT( wxWindow* parent, const wxString& info )
    : wxDialog( parent, wxID_ANY, wxT("AI 助手"), wxDefaultPosition, wxSize(440,620),
                wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER|wxMAXIMIZE_BOX )
{
    m_chat = new AI_CHAT_WEBVIEW( this );
    m_chat->setContext( wxT("Project: ") + info );
    auto* s = new wxBoxSizer( wxVERTICAL );
    s->Add( m_chat, 1, wxEXPAND );
    SetSizer( s );

    // Modeless: just hide on close — do NOT Destroy() here because Edge WebView2
    // cleanup on the main thread can deadlock. The dialog stays alive (hidden)
    // and is reused next time ShowAiAssistant() is called. It gets properly
    // cleaned up via DestroyChildren() when the parent frame closes.
    Bind( wxEVT_CLOSE_WINDOW, [this]( wxCloseEvent& evt )
    {
        evt.Veto();
        Hide();
    } );
}
