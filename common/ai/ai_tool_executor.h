/* KiCad AI - MCP 工具执行框架 */
#pragma once
#include <functional>
#include <wx/string.h>
class BOARD;
class SCHEMATIC;
class SCH_EDIT_FRAME;
class PCB_EDIT_FRAME;

/// 定义可被 LLM 调用的工具
struct MCP_TOOL {
    wxString name, description;
    wxString paramsSchema; // JSON Schema string
    std::function<wxString(const wxString& argsJson)> execute;
};

/// 工具执行器 — 收集所有可用工具 + 执行
class AI_TOOL_EXECUTOR {
public:
    void addTool( const MCP_TOOL& t ) { m_tools.push_back(t); }
    const std::vector<MCP_TOOL>& tools() const { return m_tools; }

    /// 生成所有工具的 JSON Schema 描述 (注入 system prompt)
    wxString toolListForPrompt() const;

    /// 执行 LLM 请求的 tool call，返回结果
    wxString execute( const wxString& aName, const wxString& aArgs ) const;

    /// 注册所有内置工具 (读取上下文、查询元件、DRC等)
    void registerBuiltinTools( SCH_EDIT_FRAME* aSchFrame, PCB_EDIT_FRAME* aPcbFrame );

private:
    std::vector<MCP_TOOL> m_tools;
};
