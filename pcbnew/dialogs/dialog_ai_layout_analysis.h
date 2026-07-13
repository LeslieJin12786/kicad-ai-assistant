/* KiCad AI PCB助手 - 中文界面 + 完整上下文 + 评审模板 + 知识库 */
#pragma once
#include <ai/ai_api_client.h>
#include <ai/ai_knowledge_base.h>
#include <ai/ai_review_templates.h>
#include <ai/ai_settings.h>
#include <dialog_shim.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>
#include <wx/weakref.h>
class PCB_EDIT_FRAME; class BOARD; class wxButton; class wxTextCtrl;
wxDECLARE_EVENT(PCB_STREAM_DONE,wxThreadEvent);

class DIALOG_AI_LAYOUT_ANALYSIS:public DIALOG_SHIM
{
public: DIALOG_AI_LAYOUT_ANALYSIS(PCB_EDIT_FRAME*); ~DIALOG_AI_LAYOUT_ANALYSIS();
private:
    void doClose();
    void onLoad(wxCommandEvent&),onSend(wxCommandEvent&),onEnter(wxCommandEvent&),onSettings(wxCommandEvent&),onClear(wxCommandEvent&);
    void onTemplates(wxCommandEvent&),onKnowledge(wxCommandEvent&);
    void onStreamTimer(wxTimerEvent&),onStreamDone(wxThreadEvent&);
    void append(const wxString&,const wxString&),sendToLlm(const wxString&);
    wxString systemPrompt() const, fullContext() const;
    wxString cmdHelp() const,cmdSummary() const,cmdFind(const wxString&) const,cmdNet(const wxString&) const;
    AI_SETTINGS m_s;AI_API_CLIENT m_llm;AI_KNOWLEDGE_BASE m_kb;wxArrayString m_templates;
    wxTimer m_timer;std::thread* m_worker;bool m_busy;wxString m_partial,m_pending;std::mutex m_mutex;
    std::atomic<bool> m_cancelled{false};
    wxTextCtrl *m_display,*m_input;wxButton *m_loadBtn,*m_sendBtn;
    wxSize m_savedSize, m_preMinimizeSize;
    PCB_EDIT_FRAME* m_frame;BOARD* m_board;bool m_loaded;
};
