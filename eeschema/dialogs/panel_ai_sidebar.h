/* KiCad AI - 原理图可停靠侧边栏 */
#pragma once
#include <ai/ai_chat_panel.h>
#include <ai/ai_knowledge_base.h>
#include <ai/ai_tool_executor.h>
#include <wx/panel.h>

class SCH_EDIT_FRAME;

class PANEL_AI_SIDEBAR : public wxPanel
{
public:
    PANEL_AI_SIDEBAR( wxWindow* aParent, SCH_EDIT_FRAME* aFrame );
    AI_CHAT_PANEL* chat() { return m_chat; }
    void onSheetChanged();
private:
    AI_CHAT_PANEL* m_chat;
    AI_TOOL_EXECUTOR m_tools;
    AI_KNOWLEDGE_BASE m_kb;
    SCH_EDIT_FRAME* m_frame;
};
