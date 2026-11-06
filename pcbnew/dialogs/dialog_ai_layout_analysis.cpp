/* KiCad AI PCB助手 — 复用 AI_CHAT_PANEL，完整的现代化 UI */
#include "dialog_ai_layout_analysis.h"
#include <ai/pcb_geometry_analyzer.h>
#include <board.h>
#include <board_commit.h>
#include <project.h>
#include <cmath>
#include <board_design_settings.h>
#include <footprint.h>
#include <pad.h>
#include <pcb_edit_frame.h>
#include <pcb_track.h>
#include <zone.h>
#include <wx/choicdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

DIALOG_AI_LAYOUT_ANALYSIS::DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* aParent )
    : DIALOG_SHIM( aParent, wxID_ANY, _( "AI PCB助手" ),
                   wxDefaultPosition, wxSize( 880, 700 ),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX | wxMINIMIZE_BOX ),
      m_frame( aParent ),
      m_board( nullptr ),
      m_loaded( false )
{
    auto* ms = new wxBoxSizer( wxVERTICAL );

    // === 顶部工具栏 ===
    auto* toolbar = new wxPanel( this );
    toolbar->SetBackgroundColour( wxColour( 245, 245, 245 ) );
    auto* ts = new wxBoxSizer( wxVERTICAL );

    auto* row1 = new wxBoxSizer( wxHORIZONTAL );

    auto* titleLabel = new wxStaticText( toolbar, wxID_ANY, _( "AI PCB助手" ) );
    titleLabel->SetForegroundColour( wxColour( 30, 30, 30 ) );
    titleLabel->SetFont( titleLabel->GetFont().Bold().Scaled( 1.2 ) );
    row1->Add( titleLabel, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12 );

    // PCB stats — sits between title and buttons
    m_statsLabel = new wxStaticText( toolbar, wxID_ANY, wxEmptyString );
    m_statsLabel->SetForegroundColour( wxColour( 100, 116, 139 ) );
    m_statsLabel->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    row1->Add( m_statsLabel, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 16 );

    row1->AddStretchSpacer();

    auto makeBtn = [&]( const wxString& label, auto handler ) -> wxButton*
    {
        auto* btn = new wxButton( toolbar, wxID_ANY, label, wxDefaultPosition, wxSize( 70, 28 ) );
        btn->SetBackgroundColour( wxColour( 230, 230, 230 ) );
        btn->SetForegroundColour( wxColour( 30, 30, 30 ) );
        btn->Bind( wxEVT_BUTTON, handler, this );
        return btn;
    };

    auto* loadBtn = new wxButton( toolbar, wxID_ANY, _( "加载PCB" ),
                                  wxDefaultPosition, wxSize( 70, 28 ) );
    loadBtn->SetBackgroundColour( wxColour( 66, 133, 244 ) );
    loadBtn->SetForegroundColour( *wxWHITE );
    loadBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { onLoad(); updateStats(); } );
    row1->Add( loadBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "评审模板" ), &DIALOG_AI_LAYOUT_ANALYSIS::onTemplates ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "知识库" ), &DIALOG_AI_LAYOUT_ANALYSIS::onKnowledge ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "设置" ), &DIALOG_AI_LAYOUT_ANALYSIS::onSettings ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );
    row1->Add( makeBtn( _( "新对话" ), &DIALOG_AI_LAYOUT_ANALYSIS::onClear ),
               0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );

    auto* closeBtn = new wxButton( toolbar, wxID_ANY, _( "关闭" ),
                                   wxDefaultPosition, wxSize( 50, 28 ) );
    closeBtn->SetBackgroundColour( wxColour( 230, 230, 230 ) );
    closeBtn->SetForegroundColour( wxColour( 30, 30, 30 ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { doClose(); } );
    row1->Add( closeBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    ts->Add( row1, 0, wxEXPAND | wxTOP | wxBOTTOM, 6 );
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
                if( !wxFileName::FileExists( path ) && m_frame->GetBoard() )
                    path = m_frame->GetBoard()->GetFileName();
                return wxFileName::FileExists( path ) ? path : wxEmptyString;
            },
            wxT( "pcb" ),
            [this]()
            {
                BOARD* board = m_frame->GetBoard();
                return board ? board->m_Uuid.AsString() : wxEmptyString;
            } );

    m_chatPanel->setContextFn(
        [this]( const wxString& aQuery ) -> wxString { return buildPrompt( aQuery ); } );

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

    // 关闭处理
    disableCloseHandler();
    Bind( wxEVT_CLOSE_WINDOW, [this]( wxCloseEvent& evt )
    {
        evt.Veto();
        doClose();
    } );

    SetSizer( ms );
    Layout();
    finishDialogSettings();

    // Try to auto-load if a PCB is already open.  If the user opens the
    // assistant first and loads a PCB later, ensureLoaded() (called before
    // every message) will pick it up.
    onLoad();

    // Taskbar icon
    m_savedSize = wxSize( 880, 700 );
    m_preMinimizeSize = m_savedSize;
