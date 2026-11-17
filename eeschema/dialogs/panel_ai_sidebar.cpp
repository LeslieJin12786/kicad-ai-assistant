/* KiCad AI - 原理图侧边栏 */
#include "panel_ai_sidebar.h"
#include <ai/ai_calcbook_bridge.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <sch_screen.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <sch_pin.h>
#include <schematic.h>
#include <template_fieldnames.h>
#include <wx/sizer.h>


static wxString schCtx( SCH_EDIT_FRAME* f )
{
    if( !f )
        return _( "无原理图。" );

    SCHEMATIC& sch = f->Schematic();
    wxString c;

    // Count symbols, nets, pins
    struct SymInfo { wxString ref, value, footprint, libId, sheet; std::vector<wxString> pins; };
    struct PinInfo { wxString number, name, type, net; wxString ref; };

    std::vector<SymInfo> symbols;
    std::map<wxString, std::vector<PinInfo>> nets; // net name -> pins
    int totalPins = 0;

    for( auto& sp : sch.Hierarchy() )
    {
        SCH_SCREEN* sc = sp.LastScreen();
        if( !sc )
            continue;

        for( SCH_ITEM* item : sc->Items() )
        {
            if( item->Type() != SCH_SYMBOL_T )
                continue;

            SCH_SYMBOL* sym = static_cast<SCH_SYMBOL*>( item );
            wxString ref = sym->GetField( FIELD_T::REFERENCE )->GetText();
            wxString val = sym->GetField( FIELD_T::VALUE )->GetText();
            wxString fp  = sym->GetField( FIELD_T::FOOTPRINT )->GetText();

            SymInfo si;
            si.ref       = ref;
            si.value     = val;
            si.footprint = fp;
            si.libId     = sym->GetSymbolIDAsString();
            si.sheet     = sp.GetPageNumber();

            for( SCH_PIN* pin : sym->GetPins( &sp ) )
            {
                wxString pnum  = pin->GetNumber();
                wxString pname = pin->GetName();
                wxString ptype = pin->GetElectricalTypeName();
                wxString pnet;
                if( SCH_CONNECTION* connection = pin->Connection( &sp ) )
                    pnet = connection->Name();

                if( pnet.IsEmpty() || pnet == wxT( "<NO NET>" ) )
                    pnet = pin->GetDefaultNetName( sp );

                si.pins.push_back( wxString::Format( wxT( "[%s:%s->%s]" ),
                                                     pnum, pname, pnet ) );

                PinInfo pi;
                pi.number = pnum;
                pi.name   = pname;
                pi.type   = ptype;
                pi.net    = pnet;
                pi.ref    = ref;
                nets[pnet].push_back( pi );
                totalPins++;
            }

            symbols.push_back( si );
        }
    }

    // Header
    c.Printf( wxT( "原理图: %s\n图纸: %d 页, 元件: %d 个, 网络: %d 个, 引脚: %d 个\n\n" ),
              sch.GetFileName(), (int) sch.Hierarchy().size(),
              (int) symbols.size(), (int) nets.size(), totalPins );

    // All symbols with pins
    c += wxT( "--- 全部元件及引脚连接 ---\n" );
    for( auto& si : symbols )
    {
        c += wxString::Format( wxT( "%s (%s) FP:%s %d脚 " ),
                               si.ref, si.value, si.footprint,
                               (int) si.pins.size() );
        for( auto& p : si.pins )
            c += p + wxT( " " );
        c += wxT( "\n" );
    }

    // Net connectivity
    c += wxT( "\n--- 网络互联关系 ---\n" );
    for( auto& [netName, pins] : nets )
    {
        c += wxString::Format( wxT( "%s: " ), netName );
        int pc = 0;
        for( auto& p : pins )
        {
            if( pc++ >= 15 )
            {
                c += wxT( "..." );
                break;
            }
            c += wxString::Format( wxT( "%s.%s " ), p.ref, p.number );
        }
        c += wxT( "\n" );
    }

    return c;
}


PANEL_AI_SIDEBAR::PANEL_AI_SIDEBAR( wxWindow* aParent, SCH_EDIT_FRAME* aFrame )
    : wxPanel( aParent, wxID_ANY ), m_frame( aFrame )
{
    m_tools.addTool({ wxT("sch_summary"), wxT("摘要"), wxT("{}"),
        [=](const wxString&)->wxString{ return schCtx(aFrame); }});
    m_tools.addTool({ wxT("sch_find"), wxT("查元件"), wxT("{\"ref\":\"string\"}"),
        [=](const wxString& a)->wxString{ try{ auto j=nlohmann::json::parse(a.ToStdString());
            SCHEMATIC& sch=aFrame->Schematic(); wxString ref=wxString::FromUTF8(j["ref"].get<std::string>());
            for(auto& sp:sch.Hierarchy()) for(auto* item:sp.LastScreen()->Items())
                if(item->Type()==SCH_SYMBOL_T){ auto* sym=static_cast<SCH_SYMBOL*>(item);
                    if(sym->GetField(FIELD_T::REFERENCE)->GetText()==ref){ return wxString::Format(wxT("%s %s %d脚"),ref,sym->GetField(FIELD_T::VALUE)->GetText(),(int)sym->GetPins(&sp).size()); }}
            return _( "未找到" );
        }catch(...){return _( "参数错误" );} }});

    auto* ms = new wxBoxSizer( wxVERTICAL );
    m_chat = new AI_CHAT_PANEL( this, &m_tools );
    m_chat->setTitle( _( "原理图助手" ) );

    // 计算书工具：数值与排版交给本地 Python 后端
    AI_CALCBOOK::RegisterTools(
            m_tools,
            [=]() -> wxString
            {
                wxFileName schematic( aFrame->Schematic().GetFileName() );

                if( schematic.IsOk() && !schematic.GetPath().IsEmpty() )
                    return schematic.GetPath() + wxT( "/calcbook" );

                return wxFileName( wxFileName::GetTempDir(), wxEmptyString ).GetPath()
                       + wxT( "/kicad-calcbook-out" );
            } );

    m_chat->setContextFn( [=]( const wxString& ) -> wxString
                          { return schCtx( aFrame ) + AI_CALCBOOK::PromptExtension(); } );
    ms->Add( m_chat, 1, wxEXPAND ); SetSizer( ms );
}
