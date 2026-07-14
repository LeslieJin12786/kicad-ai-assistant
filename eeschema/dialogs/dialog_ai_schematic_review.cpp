/*
 * KiCad AI 原理图助手 — 现代化对话式 UI
 * 复用 AI_CHAT_PANEL，保留本地命令系统（找/网/脚/概览/帮助）
 */
#include "dialog_ai_schematic_review.h"

#include <ai/ai_chat_panel.h>
#include <ai/ai_review_rules.h>
#include <ai/ai_settings.h>
#include <erc/erc_settings.h>
#include <marker_base.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <sch_line.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <template_fieldnames.h>
#include <title_block.h>

#include <kiway.h>
#include <nlohmann/json.hpp>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>


DIALOG_AI_SCHEMATIC_REVIEW::DIALOG_AI_SCHEMATIC_REVIEW( SCH_EDIT_FRAME* aParent )
    : DIALOG_SHIM( aParent, wxID_ANY, _( "AI 原理图助手" ),
                   wxDefaultPosition, wxSize( 520, 700 ),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX | wxMINIMIZE_BOX ),
      m_frame( aParent ),
      m_loaded( false )
{
    auto* ms = new wxBoxSizer( wxVERTICAL );

    // === 顶部工具栏 ===
    auto* toolbar = new wxPanel( this );
    toolbar->SetBackgroundColour( wxColour( 245, 245, 245 ) );
    auto* ts = new wxBoxSizer( wxVERTICAL );

    auto* row1 = new wxBoxSizer( wxHORIZONTAL );

    auto* titleLabel = new wxStaticText( toolbar, wxID_ANY, _( "AI 原理图助手" ) );
    titleLabel->SetForegroundColour( wxColour( 30, 30, 30 ) );
    titleLabel->SetFont( titleLabel->GetFont().Bold().Scaled( 1.2 ) );
    row1->Add( titleLabel, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12 );

    m_statsLabel = new wxStaticText( toolbar, wxID_ANY, wxEmptyString );
    m_statsLabel->SetForegroundColour( wxColour( 100, 116, 139 ) );
    m_statsLabel->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    row1->Add( m_statsLabel, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 16 );

    row1->AddStretchSpacer();

    auto makeBtn = [&]( const wxString& label, auto handler ) -> wxButton*
    {
        auto* btn = new wxButton( toolbar, wxID_ANY, label,
                                  wxDefaultPosition, wxSize( 70, 28 ) );
        btn->SetBackgroundColour( wxColour( 230, 230, 230 ) );
        btn->SetForegroundColour( wxColour( 30, 30, 30 ) );
        btn->Bind( wxEVT_BUTTON, handler, this );
        return btn;
    };

    row1->Add( makeBtn( _( "评审模板" ), &DIALOG_AI_SCHEMATIC_REVIEW::onTemplates ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "评审规则" ), &DIALOG_AI_SCHEMATIC_REVIEW::onRules ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "知识库" ), &DIALOG_AI_SCHEMATIC_REVIEW::onKnowledge ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "设置" ), &DIALOG_AI_SCHEMATIC_REVIEW::onSettings ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "清空" ), &DIALOG_AI_SCHEMATIC_REVIEW::onClear ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );

    auto* closeBtn = new wxButton( toolbar, wxID_ANY, _( "关闭" ),
                                   wxDefaultPosition, wxSize( 50, 28 ) );
    closeBtn->SetBackgroundColour( wxColour( 230, 230, 230 ) );
    closeBtn->SetForegroundColour( wxColour( 30, 30, 30 ) );
    closeBtn->Bind( wxEVT_BUTTON,
        [this]( wxCommandEvent& ) { doClose(); } );
    row1->Add( closeBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    ts->Add( row1, 0, wxEXPAND | wxTOP | wxBOTTOM, 6 );

    // 统计信息
    m_statsLabel = new wxStaticText( toolbar, wxID_ANY, wxEmptyString );
    m_statsLabel->SetForegroundColour( wxColour( 120, 120, 120 ) );
    m_statsLabel->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT,
                                   wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    ts->Add( m_statsLabel, 0, wxLEFT | wxBOTTOM, 14 );

    toolbar->SetSizer( ts );
    ms->Add( toolbar, 0, wxEXPAND );

    // === 聊天面板 ===
    m_chatPanel = new AI_CHAT_PANEL( this );
    m_chatPanel->hideHeader();
    m_chatPanel->setHasKnowledgeBase( true );

    m_chatPanel->setContextFn(
        [this]( const wxString& aQuery ) -> wxString { return systemPrompt( aQuery ); } );

    m_chatPanel->onPreProcess = [this]( const wxString& input ) -> bool
    {
        return preprocessInput( input );
    };

    ms->Add( m_chatPanel, 1, wxEXPAND );

    // 加载知识库
    wxString kd = wxStandardPaths::Get().GetUserConfigDir()
                   + wxFileName::GetPathSeparator() + wxT( "kicad" )
                   + wxFileName::GetPathSeparator() + wxT( "knowledge" );
    m_kb.loadFromDirectory( kd );

    // 自动加载原理图数据
    rebuildCache();
    m_extJson = sch_extractExtensions( &m_frame->Schematic() );
    m_loaded = true;
    updateStats();

    // Replace DIALOG_SHIM's default close handler — both the X button and the
    // "关闭" button now go through doClose() which hides without destroying.
    disableCloseHandler();
    Bind( wxEVT_CLOSE_WINDOW, [this]( wxCloseEvent& evt )
    {
        evt.Veto();
        doClose();
    } );

    // Modeless: clear the KIWAY blocking-dialog flag so tools remain interactive
    if( HasKiway() )
        Kiway().SetBlockingDialog( nullptr );

    SetSizer( ms );
    Layout();
    finishDialogSettings();

    // Taskbar icon: set WS_EX_APPWINDOW NOW, before the first Show(true),
    // so Windows creates the taskbar button from the start.
    m_savedSize = wxSize( 520, 700 );
    m_preMinimizeSize = m_savedSize;
#ifdef __WXMSW__
    {
        HWND hwnd = GetHandle();
        if( hwnd )
            SetWindowLongPtr( hwnd, GWL_EXSTYLE,
                              GetWindowLongPtr( hwnd, GWL_EXSTYLE ) | WS_EX_APPWINDOW );
    }
#endif

    // Save & restore size across minimize/restore.  Use native SetWindowPos
    // so wxWidgets' sizer Layout() cannot override the restored dimension.
    Bind( wxEVT_ICONIZE, [this]( wxIconizeEvent& evt )
    {
        if( evt.IsIconized() )
            m_preMinimizeSize = m_savedSize;
        else if( m_preMinimizeSize != wxDefaultSize )
        {
            CallAfter( [this]()
            {
#ifdef __WXMSW__
                HWND hwnd = GetHandle();
                if( hwnd )
                    SetWindowPos( hwnd, nullptr, 0, 0,
                                  m_preMinimizeSize.x, m_preMinimizeSize.y,
                                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE );
#else
                SetSize( m_preMinimizeSize );
#endif
            } );
        }
    } );
    Bind( wxEVT_SIZE, [this]( wxSizeEvent& evt )
    {
        if( !IsIconized() )
            m_savedSize = evt.GetSize();
        evt.Skip();
    } );

    // Real-time stats refresh: poll every 1s while dialog is visible
    m_refreshTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &DIALOG_AI_SCHEMATIC_REVIEW::onRefreshTimer, this );
    m_refreshTimer.Start( 1000 );
}


