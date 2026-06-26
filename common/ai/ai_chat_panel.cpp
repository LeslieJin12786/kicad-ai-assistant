/* KiCad AI - 现代化聊天面板 */
#include "ai_chat_panel.h"
#include "ai_image_utils.h"
#include "ai_review_templates.h"
#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>
#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/filedlg.h>
#include <wx/font.h>
#include <wx/gdicmn.h>
#include <wx/richtext/richtextctrl.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tokenzr.h>
#include <algorithm>
#include <vector>

wxDEFINE_EVENT( AI_CHAT_DONE, wxThreadEvent );

// ===== Markdown 渲染支持 =====
enum class MDType
{
    H1, H2, H3,
    BULLET, NUMBER,
    PARAGRAPH,
    BLANK
};

struct MDSpan
{
    wxString text;
    bool     bold;
};

struct MDElement
{
    MDType              type = MDType::PARAGRAPH;
    wxString            text;
    std::vector<MDSpan> spans;
    int                 num = 0;
};

static std::vector<MDSpan> parseBoldSpans( const wxString& s )
{
    std::vector<MDSpan> result;
    wxString cur;
    bool     inBold = false;
    int      i = 0;

    while( i < (int)s.length() )
    {
        if( i + 1 < (int)s.length() && s[i] == '*' && s[i+1] == '*' )
        {
            if( !cur.IsEmpty() )
            {
                MDSpan sp; sp.text = cur; sp.bold = inBold;
                result.push_back( sp );
                cur.Clear();
            }
            inBold = !inBold;
            i += 2;
        }
        else
        {
            cur += s[i];
            i++;
        }
    }

    if( !cur.IsEmpty() )
    {
        MDSpan sp; sp.text = cur; sp.bold = inBold;
        result.push_back( sp );
    }

    return result;
}

static bool mdStartsWith( const wxString& s, const wxString& pfx )
{
    return s.length() >= pfx.length() && s.Left( pfx.length() ) == pfx;
}

static std::vector<MDElement> parseMarkdown( const wxString& input )
{
    std::vector<MDElement> elements;

    wxString remaining = input;
    wxArrayString blocks;
    while( !remaining.IsEmpty() )
    {
        int pos = remaining.Find( wxT( "\n\n" ) );
        if( pos == wxNOT_FOUND ) { blocks.Add( remaining ); break; }
        blocks.Add( remaining.Left( pos ) );
        remaining = remaining.Mid( pos + 2 );
    }

    for( const wxString& block : blocks )
    {
        if( block.IsEmpty() || block.Strip(wxString::both).IsEmpty() )
        {
            MDElement el; el.type = MDType::BLANK;
            elements.push_back( el );
            continue;
        }

        wxStringTokenizer tnz( block, wxT( "\n" ) );
        while( tnz.HasMoreTokens() )
        {
            wxString line = tnz.GetNextToken();
            MDElement el;
            wxString rest = line;

            if( mdStartsWith( rest, wxT( "### " ) ) ) { el.type = MDType::H3; el.text = rest.Mid(4); }
            else if( mdStartsWith( rest, wxT( "## " ) ) ) { el.type = MDType::H2; el.text = rest.Mid(3); }
            else if( mdStartsWith( rest, wxT( "# " ) ) ) { el.type = MDType::H1; el.text = rest.Mid(2); }
            else if( mdStartsWith( rest, wxT( "- " ) ) || mdStartsWith( rest, wxT( "* " ) ) )
            { el.type = MDType::BULLET; el.text = rest.Mid(2); }
            else
            {
                int i = 0, num = 0;
                while( i < (int)rest.length() && rest[i] >= '0' && rest[i] <= '9' )
                { num = num * 10 + (rest[i] - '0'); i++; }
                if( num > 0 && i < (int)rest.length() && rest[i] == '.'
                    && i + 1 < (int)rest.length() && rest[i+1] == ' ' )
                { el.type = MDType::NUMBER; el.text = rest.Mid(i+2); el.num = num; }
                else { el.type = MDType::PARAGRAPH; el.text = rest; }
            }

            el.spans = parseBoldSpans( el.text );
            elements.push_back( el );
        }
    }

    return elements;
}

