/* KiCad AI - 工具执行器 (数据驱动，不依赖编辑器) */
#include "ai_tool_executor.h"
#include <nlohmann/json.hpp>

wxString AI_TOOL_EXECUTOR::toolListForPrompt() const
{
    wxString s;
    for( auto& t : m_tools )
        s += wxString::Format( wxT("## %s\n  %s\n  Params: %s\n\n"), t.name, t.description, t.paramsSchema );
    return s;
}

wxString AI_TOOL_EXECUTOR::execute( const wxString& aName, const wxString& aArgs ) const
{
    for( auto& t : m_tools )
        if( t.name == aName )
            return t.execute( aArgs );
    return wxT("{\"error\":\"tool not found\"}");
}

void AI_TOOL_EXECUTOR::registerBuiltinTools( SCH_EDIT_FRAME* aSch, PCB_EDIT_FRAME* aPcb )
{
    // Stub: tools are registered by the sidebar panels which have access to editor APIs.
    // This method exists for the AI_CHAT_PANEL constructor to initialize correctly.
    (void)aSch; (void)aPcb;
}
