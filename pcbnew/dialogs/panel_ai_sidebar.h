#pragma once
#include <ai/ai_chat_panel.h>
#include <ai/ai_tool_executor.h>
#include <wx/panel.h>
class PCB_EDIT_FRAME;

class PANEL_AI_SIDEBAR : public wxPanel
{
public:
    PANEL_AI_SIDEBAR( wxWindow* aParent, PCB_EDIT_FRAME* aFrame );
    AI_CHAT_PANEL* chat() { return m_chat; }
private:
    AI_CHAT_PANEL* m_chat;
    AI_TOOL_EXECUTOR m_tools;
    PCB_EDIT_FRAME* m_frame;
};