// ===== 配色方案 (亮色主题) =====
static const wxColour C_BG( 255, 255, 255 );         // 白色背景
static const wxColour C_HEADER( 245, 245, 245 );      // 顶栏浅灰
static const wxColour C_USER_BUBBLE( 220, 236, 245 ); // 用户气泡 (浅蓝)
static const wxColour C_AI_BUBBLE( 245, 245, 245 );   // AI 气泡 (浅灰)
static const wxColour C_INPUT_BG( 250, 250, 250 );    // 输入区
static const wxColour C_TEXT( 30, 30, 30 );            // 主文字 (深黑)
static const wxColour C_SUBTLE( 120, 120, 120 );      // 辅助文字
static const wxColour C_BORDER( 200, 200, 200 );       // 边框
static const wxColour C_ACCENT( 66, 133, 244 );        // 强调色 (蓝)
static const wxColour C_BUTTON( 230, 230, 230 );       // 按钮
static const wxColour C_BUTTON_HOVER( 210, 210, 210 );

// Forward declaration
class AI_CHAT_BUBBLE;

// ===== 辅助结构：存储聊天区状态（挂在 wxPanel 上用 ClientData）=====
struct ChatViewData
{
    wxScrolledWindow* view = nullptr;
    wxBoxSizer*       sizer = nullptr;
    AI_CHAT_BUBBLE*   lastBubble = nullptr;
};

// ===== 内部类：单个消息气泡 =====
class AI_CHAT_BUBBLE : public wxPanel
{
public:
    AI_CHAT_BUBBLE( wxWindow* aParent, const wxString& aRole, const wxString& aMsg )
        : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxFULL_REPAINT_ON_RESIZE ),
          m_role( aRole ), m_msg( aMsg )
    {
        SetBackgroundStyle( wxBG_STYLE_PAINT );
        Bind( wxEVT_PAINT, &AI_CHAT_BUBBLE::OnPaint, this );
        Bind( wxEVT_SIZE, &AI_CHAT_BUBBLE::OnSize, this );

        m_isUser = ( aRole == wxT( "You" ) );
        m_time = wxDateTime::Now().Format( wxT( "%H:%M" ) );
        SetMinSize( wxSize( -1, 80 ) );
    }

    void SetMessage( const wxString& aMsg )
    {
        m_msg = aMsg;
        RecalcHeight();
        Refresh();
        if( GetParent() && GetParent()->GetSizer() )
            GetParent()->GetSizer()->Layout();
    }

    wxString GetMessage() const { return m_msg; }
    wxString GetRole() const { return m_role; }

