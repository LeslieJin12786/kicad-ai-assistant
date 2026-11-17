/* KiCad AI - 插件注册表 */
#include "ai_plugin.h"

AI_PLUGIN_REGISTRY& AI_PLUGIN_REGISTRY::get() { static AI_PLUGIN_REGISTRY inst; return inst; }
void AI_PLUGIN_REGISTRY::add( AI_PLUGIN_PTR p ) { m_plugins.push_back( std::move(p) ); }
AI_PLUGIN* AI_PLUGIN_REGISTRY::find( const wxString& aId ) const
{ for(auto& p:m_plugins) if(p->id()==aId) return p.get(); return nullptr; }
