/*
 * KiCad AI 原理图助手 — 现代化对话式 UI
 * 复用 AI_CHAT_PANEL，保留本地命令系统（找/网/脚/概览/帮助）
 */
#include "dialog_ai_schematic_review.h"

#include <ai/ai_chat_panel.h>
#include <ai/ai_review_rules.h>
#include <ai/ai_calcbook_bridge.h>
#include <ai/ai_settings.h>
#include <erc/erc_settings.h>
#include <marker_base.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <sch_line.h>
#include <sch_marker.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <sch_field.h>
#include <sch_commit.h>
#include <project.h>
#include <schematic.h>
#include <template_fieldnames.h>
#include <title_block.h>

#include <kiway.h>
#include <tool/tool_manager.h>
#include <tool/selection.h>
#include <tools/sch_actions.h>
#include <nlohmann/json.hpp>
#include <set>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/msgdlg.h>
#include <wx/regex.h>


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
    row1->Add( makeBtn( _( "新对话" ), &DIALOG_AI_SCHEMATIC_REVIEW::onClear ),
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
    registerAgentTools();
    m_chatPanel = new AI_CHAT_PANEL( this, &m_tools );
    m_chatPanel->hideHeader();
    m_chatPanel->setHasKnowledgeBase( true );
    m_chatPanel->setProjectFn(
            [this]()
            {
                wxString path = m_frame->Prj().GetProjectFullName();
                if( !wxFileName::FileExists( path ) )
                    path = m_frame->Schematic().GetFileName();
                return wxFileName::FileExists( path ) ? path : wxEmptyString;
            },
            wxT( "schematic" ),
            [this]()
            {
                wxString identity;
                for( const auto* sheet : m_frame->Schematic().GetTopLevelSheets() )
                    if( sheet )
                        identity += sheet->m_Uuid.AsString();
                return identity;
            } );

    m_chatPanel->setContextFn(
        [this]( const wxString& aQuery ) -> wxString { return systemPrompt( aQuery ); } );
    m_chatPanel->setLearningLocationFns(
            [this]( const wxString& aDiscussion )
            {
                using nlohmann::json;
                rebuildCache();
                std::map<wxString, bool> mentionCache;
                auto mentioned = [&]( const wxString& aName )
                {
                    if( aName.IsEmpty() ) return false;
                    auto cached = mentionCache.find( aName );
                    if( cached != mentionCache.end() ) return cached->second;
                    wxString escaped;
                    for( wxUniChar c : aName )
                    {
                        if( wxString( wxT( ".^$|()[]{}*+?\\" ) ).Find( c ) != wxNOT_FOUND ) escaped += '\\';
                        escaped += c;
                    }
                    wxRegEx expression( wxT( "(^|[^A-Za-z0-9_])" ) + escaped
                                        + wxT( "([^A-Za-z0-9_]|$)" ), wxRE_ICASE );
                    bool found = expression.IsValid() && expression.Matches( aDiscussion );
                    mentionCache[aName] = found;
                    return found;
                };
                std::set<wxString> selected;
                for( EDA_ITEM* item : m_frame->GetCurrentSelection() )
                    if( item->Type() == SCH_SYMBOL_T ) selected.insert( item->m_Uuid.AsString() );
                json locations = json::array();
                json netLocations = json::array();
                for( const auto& path : m_frame->Schematic().Hierarchy() )
                {
                    if( !path.LastScreen() ) continue;
                    for( SCH_ITEM* item : path.LastScreen()->Items() )
                    {
                        if( item->Type() != SCH_SYMBOL_T ) continue;
                        auto* symbol = static_cast<SCH_SYMBOL*>( item );
                        wxString ref = symbol->GetRef( &path );
                        bool isSelected = selected.count( symbol->m_Uuid.AsString() )
                                          && path == m_frame->GetCurrentSheet();
                        wxString net;
                        for( auto* pin : symbol->GetPins( &path ) )
                            if( auto* connection = pin->Connection( &path ) )
                                if( !connection->Name().IsEmpty() && mentioned( connection->Name() ) )
                                { net = connection->Name(); break; }
                        bool direct = isSelected || mentioned( ref );
                        if( !direct && net.IsEmpty() ) continue;
                        json location =
                                { { "project", "" }, { "file", path.LastScreen()->GetFileName().utf8_string() },
                                  { "sheet", ( _( "第 " ) + path.GetPageNumber() + _( " 页 " )
                                                + path.PathHumanReadable( false ) ).utf8_string() },
                                  { "sheet_path", path.PathAsString().utf8_string() },
                                  { "uuid", symbol->m_Uuid.AsString().utf8_string() },
                                  { "reference", ref.utf8_string() }, { "net", net.utf8_string() } };
                        if( direct && locations.size() < 32 ) locations.push_back( location );
                        else if( !direct && netLocations.size() < 32 ) netLocations.push_back( location );
                    }
                }
                for( const auto& location : netLocations )
                    if( locations.size() < 32 ) locations.push_back( location );
                return locations;
            },
            [this]( const nlohmann::json& aLocation )
            {
                wxString currentProject = m_frame->Prj().GetProjectFullName();
                if( !wxFileName::FileExists( currentProject ) ) currentProject = m_frame->Schematic().GetFileName();
                if( AI_MEMORY_STORE::ProjectKey( currentProject ).utf8_string()
                    != aLocation["project"].get<std::string>() )
                {
                    wxMessageBox( _( "请先打开知识点来源项目，再定位电路。" ), _( "学习库" ), wxOK, this );
                    return false;
                }
                for( auto& path : m_frame->Schematic().Hierarchy() )
                {
                    if( !path.LastScreen() || path.PathAsString().utf8_string()
                        != aLocation["sheet_path"].get<std::string>() ) continue;
                    for( SCH_ITEM* item : path.LastScreen()->Items() )
                    {
                        if( item->Type() != SCH_SYMBOL_T || item->m_Uuid.AsString().utf8_string()
                            != aLocation["uuid"].get<std::string>() ) continue;
                        if( path != m_frame->GetCurrentSheet() )
                            m_frame->GetToolManager()->RunAction<SCH_SHEET_PATH*>( SCH_ACTIONS::changeSheet, &path );
                        m_frame->FocusOnItem( item );
                        CallAfter( [this] { doClose(); m_frame->Raise(); } );
                        return true;
                    }
                }
                wxMessageBox( _( "原电路位置已变更或元件被删除。学习笔记仍保留原页名和位号。" ),
                              _( "无法定位电路" ), wxOK | wxICON_INFORMATION, this );
                return false;
            } );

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
}