private:
    wxFont GetFont( int sz, bool bold = false )
    {
        return wxFont( sz, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL,
                       bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL );
    }

    int LineH( MDType t ) { return t==MDType::H1?18: t==MDType::H2?16: t==MDType::H3?14: 14; }
    int FontSz( MDType t ) { return t==MDType::H1?14: t==MDType::H2?13: t==MDType::H3?12: 10; }
    bool IsHead( MDType t ) { return t==MDType::H1||t==MDType::H2||t==MDType::H3; }
    int TopPad( MDType t ) { return IsHead(t)?12: 2; }

    int MaxW() const
    {
        int w = GetClientSize().x;
        return w<=0?300: wxMin(w-20-40, (int)(w*0.80));
    }

    static wxArrayString Wrap( wxDC& dc, const wxString& txt, int maxW )
    {
        wxArrayString r;
        if( txt.IsEmpty() ) { r.Add(wxEmptyString); return r; }
        int pos = 0;
        while( pos < (int)txt.length() )
        {
            int nl = txt.find('\n',pos);
            wxString ln;
            if( nl==wxNOT_FOUND ) { ln=txt.Mid(pos); pos=(int)txt.length(); }
            else { ln=txt.Mid(pos,nl-pos); pos=nl+1; }
            while( !ln.IsEmpty() )
            {
                int lo=1, hi=(int)ln.length(), best=1;
                while( lo<=hi )
                {
                    int mid=(lo+hi)/2, tw,th;
                    dc.GetTextExtent(ln.Left(mid),&tw,&th);
                    if( tw<=maxW ) { best=mid; lo=mid+1; } else { hi=mid-1; }
                }
                r.Add(ln.Left(best));
                ln = ln.Mid(best);
            }
        }
        if( r.IsEmpty() ) r.Add(wxEmptyString);
        return r;
    }

    void RecalcHeight()
    {
        wxClientDC dc(this);
        auto els = parseMarkdown(m_msg);
        int maxW = MaxW(), pad=10, h=0;
        for( auto& el: els )
        {
            h += TopPad(el.type);
            if( el.type==MDType::BLANK ) { h+=6; continue; }
            dc.SetFont(GetFont(FontSz(el.type),IsHead(el.type)));
            auto lines = Wrap(dc,el.text,maxW-pad*2);
            h += (int)lines.GetCount() * LineH(el.type);
        }
        int av=28, bh = wxMax(h+pad*2, av+8);
        SetMinSize(wxSize(-1, 8+bh+14+6));
    }

    void OnSize( wxSizeEvent& ) { RecalcHeight(); }

    void OnPaint( wxPaintEvent& )
    {
        wxAutoBufferedPaintDC dc(this);
        dc.Clear();
        int w = GetClientSize().x, av=28, mar=10, pad=10;
        int maxW = MaxW();
        wxColour bg = m_isUser?C_USER_BUBBLE:C_AI_BUBBLE;
        wxColour fg = C_TEXT;
        wxColour hd = m_isUser?C_TEXT:wxColour(30,30,30);
        int bx = m_isUser? w-mar-maxW: mar+av+8, by=8;

        // Avatar
        int ax=m_isUser?w-mar-av:mar, ay=8;
        wxColour avBg = m_isUser?C_ACCENT:wxColour(52,168,83);
        dc.SetBrush(wxBrush(avBg));
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.DrawCircle(ax+av/2,ay+av/2,av/2);
        dc.SetTextForeground(*wxWHITE);
        dc.SetFont(GetFont(10,true));
        wxString avTxt = m_isUser?wxT("You"):wxT("AI");
        int aw,ah; dc.GetTextExtent(avTxt,&aw,&ah);
        dc.DrawText(avTxt,ax+(av-aw)/2,ay+(av-ah)/2);

        // Bubble
        auto els = parseMarkdown(m_msg);
        int ch=0;
        for( auto& el: els )
        {
            ch+=TopPad(el.type);
            if( el.type==MDType::BLANK ) {ch+=6;continue;}
            dc.SetFont(GetFont(FontSz(el.type),IsHead(el.type)));
            auto lines = Wrap(dc,el.text,maxW-pad*2);
            ch+=(int)lines.GetCount()*LineH(el.type);
        }
        int bh=wxMax(ch+pad*2,av+8);
        dc.SetBrush(wxBrush(bg));
        dc.DrawRoundedRectangle(bx,by,maxW,bh,8);

        // Content
        int cy=by+pad;
        for( auto& el: els )
        {
            cy+=TopPad(el.type);
            if( el.type==MDType::BLANK ) {cy+=6;continue;}
            int ex=bx+pad, lh=LineH(el.type);
            wxColour lfg = IsHead(el.type)?hd:fg;
            if( el.type==MDType::BULLET )
            {
                int tw,th; dc.GetTextExtent(wxT("\u2022 "),&tw,&th);
                dc.SetTextForeground(lfg);
                dc.SetFont(GetFont(FontSz(el.type),IsHead(el.type)));
                dc.DrawText(wxT("\u2022 "),ex,cy); ex+=tw;
            }
            else if( el.type==MDType::NUMBER )
            {
                int tw,th; wxString ns=wxString::Format(wxT("%d. "),el.num);
                dc.GetTextExtent(ns,&tw,&th);
                dc.SetTextForeground(lfg);
                dc.SetFont(GetFont(FontSz(el.type),IsHead(el.type)));
                dc.DrawText(ns,ex,cy); ex+=tw;
            }
            auto lines = Wrap(dc,el.text,maxW-pad*2-(ex-bx-pad));
            for( auto& ln: lines )
            {
                dc.SetTextForeground(lfg);
                dc.SetFont(GetFont(FontSz(el.type),IsHead(el.type)));
                dc.DrawText(ln,ex,cy);
                cy+=lh;
            }
        }

        // Time
        dc.SetTextForeground(wxColour(150,150,150));
        dc.SetFont(GetFont(8));
        int tw,th; dc.GetTextExtent(m_time,&tw,&th);
        dc.DrawText(m_time, m_isUser?w-mar-tw:mar+av+8, by+bh+2);
    }

    wxString m_role, m_msg, m_time;
    bool     m_isUser;
};

