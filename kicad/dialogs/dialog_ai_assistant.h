#pragma once
#include <ai/ai_chat_webview.h>
#include <wx/dialog.h>
class DIALOG_AI_ASSISTANT : public wxDialog
{
public: DIALOG_AI_ASSISTANT( wxWindow* parent, const wxString& info );
private: AI_CHAT_WEBVIEW* m_chat;
};
