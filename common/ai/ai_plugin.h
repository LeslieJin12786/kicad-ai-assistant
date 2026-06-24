/* KiCad AI - 插件化扩展接口 */
#pragma once
#include <functional>
#include <memory>
#include <vector>
#include <wx/string.h>

class BOARD;
class SCHEMATIC;

struct AI_TOOL_DEF { wxString name, description, paramsSchema; };

class AI_PLUGIN
{
public:
    virtual ~AI_PLUGIN() = default;
    virtual wxString id() const = 0;
    virtual wxString name() const = 0;
    virtual wxString category() const = 0; // "review","auto_layout","drc","signal","power",etc

    virtual wxString buildContext( BOARD* ) { return {}; }
    virtual wxString buildContext( SCHEMATIC* ) { return {}; }
    virtual wxString systemPromptExt() const { return {}; }
    virtual std::vector<AI_TOOL_DEF> tools() const { return {}; }
    virtual wxString executeTool( const wxString& aName, const wxString& aArgs ) { return {}; }
};

using AI_PLUGIN_PTR = std::unique_ptr<AI_PLUGIN>;

/// 注册/查询插件 (全局单例)
class AI_PLUGIN_REGISTRY
{
public:
    static AI_PLUGIN_REGISTRY& get();
    void add( AI_PLUGIN_PTR aPlugin );
    const std::vector<AI_PLUGIN_PTR>& all() const { return m_plugins; }
    AI_PLUGIN* find( const wxString& aId ) const;
private:
    std::vector<AI_PLUGIN_PTR> m_plugins;
};