AI_CHAT_PANEL::AI_CHAT_PANEL( wxWindow* aParent, AI_TOOL_EXECUTOR* aTools )
    : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxSize(380,550) ),
      m_tools(aTools), m_busy(false), m_worker(nullptr)
{
    m_settings = ai_settings_load();
    m_llm.setSettings( m_settings );
    SetBackgroundColour( C_BG );
    initUI();
}

AI_CHAT_PANEL::~AI_CHAT_PANEL()
{ if(m_worker&&m_worker->joinable()){m_worker->detach();delete m_worker;} }

void AI_CHAT_PANEL::initUI()
{
    auto* ms = new wxBoxSizer( wxVERTICAL );

    // === 顶栏 ===
    m_header = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxSize(-1,44) );
    m_header->SetBackgroundColour( C_HEADER );
    auto* hs = new wxBoxSizer( wxHORIZONTAL );

    m_titleLabel = new wxStaticText( m_header, wxID_ANY, _( "AI 助手" ) );
    m_titleLabel->SetForegroundColour( C_TEXT );
    m_titleLabel->SetFont( m_titleLabel->GetFont().Bold().Scaled(1.1) );
    hs->Add( m_titleLabel, 0, wxALIGN_CENTER_VERTICAL|wxLEFT, 12 );

    hs->AddStretchSpacer();

    m_templateBtn = new wxButton( m_header, wxID_ANY, _( "模板" ), wxDefaultPosition, wxSize(50,26) );
    m_templateBtn->SetBackgroundColour( C_BUTTON );
    m_templateBtn->SetForegroundColour( C_TEXT );
    m_templateBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onTemplateBtn, this );
    hs->Add( m_templateBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 4 );

    m_settingsBtn = new wxButton( m_header, wxID_ANY, _( "设置" ), wxDefaultPosition, wxSize(50,26) );
    m_settingsBtn->SetBackgroundColour( C_BUTTON );
    m_settingsBtn->SetForegroundColour( C_TEXT );
    m_settingsBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onSettingsBtn, this );
    hs->Add( m_settingsBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 4 );

    m_clearBtn = new wxButton( m_header, wxID_ANY, _( "清空" ), wxDefaultPosition, wxSize(50,26) );
    m_clearBtn->SetBackgroundColour( C_BUTTON );
    m_clearBtn->SetForegroundColour( C_TEXT );
    m_clearBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onClearBtn, this );
    hs->Add( m_clearBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 8 );

    m_header->SetSizer( hs );
    ms->Add( m_header, 0, wxEXPAND );

    // === 对话区 ===
    m_chat = new wxRichTextCtrl( this, wxID_ANY, wxEmptyString,
            wxDefaultPosition, wxDefaultSize,
            wxRE_MULTILINE|wxRE_READONLY|wxBORDER_NONE );
    m_chat->Hide();  // 不使用 RichTextCtrl，改用自定义气泡

    // 创建新的滚动窗口作为真正的聊天区
    ChatViewData* cvd = new ChatViewData();
    cvd->view = new wxScrolledWindow( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxVSCROLL | wxFULL_REPAINT_ON_RESIZE );
    cvd->view->SetBackgroundColour( C_BG );
    cvd->sizer = new wxBoxSizer( wxVERTICAL );
    cvd->view->SetSizer( cvd->sizer );
    cvd->view->SetScrollRate( 0, 5 );
    cvd->lastBubble = nullptr;
    this->SetClientData( cvd );  // 把数据挂在自己身上
    ms->Add( cvd->view, 1, wxEXPAND );

    // === 状态栏 ===
    m_statusLabel = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_statusLabel->SetForegroundColour( C_SUBTLE );
    m_statusLabel->SetFont( wxFont(8,wxFONTFAMILY_DEFAULT,wxFONTSTYLE_NORMAL,wxFONTWEIGHT_NORMAL) );
    ms->Add( m_statusLabel, 0, wxEXPAND|wxLEFT|wxRIGHT, 12 );

    // === 输入区 ===
    auto* inputPanel = new wxPanel( this );
    inputPanel->SetBackgroundColour( C_INPUT_BG );
    auto* is = new wxBoxSizer( wxHORIZONTAL );

    m_uploadBtn = new wxButton( inputPanel, wxID_ANY, _( "+" ), wxDefaultPosition, wxSize(32,32) );
    m_uploadBtn->SetToolTip( _( "上传图片" ) );
    m_uploadBtn->SetBackgroundColour( C_BUTTON );
    m_uploadBtn->SetForegroundColour( C_TEXT );
    m_uploadBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onUploadBtn, this );
    is->Add( m_uploadBtn, 0, wxALIGN_CENTER_VERTICAL|wxLEFT, 8 );

    m_input = new wxTextCtrl( inputPanel, wxID_ANY, wxEmptyString,
            wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER|wxBORDER_NONE );
    m_input->SetHint( _( "输入问题..." ) );
    m_input->SetBackgroundColour( C_INPUT_BG );
    m_input->SetForegroundColour( C_TEXT );
    m_input->SetFont( wxFont(10,wxFONTFAMILY_DEFAULT,wxFONTSTYLE_NORMAL,wxFONTWEIGHT_NORMAL) );
    is->Add( m_input, 1, wxALIGN_CENTER_VERTICAL|wxLEFT|wxRIGHT, 8 );

    m_sendBtn = new wxButton( inputPanel, wxID_ANY, _( "发送" ), wxDefaultPosition, wxSize(56,32) );
    m_sendBtn->SetBackgroundColour( C_ACCENT );
    m_sendBtn->SetForegroundColour( *wxWHITE );
    is->Add( m_sendBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 8 );

    inputPanel->SetSizer( is );
    ms->Add( inputPanel, 0, wxEXPAND );

    SetSizer( ms );

    // Events
    m_sendBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onSend, this );
    m_input->Bind( wxEVT_TEXT_ENTER, &AI_CHAT_PANEL::onEnter, this );
    m_timer.SetOwner( this );
    Bind( wxEVT_TIMER, &AI_CHAT_PANEL::onTimer, this );
    Bind( AI_CHAT_DONE, &AI_CHAT_PANEL::onDone, this );

    showWelcome();
}

