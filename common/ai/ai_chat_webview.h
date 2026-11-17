/* KiCad AI - WebView 聊天面板 (精简版) */
#pragma once
#include "ai_api_client.h"
#include "ai_settings.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <widgets/webview_panel.h>
#include <wx/timer.h>

wxDECLARE_EVENT( AIWV_DONE, wxThreadEvent );

class AI_CHAT_WEBVIEW : public WEBVIEW_PANEL
{
public:
    AI_CHAT_WEBVIEW( wxWindow* parent );
    ~AI_CHAT_WEBVIEW();
    void setContext( const wxString& ctx ) { m_ctx = ctx; }
private:
    void onJsMsg( const wxString& json );
    void onLoaded(wxWebViewEvent&);
    void onTimer(wxTimerEvent&);
    void onDone(wxThreadEvent&);
    void sendToLlm( const wxString& text );

    AI_SETTINGS         m_cfg;
    AI_API_CLIENT       m_llm;
    wxString            m_ctx;
    bool                m_busy, m_ok;
    std::atomic<bool>   m_cancelled;
    wxTimer             m_timer;
    std::thread*        m_w;
    wxString            m_buf;
    std::mutex          m_mx;
};
