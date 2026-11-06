/* KiCad AI PCB助手 — 现代化对话式 UI，复用 AI_CHAT_PANEL */
#pragma once
#include <ai/ai_chat_panel.h>
#include <ai/ai_knowledge_base.h>
#include <ai/ai_review_templates.h>
#include <dialog_shim.h>
#include <wx/stattext.h>
#include <wx/string.h>
class PCB_EDIT_FRAME; class BOARD;

class DIALOG_AI_LAYOUT_ANALYSIS : public DIALOG_SHIM
{
public:
    DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* );
    ~DIALOG_AI_LAYOUT_ANALYSIS();

private:
    void doClose();
    void onLoad();
    void onTemplates( wxCommandEvent& );
    void onKnowledge( wxCommandEvent& );
    void onSettings( wxCommandEvent& );
    void onClear( wxCommandEvent& );

    bool    preprocessInput( const wxString& aInput );
    wxString buildPrompt( const wxString& aQuery ) const;
    wxString fullContext() const;
    void    updateStats();
    void     registerAgentTools();

    wxString cmdHelp() const;
    wxString cmdSummary() const;
    wxString cmdFind( const wxString& aRef ) const;
    wxString cmdNet( const wxString& aName ) const;

    AI_CHAT_PANEL*    m_chatPanel;
    AI_TOOL_EXECUTOR  m_tools;
    wxStaticText*     m_statsLabel = nullptr;
    PCB_EDIT_FRAME*   m_frame;
    BOARD*            m_board = nullptr;
    AI_KNOWLEDGE_BASE m_kb;
    wxArrayString     m_activeTemplates;
    wxString          m_cachedContext;
    wxSize            m_savedSize, m_preMinimizeSize;
    bool              m_loaded = false;
};