void DIALOG_AI_SCHEMATIC_REVIEW::doClose()
{
    SaveControlState();

    if( !m_chatPanel->getSettings().kbPersistMemory )
    {
        m_kb.clear();
        AI_KNOWLEDGE_BASE::clearDiskCache();
    }

    m_chatPanel->onBeforeDestroy();

    // Use wxDialog::Show(false) directly — bypass DIALOG_SHIM::Show which has
    // extra side-effects that can interfere with hiding during event processing.
    wxDialog::Show( false );
}


DIALOG_AI_SCHEMATIC_REVIEW::~DIALOG_AI_SCHEMATIC_REVIEW()
{
    m_refreshTimer.Stop();
    m_chatPanel->onBeforeDestroy();
}

void DIALOG_AI_SCHEMATIC_REVIEW::onRefreshTimer( wxTimerEvent& )
{
    if( IsShown() )
    {
        rebuildCache();
        updateStats();
    }
}


// ===== Toolbar handlers =====

void DIALOG_AI_SCHEMATIC_REVIEW::onTemplates( wxCommandEvent& )
{
    auto groups = get_review_templates();
    wxArrayString items;
    std::vector<wxString> allNames;

    for( auto& g : groups )
    {
        for( auto& t : g.templates )
        {
            items.Add( g.label + wxT( " / " ) + t.name
                       + wxT( " — " ) + t.description );
            allNames.push_back( t.name );
        }
    }

    wxMultiChoiceDialog dlg( this, _( "选择评审模板（可多选）" ),
                             _( "评审模板" ), items );
    if( dlg.ShowModal() != wxID_OK )
        return;

    m_activeTemplates.Clear();
    for( int idx : dlg.GetSelections() )
        m_activeTemplates.Add( allNames[idx] );

    if( m_activeTemplates.IsEmpty() )
    {
        m_chatPanel->appendMsg( wxT( "AI" ), _( "未选择模板。" ) );
        return;
    }

    wxString msg = _( "已激活评审模板：\n" );
    for( const auto& n : m_activeTemplates )
        msg += wxT( "  • " ) + n + wxT( "\n" );
    m_chatPanel->appendMsg( wxT( "AI" ), msg );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onRules( wxCommandEvent& )
{
    // Simple text editor dialog
    wxDialog dlg( this, wxID_ANY, _( "评审规则编辑" ), wxDefaultPosition,
                  wxSize( 560, 420 ), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER );

    auto* s = new wxBoxSizer( wxVERTICAL );

    auto* hint = new wxStaticText( &dlg, wxID_ANY,
        _( "写下项目参数和评审提醒，AI 评审时会参考。# 开头为注释行。" ) );
    hint->Wrap( 520 );
    s->Add( hint, 0, wxALL, 10 );

    auto* text = new wxTextCtrl( &dlg, wxID_ANY, ai_review_rules_load(),
            wxDefaultPosition, wxDefaultSize,
            wxTE_MULTILINE | wxTE_DONTWRAP );
    text->SetFont( wxFont( 10, wxFONTFAMILY_MODERN, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    s->Add( text, 1, wxEXPAND | wxLEFT | wxRIGHT, 10 );

    auto* bs = new wxBoxSizer( wxHORIZONTAL );
    bs->AddStretchSpacer();
    auto* cancel = new wxButton( &dlg, wxID_CANCEL, _( "取消" ) );
    bs->Add( cancel, 0, wxRIGHT, 8 );
    auto* ok = new wxButton( &dlg, wxID_OK, _( "保存" ) );
    bs->Add( ok, 0 );
    s->Add( bs, 0, wxEXPAND | wxALL, 10 );

    dlg.SetSizer( s );
    dlg.Layout();

    if( dlg.ShowModal() == wxID_OK )
    {
        ai_review_rules_save( text->GetValue() );
        m_chatPanel->appendMsg( wxT( "AI" ), _( "评审规则已保存。" ) );
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::onKnowledge( wxCommandEvent& )
{
    auto res = m_kb.uploadFile( this );
    if( !res.log.IsEmpty() )
        m_chatPanel->appendMsg( wxT( "AI" ), res.log );
}


void DIALOG_AI_SCHEMATIC_REVIEW::onSettings( wxCommandEvent& )
{
    AI_SETTINGS s = ai_settings_load();
    if( ai_settings_show_dialog( this, s, true ) )
    {
        m_chatPanel->setSettings( s );
        m_chatPanel->appendMsg( wxT( "AI" ), _( "设置已更新。" ) );
    }
}


void DIALOG_AI_SCHEMATIC_REVIEW::onClear( wxCommandEvent& )
{
    m_chatPanel->clearAll();
    m_kb.clear();
}


// ===== Stats =====

void DIALOG_AI_SCHEMATIC_REVIEW::updateStats() const
{
    if( !m_statsLabel )
        return;
    int pinCount = 0;
    for( auto& [k, v] : m_sym )
        pinCount += (int) v.pins.size();

    m_statsLabel->SetLabel( wxString::Format(
        _( "%d 元件 | %d 网络 | %d 引脚" ),
        (int) m_sym.size(), (int) m_net.size(), pinCount ) );
    m_statsLabel->GetParent()->Layout();
}


// ===== Command preprocessing =====

bool DIALOG_AI_SCHEMATIC_REVIEW::preprocessInput( const wxString& aInput )
{
    wxString input = aInput.Strip( wxString::both );
    if( input.IsEmpty() )
        return true;

    wxString cmd = input.BeforeFirst( ' ' );
    wxString args = input.AfterFirst( ' ' );
    args.Trim( false );
    cmd.MakeLower();

    if( cmd == wxT( "帮助" ) || cmd == wxT( "help" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ), cmdHelp() );
        return true;
    }

    if( cmd == wxT( "概览" ) || cmd == wxT( "summary" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ), cmdSummary() );
        return true;
    }

    if( cmd == wxT( "找" ) || cmd == wxT( "find" ) || cmd == wxT( "元件" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ),
            args.IsEmpty() ? _( "用法: 找 <位号>（如 找 U1）" )
                           : cmdFind( args ) );
        return true;
    }

    if( cmd == wxT( "网" ) || cmd == wxT( "net" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ),
            args.IsEmpty() ? _( "用法: 网 <网络名>（如 网 VCC）" )
                           : cmdNet( args ) );
        return true;
    }

    if( cmd == wxT( "脚" ) || cmd == wxT( "pin" ) )
    {
        wxString ref = args.BeforeFirst( ' ' );
        wxString num = args.AfterFirst( ' ' );
        num.Trim( false );
        m_chatPanel->appendMsg( wxT( "AI" ),
            ( ref.IsEmpty() || num.IsEmpty() )
                ? _( "用法: 脚 <位号> <脚号>（如 脚 U1 1）" )
                : cmdPin( ref, num ) );
        return true;
    }

    if( cmd == wxT( "清空" ) || cmd == wxT( "clear" ) )
    {
        wxCommandEvent dummy;
        onClear( dummy );
        return true;
    }

    return false;
}


// ===== Context building =====

wxString DIALOG_AI_SCHEMATIC_REVIEW::systemPrompt( const wxString& aQuery ) const
{
    // Always refresh cache — picks up changes to the schematic since last message
    rebuildCache();
    updateStats();

    wxString p;

    p += _( "你是一位资深逆变器硬件工程师，精通功率电子拓扑设计、"
            "MOSFET/IGBT驱动电路、磁性元件设计、EMC和热设计。"
            "你可以回答关于原理图的任何问题，包括器件查询、网络分析、拓扑评审、器件选型等。"
            "回答要专业、准确、简洁。\n\n" );

    if( !m_activeTemplates.IsEmpty() )
    {
        p += _( "当前已加载评审模板，请按以下标准评审：\n\n" );
        for( const auto& tn : m_activeTemplates )
        {
            auto pr = find_template_prompt( tn );
            if( !pr.IsEmpty() )
                p += pr + wxT( "\n\n---\n\n" );
        }
    }

    // 评审规则作为背景知识
    p += ai_review_rules_for_prompt();

    if( !m_kb.isEmpty() )
    {
        // 用用户的实际问题检索知识库；问题为空（如自动评审）时回退到领域关键词
        wxString q = aQuery.Strip( wxString::both );
        if( q.IsEmpty() )
            q = _( "逆变器 功率 MOSFET IGBT 驱动 变压器 电感 EMC 热设计" );

        wxString ksr = m_kb.retrieveContext( q, 7000 );
        if( !ksr.IsEmpty() )
            p += wxT( "## 知识库参考资料\n" ) + ksr + wxT( "\n" );
    }

    p += buildContext();
    return p;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildContext() const
{
    wxString s;
    SCHEMATIC& sch = m_frame->Schematic();

    // Categorize components for inverter review
    struct CompInfo {
        wxString ref, value, footprint, libId;
        std::vector<wxString> pinDesc;
    };

    std::vector<CompInfo> powerSemi, drivers, controlIc, magnetics, connectors, other;
    std::map<wxString, std::vector<wxString>> powerNets;
    int totalComps = 0, totalPins = 0;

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
            wxString libId = sym->GetSymbolIDAsString();
            wxString refPrefix = ref.Left( 1 ).Upper();

            CompInfo ci;
            ci.ref = ref;
            ci.value = val;
            ci.footprint = fp;
            ci.libId = libId;

            for( SCH_PIN* pin : sym->GetPins( &sp ) )
            {
                wxString pnum  = pin->GetNumber();
                wxString pname = pin->GetName();
                wxString pnet  = pin->GetDefaultNetName( sp );
                wxString ptype = pin->GetElectricalTypeName();

                ci.pinDesc.push_back( wxString::Format( wxT( "%s:%s→%s" ),
                                                        pnum, pname, pnet ) );

                if( ptype.Lower().Contains( wxT( "power" ) )
                    || pnet.Upper().Contains( wxT( "VCC" ) )
                    || pnet.Upper().Contains( wxT( "VDC" ) )
                    || pnet.Upper().Contains( wxT( "GND" ) )
                    || pnet.Upper().Contains( wxT( "VBUS" ) )
                    || pnet.Upper().Contains( wxT( "+15V" ) )
                    || pnet.Upper().Contains( wxT( "-15V" ) )
                    || pnet.Upper().Contains( wxT( "HV+" ) )
                    || pnet.Upper().Contains( wxT( "HV-" ) ) )
                {
                    powerNets[pnet].push_back(
                            wxString::Format( wxT( "%s.%s" ), ref, pnum ) );
                }

                totalPins++;
            }

            totalComps++;

            if( refPrefix == wxT( "Q" ) || refPrefix == wxT( "M" )
                || libId.Lower().Contains( wxT( "mosfet" ) )
                || libId.Lower().Contains( wxT( "igbt" ) ) )
                powerSemi.push_back( ci );
            else if( refPrefix == wxT( "T" ) || refPrefix == wxT( "L" )
                     || libId.Lower().Contains( wxT( "transformer" ) )
                     || libId.Lower().Contains( wxT( "inductor" ) ) )
                magnetics.push_back( ci );
            else if( refPrefix == wxT( "U" ) || refPrefix == wxT( "IC" ) )
            {
                if( libId.Lower().Contains( wxT( "driver" ) )
                    || libId.Lower().Contains( wxT( "ir21" ) )
                    || libId.Lower().Contains( wxT( "ir20" ) ) )
                    drivers.push_back( ci );
                else
                    controlIc.push_back( ci );
            }
            else if( refPrefix == wxT( "J" ) || refPrefix == wxT( "P" ) )
                connectors.push_back( ci );
            else
                other.push_back( ci );
        }
    }

    // Count nets
    std::set<wxString> netNames;
    for( auto& sp : sch.Hierarchy() )
    {
        SCH_SCREEN* sc = sp.LastScreen();
        if( !sc ) continue;
        for( SCH_ITEM* item : sc->Items() )
        {
            if( item->Type() != SCH_SYMBOL_T ) continue;
            SCH_SYMBOL* sym = static_cast<SCH_SYMBOL*>( item );
            for( SCH_PIN* pin : sym->GetPins( &sp ) )
                netNames.insert( pin->GetDefaultNetName( sp ) );
        }
    }

    s.Printf( wxT( "## 原理图概览\n文件: %s\n元件: %d 个, 网络: %d 个, 引脚: %d 个\n\n" ),
              sch.GetFileName(), totalComps, (int) netNames.size(), totalPins );

    auto fmtComps = []( const wxString& title, const std::vector<CompInfo>& comps,
                        int maxPins = 6 ) -> wxString
    {
        if( comps.empty() ) return wxEmptyString;
        wxString r = wxT( "### " ) + title + wxT( "\n" );
        for( auto& c : comps )
        {
            r += wxString::Format( wxT( "- %s (%s) FP:%s " ),
                                   c.ref, c.value, c.footprint );
            int shown = 0;
            for( auto& pd : c.pinDesc )
            {
                if( shown++ >= maxPins ) { r += wxT( "..." ); break; }
                r += wxT( "[" ) + pd + wxT( "] " );
            }
            r += wxT( "\n" );
        }
        return r;
    };

    s += fmtComps( _( "功率半导体" ), powerSemi, 4 );
    s += fmtComps( _( "驱动IC" ), drivers, 8 );
    s += fmtComps( _( "控制IC" ), controlIc, 6 );
    s += fmtComps( _( "磁性元件" ), magnetics, 6 );
    s += fmtComps( _( "连接器" ), connectors, 4 );

    if( !powerNets.empty() )
    {
        s += wxT( "\n### 电源网络\n" );
        for( auto& [net, pins] : powerNets )
        {
            s += wxString::Format( wxT( "- %s (%d引脚): " ), net, (int) pins.size() );
            int pc = 0;
            for( auto& p : pins )
            {
                if( pc++ >= 10 ) { s += wxT( "..." ); break; }
                s += p + wxT( " " );
            }
            s += wxT( "\n" );
        }
    }

    if( !other.empty() )
    {
        std::map<wxString, int> typeCount;
        for( auto& c : other )
        {
            wxString prefix = c.ref;
            while( prefix.length() > 0 && wxIsdigit( prefix.Last() ) )
                prefix.RemoveLast();
            typeCount[prefix]++;
        }
        s += wxT( "\n### 其他器件统计\n" );
        for( auto& [prefix, count] : typeCount )
            s += wxString::Format( wxT( "- %s: %d 个\n" ), prefix, count );
    }

    return s;
}