#ifdef __WXMSW__
    {
        HWND hwnd = GetHandle();
        if( hwnd )
            SetWindowLongPtr( hwnd, GWL_EXSTYLE,
                              GetWindowLongPtr( hwnd, GWL_EXSTYLE ) | WS_EX_APPWINDOW );
    }
#endif

    // Minimize / restore size handling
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

}

DIALOG_AI_LAYOUT_ANALYSIS::~DIALOG_AI_LAYOUT_ANALYSIS()
{
    m_chatPanel->onBeforeDestroy();
}


// ===== Close =====

void DIALOG_AI_LAYOUT_ANALYSIS::doClose()
{
    SaveControlState();
    if( !m_chatPanel->getSettings().kbPersistMemory )
    {
        m_kb.clear();
        AI_KNOWLEDGE_BASE::clearDiskCache();
    }
    m_chatPanel->onBeforeDestroy();
    wxDialog::Show( false );
}


// ===== Toolbar handlers =====

void DIALOG_AI_LAYOUT_ANALYSIS::onLoad()
{
    if( !m_frame || !m_frame->GetBoard() )
    {
        m_board = nullptr;
        m_loaded = false;
        m_cachedContext.Clear();
        return;
    }
    m_board = m_frame->GetBoard();
    m_loaded = true;

    // Build comprehensive review context: board overview (always complete) +
    // geometric details (best-effort, may be truncated for large boards)
    {
        BOARD* b = m_board;
        BOX2I bb = b->ComputeBoundingBox( false, false );
        BOARD_DESIGN_SETTINGS& ds = b->GetDesignSettings();

        // === Board overview: always built, never truncated ===
        wxString overview;
        overview += wxT( "## PCB概览\n" );
        overview += wxString::Format( wxT( "文件: %s\n" ), b->GetFileName() );
        overview += wxString::Format( wxT( "尺寸: %.1f x %.1f mm  层数: %d\n\n" ),
                                      pcbIUScale.IUTomm( bb.GetWidth() ),
                                      pcbIUScale.IUTomm( bb.GetHeight() ),
                                      b->GetCopperLayerCount() );

        overview += wxT( "### 设计规则\n" );
        overview += wxString::Format( wxT( "最小线宽 %.3fmm  最小间距 %.3fmm  最小过孔 %.3fmm  最小钻孔 %.3fmm\n\n" ),
                                      pcbIUScale.IUTomm( ds.m_TrackMinWidth ),
                                      pcbIUScale.IUTomm( ds.m_MinClearance ),
                                      pcbIUScale.IUTomm( ds.m_ViasMinSize ),
                                      pcbIUScale.IUTomm( ds.m_MinThroughDrill ) );

        int smd = 0, tht = 0, bga = 0, conn = 0, passive = 0, icCount = 0;
        for( FOOTPRINT* fp : b->Footprints() )
        {
            if( fp->GetAttributes() & FP_SMD )  smd++;
            if( fp->GetAttributes() & FP_THROUGH_HOLE ) tht++;
            wxString ref = fp->GetReference().Upper();
            if( ref.StartsWith( "U" ) || ref.StartsWith( "IC" ) ) icCount++;
            if( ref.StartsWith( "J" ) || ref.StartsWith( "P" ) ) conn++;
            if( ref.StartsWith( "R" ) || ref.StartsWith( "C" ) || ref.StartsWith( "L" ) ) passive++;
            if( fp->GetValue().Upper().Contains( "BGA" ) ) bga++;
        }
        int tr = 0, vi = 0;
        for( PCB_TRACK* t : b->Tracks() )
            ( t->Type() == PCB_VIA_T ) ? vi++ : tr++;

        overview += wxT( "### 元件与网络统计\n" );
        overview += wxString::Format( wxT( "元件 %d 个（SMD %d  插件 %d  BGA %d）  IC %d  连接器 %d  阻容感 %d\n" ),
                                      (int) b->Footprints().size(), smd, tht, bga, icCount, conn, passive );
        overview += wxString::Format( wxT( "网络 %d  走线段 %d  过孔 %d  覆铜 %d\n\n" ),
                                      b->GetNetCount(), tr, vi, (int) b->Zones().size() );

        // === Geometric details: best-effort, may fail on complex boards ===
        wxString geo;
        try
        {
            geo = PcbGeom::buildSmartContext( b, 3000 );
        }
        catch( ... )
        {
            geo = _( "(几何细节提取失败)" );
        }

        m_cachedContext = wxT( "=== PCB评审数据 ===\n\n" ) + overview
                        + wxT( "### 详细几何数据\n" ) + geo;
    }

    updateStats();
}