void AI_CHAT_PANEL::showWelcome()
{
    wxString w;
    w += _( "欢迎使用 KiCad AI 助手\n\n" );
    w += _( "• 输入问题获取设计建议\n" );
    w += _( "• 点击 + 上传图片识别\n" );
    w += _( "• 点击「模板」选择评审方案\n" );
    w += _( "• 点击「设置」配置 API\n\n" );
    w += _( "专业原理图 & PCB 评审，助您高效设计。" );
    addBubble( wxT("AI"), w );
}

void AI_CHAT_PANEL::addBubble( const wxString& aRole, const wxString& aMsg )
{
    ChatViewData* cvd = static_cast<ChatViewData*>( this->GetClientData() );
    if( !cvd || !cvd->view ) return;

    AI_CHAT_BUBBLE* bubble = new AI_CHAT_BUBBLE( cvd->view, aRole, aMsg );
    cvd->sizer->Add( bubble, 0, wxEXPAND | wxLEFT | wxRIGHT, 8 );
    cvd->sizer->Layout();
    cvd->view->FitInside();
    cvd->lastBubble = bubble;

    // Scroll to bottom
    int vy = cvd->sizer->GetMinSize().y;
    cvd->view->Scroll( 0, vy );
}

void AI_CHAT_PANEL::appendMsg( const wxString& r, const wxString& m )
{ addBubble(r,m); }

void AI_CHAT_PANEL::setTitle( const wxString& t )
{ m_title=t; if(m_titleLabel) m_titleLabel->SetLabel(t); }

void AI_CHAT_PANEL::hideHeader()
{ if(m_header){ m_header->Hide(); Layout(); } }

void AI_CHAT_PANEL::showStatus( const wxString& aText )
{ if(m_statusLabel) m_statusLabel->SetLabel(aText); }