// ===== Local commands =====

wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdHelp() const
{
    return _( "可用命令：\n"
              "  找 <位号>      — 查找元件详情（如：找 U1）\n"
              "  网 <网络名>     — 查看网络连接（如：网 VCC）\n"
              "  脚 <位号> <脚号> — 查看引脚信息（如：脚 U1 1）\n"
              "  概览            — 原理图统计摘要\n"
              "  帮助            — 显示此帮助\n\n"
              "其他输入将发送给 AI 大模型分析。" );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdSummary() const
{
    int pinCount = 0;
    for( auto& [k, v] : m_sym )
        pinCount += (int) v.pins.size();

    wxString s;
    s.Printf( _( "原理图概览：\n  图纸：%d 页\n  元件：%d 个\n  网络：%d 个\n  引脚：%d 个" ),
              (int) m_frame->Schematic().Hierarchy().size(),
              (int) m_sym.size(), (int) m_net.size(), pinCount );
    return s;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdFind( const wxString& aRef ) const
{
    auto it = m_sym.find( aRef.Upper() );
    if( it == m_sym.end() )
        return wxString::Format( _( "找不到元件 '%s'。" ), aRef );

    auto& cs = it->second;
    wxString r;
    r.Printf( wxT( "%s: %s\n  封装: %s\n  引脚: %d 个\n" ),
              cs.ref, cs.value,
              cs.footprint.IsEmpty() ? _( "无" ) : cs.footprint,
              (int) cs.pins.size() );

    for( auto& p : cs.pins )
        r += wxString::Format( wxT( "  %s %-12s [%-8s] → %s\n" ),
                               p.number, p.name, p.type, p.net );
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdNet( const wxString& aName ) const
{
    auto it = m_net.find( aName );
    if( it == m_net.end() )
        return wxString::Format( _( "找不到网络 '%s'。" ), aName );

    auto& net = it->second;
    wxString r;
    r.Printf( _( "网络 %s: %d 个引脚\n" ), net.name, (int) net.pins.size() );

    int shown = 0;
    for( auto& [rk, pins] : net.pinsByRef )
    {
        wxString dr = m_sym.count( rk ) ? m_sym.at( rk ).ref : rk;
        for( auto& p : pins )
        {
            if( shown++ >= 20 ) break;
            r += wxString::Format( wxT( "  %s.%s %-12s [%s]\n" ),
                                   dr, p.number, p.name, p.type );
        }
        if( shown >= 20 ) break;
    }
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdPin( const wxString& aRef,
                                              const wxString& aNum ) const
{
    auto it = m_sym.find( aRef.Upper() );
    if( it == m_sym.end() )
        return wxString::Format( _( "找不到元件 '%s'。" ), aRef );

    for( auto& p : it->second.pins )
    {
        if( p.number == aNum )
        {
            return wxString::Format( wxT( "%s 脚 %s:\n  名称: %s\n  类型: %s\n  网络: %s" ),
                                     it->second.ref, p.number,
                                     p.name, p.type, p.net );
        }
    }

    return wxString::Format( _("%s 没有 %s 脚。" ), it->second.ref, aNum );
}


// ===== Cache rebuild =====

void DIALOG_AI_SCHEMATIC_REVIEW::rebuildCache() const
{
    m_sym.clear();
    m_net.clear();

    for( auto& sp : m_frame->Schematic().Hierarchy() )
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
            wxString key = ref.Upper();
            if( ref.StartsWith( wxT( "#PWR" ) ) )
                key = sym->GetField( FIELD_T::VALUE )->GetText().Upper();

            CachedSymbol cs;
            cs.ref       = ref;
            cs.value     = sym->GetField( FIELD_T::VALUE )->GetText();
            cs.footprint = sym->GetField( FIELD_T::FOOTPRINT )->GetText();
            cs.libId     = sym->GetSymbolIDAsString();
            cs.sheet     = sp.GetPageNumber();
            cs.unitCount = sym->GetUnitCount();

            for( SCH_PIN* pin : sym->GetPins( &sp ) )
            {
                CachedPin cp;
                cp.number = pin->GetNumber();
                cp.name   = pin->GetName();
                cp.type   = pin->GetElectricalTypeName();
                cp.net    = pin->GetDefaultNetName( sp );
                cs.pins.push_back( cp );

                m_net[cp.net].name = cp.net;
                m_net[cp.net].pins.push_back( cp );
                m_net[cp.net].pinsByRef[key].push_back( cp );
            }

            m_sym[key] = cs;
        }
    }
}


// ===== Schematic extensions =====

nlohmann::json DIALOG_AI_SCHEMATIC_REVIEW::sch_extractExtensions( SCHEMATIC* aSch )
{
    nlohmann::json j;
    nlohmann::json unconn = nlohmann::json::array();
    nlohmann::json pnets  = nlohmann::json::array();

    std::map<wxString, int> loads;
    int tp = 0, pp = 0, sp = 0, np = 0;

    for( auto& sh : aSch->Hierarchy() )
    {
        SCH_SCREEN* sc = sh.LastScreen();
        if( !sc )
            continue;

        for( auto* item : sc->Items() )
        {
            if( item->Type() != SCH_SYMBOL_T )
                continue;

            auto* sym = static_cast<SCH_SYMBOL*>( item );
            wxString ref = sym->GetField( FIELD_T::REFERENCE )->GetText();

            for( auto* pin : sym->GetPins( &sh ) )
            {
                tp++;
                wxString net = pin->GetDefaultNetName( sh );
                bool isPwr = pin->GetElectricalTypeName().Lower()
                             .Contains( wxT( "power" ) );

                if( isPwr ) pp++;
                else if( pin->GetElectricalTypeName().Lower()
                         .Contains( wxT( "not connected" ) ) ) np++;
                else sp++;

                loads[net]++;
            }
        }
    }

    std::vector<std::pair<wxString, int>> sortedNets( loads.begin(), loads.end() );
    std::sort( sortedNets.begin(), sortedNets.end(),
               []( auto& a, auto& b ) { return a.second > b.second; } );

    int count = 0;
    for( auto& [n, c] : sortedNets )
    {
        if( count++ >= 20 ) break;
        nlohmann::json pn;
        pn["name"] = n.ToStdString();
        pn["load"] = c;
        pnets.push_back( pn );
    }

    j["total"]       = tp;
    j["power"]       = pp;
    j["signal"]      = sp;
    j["nc"]          = np;
    j["unconnected"] = unconn;
    j["power_nets"]  = pnets;

    return j;
}