void DIALOG_AI_LAYOUT_ANALYSIS::onTemplates( wxCommandEvent& )
{
    auto groups = get_review_templates();
    wxArrayString items;
    std::vector<wxString> names;
    for( auto& g : groups )
        for( auto& t : g.templates )
        {
            if( g.label.Contains( wxT( "PCB" ) ) || g.label.Contains( wxT( "布局" ) ) )
            {
                items.Add( g.label + wxT( " / " ) + t.name + wxT( " - " ) + t.description );
                names.push_back( t.name );
            }
        }
    wxMultiChoiceDialog dlg( this, _( "选择评审模板（可多选）" ), _( "评审模板" ), items );
    if( dlg.ShowModal() != wxID_OK )
        return;
    m_activeTemplates.Clear();
    for( int idx : dlg.GetSelections() )
        m_activeTemplates.Add( names[idx] );
    if( m_activeTemplates.IsEmpty() )
    {
        m_chatPanel->appendMsg( wxT( "AI" ), _( "未选择模板。" ) );
        return;
    }
    wxString msg = _( "已选择评审模板：" );
    for( const auto& n : m_activeTemplates )
        msg += wxT( "\n  - " ) + n;
    m_chatPanel->appendMsg( wxT( "AI" ), msg );
}

void DIALOG_AI_LAYOUT_ANALYSIS::onKnowledge( wxCommandEvent& )
{
    auto res = m_kb.uploadFile( this );
    if( !res.log.IsEmpty() )
        m_chatPanel->appendMsg( wxT( "AI" ), res.log );
}

void DIALOG_AI_LAYOUT_ANALYSIS::onSettings( wxCommandEvent& )
{
    AI_SETTINGS s = ai_settings_load();
    if( ai_settings_show_dialog( this, s, true ) )
    {
        m_chatPanel->setSettings( s );
        m_chatPanel->appendMsg( wxT( "AI" ), _( "设置已更新。" ) );
    }
}

void DIALOG_AI_LAYOUT_ANALYSIS::onClear( wxCommandEvent& )
{
    m_chatPanel->clearAll();
}


// ===== Stats =====

void DIALOG_AI_LAYOUT_ANALYSIS::updateStats()
{
    if( !m_board || !m_statsLabel )
        return;
    int tr = 0, vi = 0;
    for( PCB_TRACK* t : m_board->Tracks() )
        ( t->Type() == PCB_VIA_T ) ? vi++ : tr++;
    m_statsLabel->SetLabel( wxString::Format(
        _( "%d 元件 | %d 网络 | %d 走线 | %d 过孔 | %d 覆铜" ),
        (int) m_board->Footprints().size(), m_board->GetNetCount(),
        tr, vi, (int) m_board->Zones().size() ) );
    m_statsLabel->GetParent()->Layout();
}


// ===== Command preprocessing =====