void AI_CHAT_PANEL::setSettings( const AI_SETTINGS& s ) { m_settings=s; m_llm.setSettings(s); }

void AI_CHAT_PANEL::setThinking( bool b )
{
    m_sendBtn->Enable(!b);
    m_input->Enable(!b);
    m_busy=b;
    m_statusLabel->SetLabel( b ? _( "AI 正在思考..." ) : wxEmptyString );
}

void AI_CHAT_PANEL::onTemplateBtn(wxCommandEvent&)
{
    auto groups = get_review_templates();
    wxArrayString items; std::vector<wxString> names;
    for(auto& g:groups) for(auto& t:g.templates) {
        items.Add(g.label+wxT(" / ")+t.name); names.push_back(t.name); }
    wxMultiChoiceDialog dlg(this,_("选择评审模板"),_("评审模板"),items);
    if(dlg.ShowModal()!=wxID_OK) return;
    wxString sel; for(int i:dlg.GetSelections()) sel+=find_template_prompt(names[i])+wxT("\n");
    if(!sel.IsEmpty()){ m_sysCtx=sel; addBubble(wxT("AI"),_( "评审模板已加载。")); }
}

void AI_CHAT_PANEL::onSettingsBtn(wxCommandEvent&)
{
    if(ai_settings_show_dialog(this,m_settings)){ m_llm.setSettings(m_settings); addBubble(wxT("AI"),_( "设置已更新。")); }
    if(onSettings) onSettings();
}

void AI_CHAT_PANEL::clearAll()
{
    // Stop any ongoing streaming
    if( m_busy )
    {
        m_timer.Stop();
        m_busy = false;
        setThinking( false );
    }

    // Clear all bubbles from sizer
    ChatViewData* cvd = static_cast<ChatViewData*>( this->GetClientData() );
    if( cvd && cvd->sizer )
    {
        cvd->sizer->Clear( true );  // delete windows
        cvd->sizer->Layout();
        if( cvd->view ) cvd->view->FitInside();
        cvd->lastBubble = nullptr;
    }

    // Reset LLM: create fresh client to fully clear history + system prompt
    m_llm = AI_API_CLIENT();
    m_llm.setSettings( m_settings );

    // Clear all state
    m_sysCtx.Clear();
    m_images.clear();
    m_partial.Clear();
    m_pending.Clear();

    showWelcome();
}

void AI_CHAT_PANEL::onClearBtn(wxCommandEvent&)
{
    clearAll();
    if(onClear) onClear();
}

void AI_CHAT_PANEL::onUploadBtn(wxCommandEvent&)
{
    wxFileDialog dlg( this, _( "选择图片" ), wxEmptyString, wxEmptyString,
            _( "图片|*.jpg;*.jpeg;*.png;*.webp" ), wxFD_OPEN|wxFD_FILE_MUST_EXIST|wxFD_MULTIPLE );
    if( dlg.ShowModal() != wxID_OK ) return;
    wxArrayString paths; dlg.GetPaths( paths );
    for( auto& p : paths )
    {
        wxString b64 = AI_IMAGE::imageToBase64DataUrl( p );
        if( !b64.IsEmpty() )
        {
            m_images.push_back( b64 );
            addBubble( wxT("You"), _( "[上传图片: ") + wxFileName(p).GetFullName() + wxT("]") );
        }
    }
    if(onUpload) onUpload();
}

wxString AI_CHAT_PANEL::buildPrompt() const
{
    wxString p = m_sysCtx;
    if(m_getCtx) p += wxT("\n## 当前上下文\n") + m_getCtx();
    if(m_tools && !m_tools->tools().empty())
        p += wxT("\n## 可用工具\n") + m_tools->toolListForPrompt();
    return p;
}

void AI_CHAT_PANEL::onSend(wxCommandEvent&)
{
    if(m_busy) return;
    wxString input = m_input->GetValue().Strip(wxString::both);
    if( input.IsEmpty() && m_images.empty() ) return;
    if( input.IsEmpty() ) input = _( "请描述这张图片" );

    m_input->Clear();

    // Preprocessing hook: parent handles local commands
    if( onPreProcess && onPreProcess( input ) )
        return;

    addBubble( wxT("You"), input );

    std::vector<wxString> imgs = std::move(m_images);
    m_images.clear();

    if(!m_llm.isConfigured()){ addBubble(wxT("AI"),_( "请先在「设置」中配置 API。")); return; }
    sendToLlm( input, imgs );
}