// ===== Stats =====

void DIALOG_AI_SCHEMATIC_REVIEW::updateStats() const
{
    if( !m_statsLabel )
        return;
    m_statsLabel->SetLabel( wxString::Format(
        _( "%d 元件 | %d 网络 | %d 引脚 | %d 参数已解析 | %d 条检查结果" ),
        static_cast<int>( m_model.Symbols().size() ),
        static_cast<int>( m_model.Nets().size() ), m_model.PinCount(),
        m_model.ParsedValueCount(), static_cast<int>( m_model.Findings().size() ) ) );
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

    if( cmd == wxT( "追踪" ) || cmd == wxT( "trace" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ),
            args.IsEmpty() ? _( "用法: 追踪 <位号>（如 追踪 U1）" ) : cmdTrace( args ) );
        return true;
    }

    // Only the bare command requests the local checklist. Questions such as
    // "检查 U1 的供电网络" must reach the assistant instead of losing their arguments.
    if( ( cmd == wxT( "检查" ) || cmd == wxT( "review" ) ) && args.IsEmpty() )
    {
        m_chatPanel->appendMsg( wxT( "AI" ), cmdReview() );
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

    p += _( "你是一位资深硬件原理图评审工程师。请使用下方完整项目快照中的元件字段、"
            "规范化参数、层次页路径、引脚类型和网络端点进行分析。不得把缺失的数据当作已知事实，"
            "不得仅凭位号或网络名称臆测器件规格。每条结论必须引用位号、引脚或网络作为证据。\n"
            "请把结论明确分为：已确认问题、高概率风险、需要数据手册确认、缺少设计输入无法判断。"
            "确定性预检查结果是线索而不是最终结论；应结合上下文排除合理的并联输出、测试点、"
            "DNP和有意悬空设计。回答要专业、准确、简洁。\n\n" );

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

    p += AI_CALCBOOK::PromptExtension();
    p += buildContext();
    return p;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::buildContext() const
{
    wxString s;
    s.Printf( wxT( "## Project schematic snapshot\nFile: %s\nSheets: %d; components: %zu; "
                    "nets: %zu; pins: %d; normalized passive values: %d\n\n" ),
              m_frame->Schematic().GetFileName(), m_model.SheetCount(),
              m_model.Symbols().size(), m_model.Nets().size(), m_model.PinCount(),
              m_model.ParsedValueCount() );

    s += wxT( "## Components (complete project, resolved per hierarchical instance)\n" );
    for( const auto& [key, component] : m_model.Symbols() )
    {
        s += wxString::Format( wxT( "- %s | value=%s" ), component.ref, component.value );
        if( component.parsedValue.parsed )
            s += wxT( " | normalized=" ) + component.parsedValue.normalized;
        s += wxString::Format( wxT( " | footprint=%s | library=%s | sheet=%s | pins=%zu" ),
                               component.footprint, component.libId, component.sheetPath,
                               component.pins.size() );
        if( component.dnp )
            s += wxT( " | DNP" );
        if( component.excludedFromBom )
            s += wxT( " | excluded-from-BOM" );
        s += wxT( "\n" );

        for( const auto& [name, value] : component.fields )
        {
            if( name.CmpNoCase( wxT( "Reference" ) ) != 0
                && name.CmpNoCase( wxT( "Value" ) ) != 0
                && name.CmpNoCase( wxT( "Footprint" ) ) != 0 )
                s += wxString::Format( wxT( "  field[%s]=%s\n" ), name, value );
        }
    }

    s += wxT( "\n## Complete net connectivity\n" );
    for( const auto& [name, net] : m_model.Nets() )
    {
        s += wxString::Format( wxT( "- %s (%zu): " ), name, net.pins.size() );
        for( const AI_SCHEMATIC_PIN& pin : net.pins )
            s += wxString::Format( wxT( "%s.%s:%s[%s]@%s%s; " ), pin.ref, pin.number,
                                   pin.name, pin.canonicalType, pin.sheet,
                                   pin.dnp ? wxT( "(DNP)" ) : wxEmptyString );
        s += wxT( "\n" );
    }

    s += wxT( "\n## Deterministic pre-check findings\n" );
    if( m_model.Findings().empty() )
        s += wxT( "No deterministic finding. This does not prove the design is correct.\n" );
    else
    {
        for( const AI_SCHEMATIC_FINDING& finding : m_model.Findings() )
        {
            s += wxString::Format( wxT( "- [%s] [%s] %s: %s Recommendation: %s\n" ),
                                   finding.severity, finding.rule, finding.location,
                                   finding.evidence, finding.recommendation );
        }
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
              "  追踪 <位号>    — 查看元件及一跳相邻元件（如：追踪 U1）\n"
              "  检查           — 显示确定性预检查结果\n"
              "  概览            — 原理图统计摘要\n"
              "  帮助            — 显示此帮助\n\n"
              "其他输入将发送给 AI 大模型分析。" );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdSummary() const
{
    wxString s;
    s.Printf( _( "原理图概览：\n  图纸：%d 页\n  元件实例：%d 个\n  网络：%d 个\n"
                 "  引脚：%d 个\n  可解析无源参数：%d 个\n  确定性检查结果：%d 条" ),
              m_model.SheetCount(), static_cast<int>( m_model.Symbols().size() ),
              static_cast<int>( m_model.Nets().size() ), m_model.PinCount(),
              m_model.ParsedValueCount(), static_cast<int>( m_model.Findings().size() ) );
    return s;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdFind( const wxString& aRef ) const
{
    const AI_SCHEMATIC_SYMBOL* symbol = m_model.FindSymbol( aRef );
    if( !symbol )
        return wxString::Format( _( "找不到元件 '%s'。" ), aRef );

    wxString r;
    r.Printf( wxT( "%s: %s\n  原理图页: %s\n  器件库: %s\n  封装: %s\n"
                   "  数据手册: %s\n  DNP: %s\n  引脚: %zu 个\n" ),
              symbol->ref, symbol->value, symbol->sheetPath, symbol->libId,
              symbol->footprint.IsEmpty() ? _( "无" ) : symbol->footprint,
              symbol->datasheet.IsEmpty() ? _( "无" ) : symbol->datasheet,
              symbol->dnp ? _( "是" ) : _( "否" ), symbol->pins.size() );

    if( symbol->parsedValue.parsed )
        r += _( "  规范化参数: " ) + symbol->parsedValue.normalized + wxT( "\n" );

    for( const auto& [name, value] : symbol->fields )
        r += wxString::Format( wxT( "  字段 %s: %s\n" ), name, value );

    for( const AI_SCHEMATIC_PIN& pin : symbol->pins )
        r += wxString::Format( wxT( "  %s %-12s [%-12s] → %s\n" ), pin.number,
                               pin.name, pin.canonicalType, pin.net );
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdNet( const wxString& aName ) const
{
    const AI_SCHEMATIC_NET* net = m_model.FindNet( aName );
    if( !net )
        return wxString::Format( _( "找不到网络 '%s'。" ), aName );

    wxString r;
    r.Printf( _( "网络 %s: %d 个引脚\n" ), net->name,
              static_cast<int>( net->pins.size() ) );

    for( const AI_SCHEMATIC_PIN& pin : net->pins )
        r += wxString::Format( wxT( "  %s.%s %-12s [%-12s] 页:%s\n" ), pin.ref,
                               pin.number, pin.name, pin.canonicalType, pin.sheet );
    return r;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdPin( const wxString& aRef,
                                              const wxString& aNum ) const
{
    const AI_SCHEMATIC_SYMBOL* symbol = m_model.FindSymbol( aRef );
    if( !symbol )
        return wxString::Format( _( "找不到元件 '%s'。" ), aRef );

    for( const AI_SCHEMATIC_PIN& pin : symbol->pins )
    {
        if( pin.number == aNum )
        {
            return wxString::Format( wxT( "%s 脚 %s:\n  名称: %s\n  类型: %s\n  网络: %s" ),
                                     symbol->ref, pin.number, pin.name,
                                     pin.canonicalType, pin.net );
        }
    }

    return wxString::Format( _( "%s 没有 %s 脚。" ), symbol->ref, aNum );
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdTrace( const wxString& aRef ) const
{
    const AI_SCHEMATIC_SYMBOL* symbol = m_model.FindSymbol( aRef );
    if( !symbol )
        return wxString::Format( _( "找不到元件 '%s'。" ), aRef );

    wxString result = wxString::Format( _( "%s 的一跳连接：\n" ), symbol->ref );
    for( const AI_SCHEMATIC_PIN& sourcePin : symbol->pins )
    {
        result += wxString::Format( wxT( "  %s.%s → %s\n" ), symbol->ref,
                                    sourcePin.number, sourcePin.net );
        const AI_SCHEMATIC_NET* net = m_model.FindNet( sourcePin.net );
        if( !net )
            continue;

        for( const AI_SCHEMATIC_PIN& endpoint : net->pins )
        {
            if( endpoint.ref.CmpNoCase( symbol->ref ) != 0 )
                result += wxString::Format( wxT( "    ↳ %s.%s %s [%s] 页:%s\n" ),
                                            endpoint.ref, endpoint.number, endpoint.name,
                                            endpoint.canonicalType, endpoint.sheet );
        }
    }

    return result;
}


wxString DIALOG_AI_SCHEMATIC_REVIEW::cmdReview() const
{
    if( m_model.Findings().empty() )
        return _( "确定性预检查未发现问题。这不代表设计一定正确，仍需结合设计要求评审。" );

    wxString result;
    result.Printf( _( "确定性预检查：%d 条结果\n" ),
                   static_cast<int>( m_model.Findings().size() ) );
    for( const AI_SCHEMATIC_FINDING& finding : m_model.Findings() )
    {
        result += wxString::Format( wxT( "[%s] [%s] %s\n  证据: %s\n  建议: %s\n" ),
                                    finding.severity, finding.rule, finding.location,
                                    finding.evidence, finding.recommendation );
    }

    return result;
}


// ===== Cache rebuild =====

void DIALOG_AI_SCHEMATIC_REVIEW::rebuildCache() const
{
    bool refreshConnections = false;
    for( const auto& path : m_frame->Schematic().Hierarchy() )
    {
        if( !path.LastScreen() )
            continue;
        for( SCH_ITEM* item : path.LastScreen()->Items() )
        {
            if( item->IsConnectable() && item->IsConnectivityDirty() )
                refreshConnections = true;
            if( item->Type() == SCH_SYMBOL_T )
                for( SCH_PIN* pin : static_cast<SCH_SYMBOL*>( item )->GetPins( &path ) )
                    if( pin->IsConnectivityDirty() || !pin->Connection( &path ) )
                        refreshConnections = true;
            if( refreshConnections )
                break;
        }
        if( refreshConnections )
            break;
    }
    // Undo replaces symbol pins and invalidates their connection data. Rebuild the graph
    // before taking a snapshot; NO_CLEANUP leaves design items and undo history unchanged.
    if( refreshConnections )
        m_frame->RecalculateConnections( nullptr, NO_CLEANUP );
    m_model.Rebuild( m_frame->Schematic() );
}

void DIALOG_AI_SCHEMATIC_REVIEW::registerAgentTools()
{
    using nlohmann::json;
    const wxString empty = wxT( R"({"type":"object","properties":{},"additionalProperties":false})" );
    const wxString refSchema = wxT(
            R"({"type":"object","properties":{"ref":{"type":"string","minLength":1,"maxLength":100}},"required":["ref"],"additionalProperties":false})" );
    auto ref = []( const wxString& args )
    {
        return wxString::FromUTF8( json::parse( args.utf8_string() ).at( "ref" ).get<std::string>() );
    };
    m_tools.addTool( { wxT( "schematic_summary" ), _( "读取最新原理图的元件、网络和检查统计。" ), empty,
                       [this]( const wxString& )
                       {
                           rebuildCache();
                           return cmdSummary();
                       } } );
    m_tools.addTool( { wxT( "schematic_component" ), _( "查找元件的值、字段和所有引脚连接。" ), refSchema,
                       [this, ref]( const wxString& args )
                       {
                           rebuildCache();
                           return cmdFind( ref( args ) );
                       } } );
    m_tools.addTool( { wxT( "schematic_trace" ), _( "追踪元件引脚与其他元件之间的网络连接。" ), refSchema,
                       [this, ref]( const wxString& args )
                       {
                           rebuildCache();
                           return cmdTrace( ref( args ) );
                       } } );
    m_tools.addTool(
            { wxT( "schematic_net" ), _( "读取指定网络的全部引脚。" ),
              wxT( R"({"type":"object","properties":{"name":{"type":"string","minLength":1,"maxLength":300}},"required":["name"],"additionalProperties":false})" ),
              [this]( const wxString& args )
              {
                  rebuildCache();
                  return cmdNet( wxString::FromUTF8( json::parse( args.utf8_string() )["name"].get<std::string>() ) );
              } } );
    m_tools.addTool(
            { wxT( "schematic_check" ),
              _( "重新进行确定性预检查：缺失字段、单引脚网络、输出冲突等，并读取已有 ERC 标记。不是完整 ERC。" ), empty,
              [this]( const wxString& )
              {
                  rebuildCache();
                  return cmdReview();
              } } );
    m_tools.addTool(
            { wxT( "search_knowledge" ), _( "按问题检索已上传的参考资料。" ),
              wxT( R"({"type":"object","properties":{"query":{"type":"string","maxLength":1000}},"required":["query"],"additionalProperties":false})" ),
              [this]( const wxString& args )
              {
                  return m_kb.retrieveContext(
                          wxString::FromUTF8( json::parse( args.utf8_string() )["query"].get<std::string>() ), 7000 );
              } } );

    // Resolve the target again for both preview and execution. A model must provide the old value.
    auto target = [this]( const wxString& args ) -> std::pair<SCH_SYMBOL*, SCH_SCREEN*>
    {
        json        j = json::parse( args.utf8_string() );
        wxString    reference = wxString::FromUTF8( j.at( "ref" ).get<std::string>() );
        wxString    expected = wxString::FromUTF8( j.at( "expected_value" ).get<std::string>() );
        SCH_SYMBOL* found = nullptr;
        SCH_SCREEN* screen = nullptr;
        int         matches = 0;
        for( const auto& path : m_frame->Schematic().Hierarchy() )
        {
            if( !path.LastScreen() )
                continue;
            for( SCH_ITEM* item : path.LastScreen()->Items() )
            {
                if( item->Type() != SCH_SYMBOL_T )
                    continue;
                auto* symbol = static_cast<SCH_SYMBOL*>( item );
                if( symbol->GetRef( &path ).CmpNoCase( reference ) == 0 )
                {
                    found = symbol;
                    screen = path.LastScreen();
                    ++matches;
                }
            }
        }
        if( matches != 1 )
            throw std::runtime_error( "Reference must identify one single-unit symbol instance." );
        int instances = 0;
        for( const auto& path : m_frame->Schematic().Hierarchy() )
            if( path.LastScreen() == screen )
                ++instances;
        if( instances != 1 || found->IsMultiUnit() || found->GetEditFlags() != 0 )
            throw std::runtime_error(
                    "Shared hierarchical sheets or symbols being edited cannot be changed by this tool." );
        if( found->GetField( FIELD_T::VALUE )->GetText() != expected )
            throw std::runtime_error( "The symbol value changed. Query it again before proposing a change." );
        if( !m_frame->Schematic().GetCurrentVariant().IsEmpty() )
            throw std::runtime_error( "Variant-specific values must be edited in the symbol properties dialog." );
        return { found, screen };
    };
    m_tools.addTool(
            { wxT( "set_symbol_value" ),
              _( "修改一个原理图元件的值。先查询 expected_value；用户确认预览后应用，可撤销。" ),
              wxT( R"({"type":"object","properties":{"ref":{"type":"string","minLength":1,"maxLength":100},"expected_value":{"type":"string","maxLength":1000},"value":{"type":"string","minLength":1,"maxLength":1000}},"required":["ref","expected_value","value"],"additionalProperties":false})" ),
              [this, target]( const wxString& args )
              {
                  auto [symbol, screen] = target( args );
                  json       j = json::parse( args.utf8_string() );
                  wxString   value = wxString::FromUTF8( j["value"].get<std::string>() );
                  SCH_COMMIT commit( m_frame );
                  commit.Modify( symbol, screen );
                  symbol->GetField( FIELD_T::VALUE )->SetText( value );
                  commit.Push( _( "AI 修改元件值" ) );
                  rebuildCache();
                  return wxString::FromUTF8(
                          json( { { "applied", true },
                                  { "value", symbol->GetField( FIELD_T::VALUE )->GetText().utf8_string() },
                                  { "value_verified", symbol->GetField( FIELD_T::VALUE )->GetText() == value },
                                  { "precheck_findings", m_model.Findings().size() },
                                  { "undo_available", true },
                                  { "full_erc_run", false } } )
                                  .dump() );
              },
              true,
              [target]( const wxString& args )
              {
                  target( args );
                  json j = json::parse( args.utf8_string() );
                  return wxString::Format(
                          _( "修改元件 %s 的值：\n%s → %s\n\n可在原理图编辑器中撤销。修改后仍需检查设计要求。" ),
                          wxString::FromUTF8( j["ref"].get<std::string>() ),
                          wxString::FromUTF8( j["expected_value"].get<std::string>() ),
                          wxString::FromUTF8( j["value"].get<std::string>() ) );
              } } );

    registerCalcBookTools();
}


void DIALOG_AI_SCHEMATIC_REVIEW::registerCalcBookTools()
{
    // 生成物放在原理图旁边的 calcbook/ 目录，用户容易找到
    auto outputDir = [this]() -> wxString
    {
        wxFileName schematic( m_frame->Schematic().GetFileName() );

        if( schematic.IsOk() && !schematic.GetPath().IsEmpty() )
            return schematic.GetPath() + wxT( "/calcbook" );

        return wxFileName( wxFileName::GetTempDir(), wxEmptyString ).GetPath()
               + wxT( "/kicad-calcbook-out" );
    };

    AI_CALCBOOK::RegisterTools( m_tools, outputDir );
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
                wxString net;
                if( SCH_CONNECTION* connection = pin->Connection( &sh ) )
                    net = connection->Name();

                if( net.IsEmpty() || net == wxT( "<NO NET>" ) )
                    net = pin->GetDefaultNetName( sh );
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
        pn["name"] = n.utf8_string();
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