bool DIALOG_AI_LAYOUT_ANALYSIS::preprocessInput( const wxString& aInput )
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

    if( cmd == wxT( "找" ) || cmd == wxT( "find" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ),
            args.IsEmpty() ? _( "用法: 找 <位号>（如 找 U1）" ) : cmdFind( args ) );
        return true;
    }

    if( cmd == wxT( "网" ) || cmd == wxT( "net" ) )
    {
        m_chatPanel->appendMsg( wxT( "AI" ),
            args.IsEmpty() ? _( "用法: 网 <网络名>（如 网 VCC）" ) : cmdNet( args ) );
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

wxString DIALOG_AI_LAYOUT_ANALYSIS::buildPrompt( const wxString& aQuery ) const
{
    // Always refresh the actual board, including after undo or changing projects.
    const_cast<DIALOG_AI_LAYOUT_ANALYSIS*>( this )->onLoad();
    // Safe lazy-load: if the user opened a PCB after the assistant, load it now.
    // Called from the UI thread during message send — board is fully initialised.
    if( !m_board && m_frame && m_frame->GetBoard() )
        const_cast<DIALOG_AI_LAYOUT_ANALYSIS*>( this )->onLoad();

    wxString p;

    p += _( "你是一个 AI 助手，擅长 PCB 设计但不仅限于 PCB。你可以自由回答任何问题。\n\n"
            "如果用户要求评审 PCB，请按以下维度分析（引用下方 PCB 数据中的具体数值）：\n"
            "1) 布局合理性  2) 布线质量  3) 电源完整性  4) EMC/信号完整性  5) 可制造性\n\n"
            "如果 PCB 数据为空，直接告诉用户「请先打开 PCB 文件，点击加载PCB」。\n"
            "回答要专业、准确、简洁。\n\n" );

    if( !m_activeTemplates.IsEmpty() )
    {
        p += _( "## 专项评审标准\n" );
        for( const auto& tn : m_activeTemplates )
        {
            auto pr = find_template_prompt( tn );
            if( !pr.IsEmpty() )
                p += pr + wxT( "\n" );
        }
        p += wxT( "\n" );
    }

    if( !m_kb.isEmpty() )
    {
        wxString q = aQuery.Strip( wxString::both );
        if( q.IsEmpty() )
            q = _( "PCB DFM 信号完整性 电源完整性 EMC 热设计" );
        wxString ksr = m_kb.retrieveContext( q, 5000 );
        if( !ksr.IsEmpty() )
            p += wxT( "## 知识库参考资料\n" ) + ksr + wxT( "\n" );
    }

    if( m_board )
        p += fullContext();
    else
        p += _( "当前未加载PCB文件。用户需要先打开PCB文件并点击「加载PCB」。\n" );
    return p;
}

void DIALOG_AI_LAYOUT_ANALYSIS::registerAgentTools()
{
    using nlohmann::json;
    const wxString empty = wxT( R"({"type":"object","properties":{},"additionalProperties":false})" );
    m_tools.addTool( { wxT( "pcb_summary" ), _( "读取最新 PCB 的元件、网络、走线和层数。" ), empty,
                       [this]( const wxString& )
                       {
                           onLoad();
                           return cmdSummary();
                       } } );
    m_tools.addTool(
            { wxT( "pcb_component" ), _( "读取封装详情及绝对坐标（mm），移动前必须查询。" ),
              wxT( R"({"type":"object","properties":{"ref":{"type":"string","minLength":1,"maxLength":100}},"required":["ref"],"additionalProperties":false})" ),
              [this]( const wxString& args )
              {
                  onLoad();
                  wxString reference =
                          wxString::FromUTF8( json::parse( args.utf8_string() )["ref"].get<std::string>() );
                  FOOTPRINT* fp = m_board ? m_board->FindFootprintByReference( reference ) : nullptr;
                  if( !fp )
                      throw std::runtime_error( "Footprint not found." );
                  return cmdFind( reference ) + wxT( "\n" )
                         + wxString::FromUTF8( json( { { "x_mm", pcbIUScale.IUTomm( fp->GetPosition().x ) },
                                                       { "y_mm", pcbIUScale.IUTomm( fp->GetPosition().y ) },
                                                       { "locked", fp->IsLocked() } } )
                                                       .dump() );
              } } );
    m_tools.addTool(
            { wxT( "pcb_net" ), _( "读取指定 PCB 网络的连接。" ),
              wxT( R"({"type":"object","properties":{"name":{"type":"string","minLength":1,"maxLength":300}},"required":["name"],"additionalProperties":false})" ),
              [this]( const wxString& args )
              {
                  onLoad();
                  return cmdNet( wxString::FromUTF8( json::parse( args.utf8_string() )["name"].get<std::string>() ) );
              } } );
    m_tools.addTool( { wxT( "pcb_check" ), _( "读取已有 DRC 标记并重新计算关键跨网络几何间距。此工具不运行完整 DRC。" ),
                       empty, [this]( const wxString& )
                       {
                           onLoad();
                           if( !m_board )
                               throw std::runtime_error( "No board loaded." );
                           return wxString::FromUTF8(
                                   json( { { "full_drc_run", false },
                                           { "existing_markers", PcbGeom::extractDrcDetails( m_board, 100 ) },
                                           { "net_spacings", PcbGeom::computeNetSpacings( m_board, 5.0, 30 ) } } )
                                           .dump() );
                       } } );
    m_tools.addTool(
            { wxT( "search_knowledge" ), _( "检索已上传的 PCB 参考资料。" ),
              wxT( R"({"type":"object","properties":{"query":{"type":"string","maxLength":1000}},"required":["query"],"additionalProperties":false})" ),
              [this]( const wxString& args )
              {
                  return m_kb.retrieveContext(
                          wxString::FromUTF8( json::parse( args.utf8_string() )["query"].get<std::string>() ), 7000 );
              } } );

    auto target = [this]( const wxString& args ) -> FOOTPRINT*
    {
        json   j = json::parse( args.utf8_string() );
        BOARD* board = m_frame->GetBoard();
        if( !board )
            throw std::runtime_error( "No board loaded." );
        wxString   reference = wxString::FromUTF8( j["ref"].get<std::string>() );
        FOOTPRINT* found = nullptr;
        int        matches = 0;
        for( FOOTPRINT* fp : board->Footprints() )
            if( fp->GetReference().CmpNoCase( reference ) == 0 )
            {
                found = fp;
                ++matches;
            }
        if( matches != 1 )
            throw std::runtime_error( "Reference must identify exactly one footprint." );
        if( found->IsLocked() || found->GetEditFlags() != 0 )
            throw std::runtime_error( "Footprint is locked or being edited." );
        for( const char* key : { "x_mm", "y_mm", "expected_x_mm", "expected_y_mm" } )
        {
            double v = j.at( key ).get<double>();
            if( !std::isfinite( v ) || std::abs( v ) > 2000 )
                throw std::runtime_error( "Coordinate outside the supported range (-2000 to 2000 mm)." );
        }
        if( std::abs( pcbIUScale.IUTomm( found->GetPosition().x ) - j["expected_x_mm"].get<double>() ) > 0.000001
            || std::abs( pcbIUScale.IUTomm( found->GetPosition().y ) - j["expected_y_mm"].get<double>() ) > 0.000001 )
            throw std::runtime_error( "Footprint moved since the last query. Query its coordinates again." );
        return found;
    };
    m_tools.addTool(
            { wxT( "move_footprint" ),
              _( "移动一个未锁定封装到绝对坐标（mm），需要旧坐标。用户确认后执行，可撤销；不会重新布线。" ),
              wxT( R"({"type":"object","properties":{"ref":{"type":"string","minLength":1,"maxLength":100},"x_mm":{"type":"number","minimum":-2000,"maximum":2000},"y_mm":{"type":"number","minimum":-2000,"maximum":2000},"expected_x_mm":{"type":"number","minimum":-2000,"maximum":2000},"expected_y_mm":{"type":"number","minimum":-2000,"maximum":2000}},"required":["ref","x_mm","y_mm","expected_x_mm","expected_y_mm"],"additionalProperties":false})" ),
              [this, target]( const wxString& args )
              {
                  FOOTPRINT*   fp = target( args );
                  json         j = json::parse( args.utf8_string() );
                  VECTOR2I     position( pcbIUScale.mmToIU( j["x_mm"].get<double>() ),
                                         pcbIUScale.mmToIU( j["y_mm"].get<double>() ) );
                  BOARD_COMMIT commit( m_frame );
                  commit.Modify( fp );
                  fp->SetPosition( position );
                  commit.Push( _( "AI 移动封装" ) );
                  onLoad();
                  return wxString::FromUTF8( json( { { "applied", true },
                                                     { "undo_available", true },
                                                     { "x_mm", pcbIUScale.IUTomm( fp->GetPosition().x ) },
                                                     { "y_mm", pcbIUScale.IUTomm( fp->GetPosition().y ) },
                                                     { "position_verified", fp->GetPosition() == position },
                                                     { "full_drc_run", false },
                                                     { "tracks_rerouted", false } } )
                                                     .dump() );
              },
              true,
              [target]( const wxString& args )
              {
                  target( args );
                  json j = json::parse( args.utf8_string() );
                  return wxString::Format(
                          _( "移动封装 %s：\n(%.6f, %.6f) → (%.6f, %.6f) mm\n\n"
                             "现有走线不会自动重新布线，覆铜需重新填充。修改后请运行 DRC。可在 PCB 编辑器中撤销。" ),
                          wxString::FromUTF8( j["ref"].get<std::string>() ), j["expected_x_mm"].get<double>(),
                          j["expected_y_mm"].get<double>(), j["x_mm"].get<double>(), j["y_mm"].get<double>() );
              } } );
}

wxString DIALOG_AI_LAYOUT_ANALYSIS::fullContext() const
{
    if( !m_board )
        return _( "无PCB数据。先打开一个PCB文件，然后点击「刷新」。" );
    return m_cachedContext;
}


// ===== Local commands =====

wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdHelp() const
{
    return _( "可用命令：\n"
              "  找 <位号>      — 查找元件详情（如：找 U1）\n"
              "  网 <网络名>     — 查看网络连接（如：网 VCC）\n"
              "  概览            — PCB统计摘要\n"
              "  帮助            — 显示此帮助\n\n"
              "其他输入将发送给 AI 大模型分析。" );
}

wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdSummary() const
{
    if( !m_board )
        return _( "请先点击「加载PCB」。" );

    int fp = (int) m_board->Footprints().size();
    int tr = 0, vi = 0;
    for( PCB_TRACK* t : m_board->Tracks() )
        ( t->Type() == PCB_VIA_T ) ? vi++ : tr++;

    return wxString::Format( _( "%s\n层数: %d  元件: %d  走线: %d  过孔: %d  网络: %u  覆铜: %d" ),
                             m_board->GetFileName(),
                             m_board->GetCopperLayerCount(),
                             fp, tr, vi,
                             m_board->GetNetCount(),
                             (int) m_board->Zones().size() );
}

wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdFind( const wxString& ref ) const
{
    if( !m_board )
        return _( "请先点击「加载PCB」。" );

    FOOTPRINT* fp = m_board->FindFootprintByReference( ref );
    if( !fp )
        return wxString::Format( _( "找不到 '%s'。" ), ref );

    const char* at = ( fp->GetAttributes() & FP_SMD )         ? "SMD" :
                     ( fp->GetAttributes() & FP_THROUGH_HOLE ) ? "插件" :
                                                                  "其他";
    return wxString::Format( wxT( "%s: %s [%s]  层: %s  %d焊盘  库: %s" ),
                             fp->GetReference(),
                             fp->GetValue(),
                             at,
                             m_board->GetLayerName( fp->GetLayer() ),
                             (int) fp->Pads().size(),
                             fp->GetFPIDAsString() );
}

wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdNet( const wxString& n ) const
{
    if( !m_board )
        return _( "请先点击「加载PCB」。" );

    NETINFO_ITEM* ni = m_board->FindNet( n );
    if( !ni )
        return wxString::Format( _( "找不到网络 '%s'。" ), n );

    wxString nc = ni->GetNetClass() ? ni->GetNetClass()->GetName() : _( "默认" );
    wxString r;
    int nodeCount = 0;

    for( FOOTPRINT* fp : m_board->Footprints() )
    {
        for( PAD* pad : fp->Pads() )
        {
            if( pad->GetNetname() == n )
            {
                nodeCount++;
                r += wxString::Format( wxT( "  %s.%s (%s)\n" ),
                                       fp->GetReference(), pad->GetNumber(),
                                       m_board->GetLayerName( pad->GetLayer() ) );
            }
        }
    }
    return wxString::Format( _( "网络: %s  类别: %s  节点: %d\n" ),
                             ni->GetNetname(), nc, nodeCount ) + r;
}