void AI_CHAT_PANEL::onEnter(wxCommandEvent& aEvent) { onSend(aEvent); }

void AI_CHAT_PANEL::sendToLlm( const wxString& aInput, const std::vector<wxString>& aImages )
{
    setThinking(true);
    m_pending=aInput; m_partial.Clear();

    // Set system prompt with context
    wxString sp = buildPrompt();
    m_llm.setSystemPrompt( sp );

    bool hasImages = !aImages.empty();

    // For images, use blocking call (no streaming)
    if( hasImages )
    {
        addBubble( wxT("AI"), wxT("...") );

        wxString ep = m_settings.endpoint;
        wxString ak = m_settings.apiKey;
        wxString model = m_settings.model;
        std::vector<wxString> imgs = aImages;
        wxString input = aInput;
        AI_API_CLIENT* llm = &m_llm;
        wxWindow* h = this;

        m_worker = new std::thread( [ep, ak, model, imgs, input, llm, h, sp]()
        {
            // Build multimodal request manually
            AI_SETTINGS s; s.endpoint=ep; s.apiKey=ak; s.model=model;
            bool isAnthropic = ep.Lower().Contains( wxT("api.anthropic.com") );

            nlohmann::json req;
            req["model"] = model.ToStdString();
            req["max_tokens"] = 3000;

            nlohmann::json content = nlohmann::json::array();
            for( auto& img : imgs )
            {
                if( isAnthropic )
                {
                    wxString raw = img.AfterFirst(',');
                    wxString media = img.BeforeFirst(',').Contains(wxT("png")) ? wxT("image/png") : wxT("image/jpeg");
                    content.push_back( {{"type","image"},{"source",{{"type","base64"},{"media_type",media.ToStdString()},{"data",raw.ToStdString()}}}} );
                }
                else
                {
                    content.push_back( {{"type","image_url"},{"image_url",{{"url",img.ToStdString()}}}} );
                }
            }
            content.push_back( {{"type","text"},{"text",input.ToStdString()}} );

            if( isAnthropic )
                req["messages"] = { {{"role","user"},{"content",content}} };
            else
                req["messages"] = { {{"role","system"},{"content",sp.ToStdString()}}, {{"role","user"},{"content",content}} };

            wxString body = wxString::FromUTF8(req.dump());

            KICAD_CURL_EASY curl;
            curl.SetURL( ep.ToStdString() );
            curl.SetHeader( "Content-Type", "application/json" );
            if( isAnthropic )
            {
                curl.SetHeader( "x-api-key", ak.ToStdString() );
                curl.SetHeader( "anthropic-version", "2023-06-01" );
            }
            else
            {
                curl.SetHeader( "Authorization", "Bearer " + ak.ToStdString() );
            }
            curl.SetPostFields( body.ToStdString() );
            curl.SetTimeout( 180 );

            wxString r;
            int cr = curl.Perform();

            aiLog( wxString::Format( wxT("[IMG] result=%d http=%d buf=%zu"),
                    cr, curl.GetResponseStatusCode(), curl.GetBuffer().size() ) );

            if( cr == 0 && curl.GetResponseStatusCode() == 200 )
            {
                try
                {
                    auto resp = nlohmann::json::parse( curl.GetBuffer() );
                    if( isAnthropic && resp.contains("content") && resp["content"].is_array() )
                    {
                        for( auto& b : resp["content"] )
                            if( b.contains("text") ) { r = wxString::FromUTF8(b["text"].get<std::string>()); break; }
                    }
                    else if( resp.contains("choices") )
                    {
                        r = wxString::FromUTF8(resp["choices"][0]["message"]["content"].get<std::string>());
                    }
                }
                catch( const std::exception& e ) { r = wxString::Format(wxT("Parse error: %s"), wxString(e.what())); }
            }
            else if( cr != 0 )
            {
                r = wxT("CURL错误: ") + wxString::FromUTF8(curl.GetErrorText(cr));
            }
            else
            {
                r = wxString::Format( wxT("HTTP %d\n%s"), curl.GetResponseStatusCode(),
                                      wxString::FromUTF8(curl.GetBuffer()).Left(300) );
            }

            auto* ev = new wxThreadEvent(AI_CHAT_DONE);
            ev->SetString(r);
            wxQueueEvent(h, ev);
        } );
        return;
    }

    // Text-only: use streaming via AI_API_CLIENT
    // Create empty AI bubble for streaming
    addBubble( wxT( "AI" ), wxEmptyString );
    m_timer.Start( 60 );

    AI_API_CLIENT* llm = &m_llm;
    std::mutex& mx = m_mutex;
    wxWindow* h = this;

    m_worker = new std::thread( [llm, aInput, &mx, pr_ptr=&m_partial, h]()
    {
        llm->callStreaming( aInput,
            // chunk callback - called from worker thread
            [pr_ptr, &mx]( const wxString& chunk )
            {
                std::lock_guard<std::mutex> lk(mx);
                *pr_ptr += chunk;
            },
            // done callback - post event to UI thread
            [h]( const wxString& full )
            {
                auto* ev = new wxThreadEvent(AI_CHAT_DONE);
                ev->SetString(full);
                wxQueueEvent(h, ev);
            }
        );
    } );
}

