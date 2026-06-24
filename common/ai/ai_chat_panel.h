/* KiCad AI - 现代化聊天面板 (侧边栏风格) */
#pragma once
#include "ai_api_client.h"
#include "ai_settings.h"
#include "ai_tool_executor.h"
#include <mutex>
#include <thread>
#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>

class wxButton;
class wxTextCtrl;
class wxRichTextCtrl;
class wxStaticText;
class wxSimplebook;

wxDECLARE_EVENT( AI_CHAT_DONE, wxThreadEvent );

// ===== 现代聊天面板 =====
class AI_CHAT_PANEL : public wxPanel
{
public:
    AI_CHAT_PANEL( wxWindow* aParent, AI_TOOL_EXECUTOR* aTools=nullptr );
    ~AI_CHAT_PANEL();

    void setSettings( const AI_SETTINGS& s );
    void setContextFn( std::function<wxString()> aFn ) { m_getCtx=aFn; }
    void setTitle( const wxString& t );
    void appendMsg( const wxString& aRole, const wxString& aMsg );
    void showWelcome();

    /// Clear all: display, LLM history, context, images, streaming buffer
    void clearAll();

    /// Hide the built-in header bar (when parent provides its own toolbar)
    void hideHeader();

    /// Update the status label text (e.g. "128 元件 | 45 网络")
    void showStatus( const wxString& aText );

    /// Preprocess user input before sending to LLM.
    /// Return true if handled locally (message already appended via appendMsg).
    std::function<bool(const wxString&)> onPreProcess;

    // Actions
    std::function<void()> onSettings, onClear, onUpload;

private:
    void onSend(wxCommandEvent&), onEnter(wxCommandEvent&);
    void onTimer(wxTimerEvent&), onDone(wxThreadEvent&);
    void onSettingsBtn(wxCommandEvent&);
    void onClearBtn(wxCommandEvent&);
    void onUploadBtn(wxCommandEvent&);
    void onTemplateBtn(wxCommandEvent&);

    void sendToLlm( const wxString& aInput, const std::vector<wxString>& aImages={} );
    wxString buildPrompt() const;
    void setThinking( bool b );
    void addBubble( const wxString& aRole, const wxString& aMsg );
    void initUI();

    // Props
    wxString m_title, m_sysCtx;
    AI_SETTINGS m_settings; AI_API_CLIENT m_llm;
    AI_TOOL_EXECUTOR* m_tools;
    std::function<wxString()> m_getCtx;
    bool m_busy;

    // Streaming
    wxTimer m_timer; std::thread* m_worker;
    wxString m_partial, m_pending; std::mutex m_mutex;

    // UI elements
    wxPanel* m_header;
    wxStaticText* m_titleLabel, *m_statusLabel;
    wxRichTextCtrl* m_chat;  // 对话气泡区
    wxTextCtrl* m_input;
    wxButton *m_sendBtn, *m_settingsBtn, *m_clearBtn, *m_uploadBtn, *m_templateBtn;
    std::vector<wxString> m_images; // pending images
};
