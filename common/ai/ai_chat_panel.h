/* KiCad AI - 现代化聊天面板 (侧边栏风格) */
#pragma once
#include "ai_api_client.h"
#include "ai_settings.h"
#include "ai_tool_executor.h"
#include "ai_input_composer.h"
#include <mutex>
#include <thread>
#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class wxButton;
class wxChoice;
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
    const AI_SETTINGS& getSettings() const { return m_settings; }

    /// Call when the owning dialog has its own AI_KNOWLEDGE_BASE, so the
    /// Settings dialog shows the knowledge-base persistence checkbox.
    void setHasKnowledgeBase( bool aHas ) { m_hasKnowledgeBase = aHas; }
    void setContextFn( std::function<wxString(const wxString&)> aFn ) { m_getCtx=aFn; }
    void setTitle( const wxString& t );
    void appendMsg( const wxString& aRole, const wxString& aMsg );
    void showWelcome();

    /// Clear all: display, LLM history, context, images, streaming buffer
    void clearAll();

    /// Must be called before the panel is destroyed (e.g. from the owning
    /// dialog's close handler) to stop any in-flight streaming worker.
    void onBeforeDestroy() { stopStreaming(); }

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
    void onSend();
    void onInterrupt();
    void onModelChange( int aIndex, const wxString& aName );
    void onTimer(wxTimerEvent&), onDone(wxThreadEvent&);
    void onSettingsBtn(wxCommandEvent&);
    void onClearBtn(wxCommandEvent&);
    void onTemplateBtn(wxCommandEvent&);

    /// Interrupt any in-flight streaming worker, stop the timer, and join+delete it.
    /// Shared by the destructor, clearAll(), and onInterrupt().
    void stopStreaming();

    void sendToLlm( const wxString& aInput, const std::vector<wxString>& aImages={} );
    wxString buildPrompt( const wxString& aInput ) const;
    void setThinking( bool b );
    void addBubble( const wxString& aRole, const wxString& aMsg,
                    const std::vector<wxBitmap>& aImages={} );
    void initUI();

    // Props
    wxString m_title, m_sysCtx;
    AI_SETTINGS m_settings; AI_API_CLIENT m_llm;
    AI_TOOL_EXECUTOR* m_tools;
    std::function<wxString(const wxString&)> m_getCtx;
    bool m_busy;
    bool m_hasKnowledgeBase = false;

    // Streaming & Interrupt
    wxTimer m_timer; std::thread* m_worker;
    wxString m_partial, m_pending; std::mutex m_mutex;
    std::atomic<bool> m_interrupted{ false };

    // UI elements
    wxPanel* m_header;
    wxStaticText* m_titleLabel, *m_statusLabel;
    wxScrolledWindow* m_chatView;
    wxBoxSizer* m_chatSizer;
    AI_INPUT_COMPOSER* m_composer;  // 新输入组合区
    wxButton *m_settingsBtn, *m_clearBtn, *m_templateBtn;
};
