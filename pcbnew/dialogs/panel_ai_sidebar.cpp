/* KiCad AI - PCB 侧边栏 */
#include "panel_ai_sidebar.h"
#include <ai/pcb_geometry_analyzer.h>
#include <board.h>
#include <footprint.h>
#include <netinfo.h>
#include <pcb_edit_frame.h>
#include <wx/sizer.h>

PANEL_AI_SIDEBAR::PANEL_AI_SIDEBAR( wxWindow* aParent, PCB_EDIT_FRAME* aFrame )
    : wxPanel( aParent, wxID_ANY ), m_frame( aFrame )
{
    m_tools.addTool({ wxT("pcb_summary"), wxT("PCB摘要"), wxT("{}"),
        [=](const wxString&)->wxString{ if(!aFrame||!aFrame->GetBoard()) return _( "无PCB。" );
            BOARD* b=aFrame->GetBoard(); nlohmann::json j;
            j["fp"]=(int)b->Footprints().size();j["nets"]=(int)b->GetNetCount();
            j["layers"]=b->GetCopperLayerCount();return wxString::FromUTF8(j.dump()); }});
    m_tools.addTool({ wxT("pcb_find"), wxT("查找封装"), wxT("{\"ref\":\"string\"}"),
        [=](const wxString& a)->wxString{ try{ auto j=nlohmann::json::parse(a.ToStdString());
            BOARD* b=aFrame->GetBoard(); wxString ref=wxString::FromUTF8(j["ref"].get<std::string>());
            FOOTPRINT* fp=b->FindFootprintByReference(ref); if(!fp) return _( "未找到" );
            nlohmann::json r; r["ref"]=ref.ToStdString();r["val"]=fp->GetValue().ToStdString();
            r["pads"]=(int)fp->Pads().size(); return wxString::FromUTF8(r.dump());
        }catch(...){return _( "参数错误" );} }});

    auto* ms = new wxBoxSizer( wxVERTICAL );
    m_chat = new AI_CHAT_PANEL( this, &m_tools );
    m_chat->setTitle( _( "PCB 助手" ) );
    m_chat->setContextFn( [=](const wxString&)->wxString{
        if(!aFrame||!aFrame->GetBoard()) return _( "无PCB。" );
        return PcbGeom::buildSmartContext(aFrame->GetBoard(),3000); });
    ms->Add( m_chat, 1, wxEXPAND ); SetSizer( ms );
}