void AI_CHAT_PANEL::onTimer(wxTimerEvent&)
{
    wxString n;
    {
        std::lock_guard<std::mutex> lk( m_mutex );
        if( m_partial.IsEmpty() ) return;
        n = m_partial;
        m_partial.Clear();
    }

    ChatViewData* cvd = static_cast<ChatViewData*>( this->GetClientData() );
    if( cvd && cvd->lastBubble && cvd->lastBubble->GetRole() == wxT( "AI" ) )
    {
        wxString cur = cvd->lastBubble->GetMessage();
        cvd->lastBubble->SetMessage( cur + n );
        cvd->sizer->Layout();
        cvd->view->FitInside();
        int vy = cvd->sizer->GetMinSize().y;
        cvd->view->Scroll( 0, vy );
    }
}

void AI_CHAT_PANEL::onDone(wxThreadEvent& e)
{
    m_timer.Stop(); setThinking(false);
    wxString f = e.GetString();

    ChatViewData* cvd = static_cast<ChatViewData*>( this->GetClientData() );

    // Append remaining partial text
    {
        std::lock_guard<std::mutex> lk( m_mutex );
        if( !m_partial.IsEmpty() )
        {
            if( cvd && cvd->lastBubble && cvd->lastBubble->GetRole() == wxT( "AI" ) )
            {
                wxString cur = cvd->lastBubble->GetMessage();
                cvd->lastBubble->SetMessage( cur + m_partial );
            }
            f += m_partial;
            m_partial.Clear();
        }
    }

    if( f.IsEmpty() || f.StartsWith( wxT( "HTTP" ) ) || f.StartsWith( wxT( "CURL" ) ) )
    {
        wxString err = f;
        if( f.IsEmpty() && !m_llm.lastError().IsEmpty() )
            err = m_llm.lastError();
        // If last bubble is empty AI bubble, fill with error
        if( cvd && cvd->lastBubble && cvd->lastBubble->GetRole() == wxT( "AI" )
            && cvd->lastBubble->GetMessage().IsEmpty() )
            cvd->lastBubble->SetMessage( err.IsEmpty() ? _( "无响应。" ) : err );
        else if( err.IsEmpty() )
            addBubble( wxT( "AI" ), _( "无响应。" ) );
        else
            addBubble( wxT( "AI" ), err );
    }
    else
    {
        m_llm.addAssistantMessage( f );
    }

    if( cvd && cvd->sizer )
    {
        cvd->sizer->Layout();
        if( cvd->view ) cvd->view->FitInside();
        int vy = cvd->sizer->GetMinSize().y;
        if( cvd->view ) cvd->view->Scroll( 0, vy );
    }

    if( m_worker ) { if( m_worker->joinable() ) m_worker->join(); delete m_worker; m_worker = nullptr; }
}
