/*
 * KiCad AI 原理图智能助手 — 现代化对话式 UI
 * 复用 AI_CHAT_PANEL 共享组件，保留原理图命令系统
 */
#pragma once

#include <ai/ai_knowledge_base.h>
#include <ai/ai_review_templates.h>
#include <ai/ai_tool_executor.h>
#include <dialog_shim.h>
#include "schematic_ai_model.h"
#include <nlohmann/json.hpp>
#include <wx/stattext.h>
#include <wx/string.h>
#include <wx/timer.h>

class AI_CHAT_PANEL;
class SCH_EDIT_FRAME;
class wxStaticText;

class DIALOG_AI_SCHEMATIC_REVIEW : public DIALOG_SHIM
{
public:
    DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent );
    ~DIALOG_AI_SCHEMATIC_REVIEW();

private:
    void onTemplates( wxCommandEvent& );
    void onRules( wxCommandEvent& );
    void onKnowledge( wxCommandEvent& );
    void onSettings( wxCommandEvent& );
    void onClear( wxCommandEvent& );

    void doClose();
    bool preprocessInput( const wxString& aInput );
    wxString buildContext() const;
    wxString systemPrompt( const wxString& aQuery ) const;
    void onRefreshTimer( wxTimerEvent& );
    void updateStats() const;
    void rebuildCache() const;
    void     registerAgentTools();
    /// 注册计算书工具（calc_book_*），后端是本地 Python 计算引擎
    void     registerCalcBookTools();

    static nlohmann::json sch_extractExtensions( SCHEMATIC* aSch );

    wxString cmdHelp() const;
    wxString cmdSummary() const;
    wxString cmdFind( const wxString& aRef ) const;
    wxString cmdNet( const wxString& aName ) const;
    wxString cmdPin( const wxString& aRef, const wxString& aNum ) const;
    wxString cmdTrace( const wxString& aRef ) const;
    wxString cmdReview() const;

    mutable SCHEMATIC_AI_MODEL m_model;

    AI_CHAT_PANEL*    m_chatPanel;
    AI_TOOL_EXECUTOR  m_tools;
    wxStaticText*     m_statsLabel = nullptr;
    wxTimer           m_refreshTimer;
    SCH_EDIT_FRAME*   m_frame;
    AI_KNOWLEDGE_BASE m_kb;
    wxArrayString     m_activeTemplates;
    nlohmann::json    m_extJson;
    wxSize            m_savedSize;
    wxSize            m_preMinimizeSize;
    bool              m_loaded;
};
