/* KiCad AI - 现代化聊天面板 */
#include "ai_chat_panel.h"
#include "ai_image_utils.h"
#include "ai_review_templates.h"
#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/filedlg.h>
#include <wx/font.h>
#include <wx/gdicmn.h>
#include <wx/richtext/richtextctrl.h>
#include <wx/scrolwin.h>
#include <wx/clipbrd.h>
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

// ===== 现代配色方案 =====
static const wxColour C_BG( 248, 250, 252 );           // #F8FAFC 背景
static const wxColour C_HEADER( 255, 255, 255 );        // #FFFFFF 顶栏
static const wxColour C_HEADER_SHADOW( 226, 232, 240 ); // #E2E8F0 顶栏分隔
static const wxColour C_USER_BUBBLE( 79, 70, 229 );     // #4F46E5 用户气泡靛蓝
static const wxColour C_USER_BUBBLE_HOVER( 67, 56, 202 ); // #4338CA 悬停
static const wxColour C_AI_BUBBLE( 255, 255, 255 );     // #FFFFFF AI气泡
static const wxColour C_AI_BUBBLE_BORDER( 226, 232, 240 ); // #E2E8F0 AI气泡边框
static const wxColour C_TEXT( 30, 41, 59 );             // #1E293B 主文字
static const wxColour C_TEXT_SUBTLE( 100, 116, 139 );   // #64748B 辅助文字
static const wxColour C_TEXT_MUTED( 148, 163, 184 );    // #94A3B8 弱化文字
static const wxColour C_TEXT_WHITE( 255, 255, 255 );    // #FFFFFF 白色文字
static const wxColour C_BORDER( 226, 232, 240 );        // #E2E8F0 边框
static const wxColour C_ACCENT( 79, 70, 229 );          // #4F46E5 强调色
static const wxColour C_ACCENT_HOVER( 67, 56, 202 );    // #4338CA 悬停
static const wxColour C_BUTTON( 241, 245, 249 );        // #F1F5F9 次按钮
static const wxColour C_BUTTON_HOVER( 226, 232, 240 );  // #E2E8F0 次按钮悬停
static const wxColour C_AVATAR_AI( 99, 102, 241 );      // #6366F1 AI头像
static const wxColour C_AVATAR_USER( 59, 130, 246 );    // #3B82F6 用户头像
static const wxColour C_TIME( 148, 163, 184 );          // #94A3B8 时间戳
static const wxColour C_ERROR( 239, 68, 68 );           // #EF4444 错误
static const wxColour C_SUCCESS( 16, 185, 129 );        // #10B981 成功

// 阴影模拟色（无alpha通道的安全方案）
static const wxColour C_SHADOW_LIGHT( 241, 245, 249 );  // 浅阴影
static const wxColour C_SHADOW_USER( 199, 196, 234 );   // 用户气泡阴影

// Forward declaration
class AI_CHAT_BUBBLE;


static void scrollConversationByWheel( wxScrolledWindow* aView, const wxMouseEvent& aEvent )
{
    if( !aView || aEvent.GetWheelRotation() == 0 )
        return;

    int viewX, viewY;
    int unitX, unitY;
    aView->GetViewStart( &viewX, &viewY );
    aView->GetScrollPixelsPerUnit( &unitX, &unitY );
    unitX = wxMax( 1, unitX );
    unitY = wxMax( 1, unitY );

    const int delta = wxMax( 1, aEvent.GetWheelDelta() );
    int steps = aEvent.GetWheelRotation() / delta;
    if( steps == 0 )
        steps = aEvent.GetWheelRotation() > 0 ? 1 : -1;

    const int units = steps * wxMax( 1, aEvent.GetLinesPerAction() );
    const wxSize virtualSize = aView->GetVirtualSize();
    const wxSize clientSize = aView->GetClientSize();

    if( aEvent.GetWheelAxis() == wxMOUSE_WHEEL_HORIZONTAL )
    {
        const int maxX = wxMax( 0, ( virtualSize.x - clientSize.x + unitX - 1 ) / unitX );
        aView->Scroll( std::clamp( viewX - units, 0, maxX ), viewY );
    }
    else
    {
        const int maxY = wxMax( 0, ( virtualSize.y - clientSize.y + unitY - 1 ) / unitY );
        aView->Scroll( viewX, std::clamp( viewY - units, 0, maxY ) );
    }
}


// ===== 内部类：单个消息气泡 =====
class AI_CHAT_BUBBLE : public wxPanel
{
public:
    AI_CHAT_BUBBLE( wxWindow* aParent, const wxString& aRole, const wxString& aMsg,
                    const std::vector<wxBitmap>& aImages = {} )
        : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxFULL_REPAINT_ON_RESIZE ),
          m_role( aRole ), m_msg( aMsg ), m_highlightFrames( 4 ), m_images( aImages )
    {
        SetBackgroundStyle( wxBG_STYLE_PAINT );
        Bind( wxEVT_PAINT, &AI_CHAT_BUBBLE::OnPaint, this );
        Bind( wxEVT_SIZE, &AI_CHAT_BUBBLE::OnSize, this );
        Bind( wxEVT_MOUSEWHEEL, [this]( wxMouseEvent& event )
        {
            scrollConversationByWheel( wxDynamicCast( GetParent(), wxScrolledWindow ), event );
        } );

        m_isUser = ( aRole == wxT( "You" ) );
        m_time = wxDateTime::Now().Format( wxT( "%H:%M" ) );

        m_text = new wxRichTextCtrl( this, wxID_ANY, wxEmptyString,
                                     wxDefaultPosition, wxDefaultSize,
                                     wxRE_READONLY | wxBORDER_NONE | wxTE_NO_VSCROLL );
        m_text->ShowScrollbars( wxSHOW_SB_NEVER, wxSHOW_SB_NEVER );
        m_text->SetMargins( 0, 0 );
        m_text->SetBackgroundColour( m_isUser ? C_USER_BUBBLE : C_AI_BUBBLE );
        m_text->SetFont( wxFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
        m_text->SetForegroundColour( m_isUser ? C_TEXT_WHITE : C_TEXT );
        m_text->Bind( wxEVT_RIGHT_DOWN, &AI_CHAT_BUBBLE::OnRightClick, this );
        m_text->Bind( wxEVT_MOUSEWHEEL, [this]( wxMouseEvent& event )
        {
            // Use exactly the same scroll path as the outer conversation and consume the event
            // here so wxRichTextCtrl never changes its own viewport.
            scrollConversationByWheel( wxDynamicCast( GetParent(), wxScrolledWindow ), event );
            m_text->ShowPosition( 0 );
            m_text->SetScrollPos( wxVERTICAL, 0, false );
        } );

        ApplyContent( m_msg );
        RecalcHeight();
    }

    void SetMessage( const wxString& aMsg )
    {
        SetMessageNoLayout( aMsg );
        if( GetParent() && GetParent()->GetSizer() )
            GetParent()->GetSizer()->Layout();
    }

    void SetMessageNoLayout( const wxString& aMsg )
    {
        m_msg = aMsg;
        ApplyContent( aMsg );
        RecalcHeight();
        Refresh();
    }

    wxString GetMessage() const { return m_msg; }
    wxString GetRole() const { return m_role; }

private:
    void ApplyContent( const wxString& aText )
    {
        m_text->Freeze();
        m_text->Clear();
        if( aText.IsEmpty() )
        {
            m_text->Thaw();
            return;
        }

        wxFont baseFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
        wxFont boldFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD );
        wxFont h1Font( 14, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD );
        wxFont h2Font( 12, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD );
        wxFont h3Font( 11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD );
        wxFont codeFont( 9, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
        wxColour fg = m_isUser ? C_TEXT_WHITE : C_TEXT;
        wxColour muted = m_isUser ? wxColour( 220, 220, 230 ) : C_TEXT_SUBTLE;

        auto writeInline = [&]( const wxString& text, const wxFont& normalFont,
                                const wxFont& emphasisFont )
        {
            wxString run;
            bool emphasized = false;

            auto flush = [&]()
            {
                if( run.IsEmpty() )
                    return;

                m_text->SetDefaultStyle( wxTextAttr( fg, wxNullColour,
                                                      emphasized ? emphasisFont : normalFont ) );
                m_text->WriteText( run );
                run.Clear();
            };

            for( size_t i = 0; i < text.length(); )
            {
                if( i + 1 < text.length() && text[i] == '*' && text[i + 1] == '*' )
                {
                    flush();
                    emphasized = !emphasized;
                    i += 2;
                }
                else if( text[i] == '*' && text.find( '*', i + 1 ) != wxString::npos )
                {
                    flush();
                    emphasized = !emphasized;
                    ++i;
                }
                else
                {
                    run += text[i++];
                }
            }

            flush();
        };

        wxStringTokenizer tok( aText, wxT( "\n" ), wxTOKEN_RET_EMPTY );
        bool inCode = false;
        wxString codeBuf;
        bool hasOutput = false;
        bool pendingBlank = false;

        auto beginLine = [&]()
        {
            if( hasOutput )
                m_text->Newline();
            if( pendingBlank )
                m_text->Newline();
            pendingBlank = false;
            hasOutput = true;
        };

        auto flushCode = [&]()
        {
            codeBuf.Trim( true ).Trim( false );
            if( codeBuf.IsEmpty() )
                return;

            beginLine();
            m_text->SetDefaultStyle(
                    wxTextAttr( muted, wxColour( 30, 30, 35 ), codeFont ) );
            m_text->WriteText( codeBuf );
            codeBuf.Clear();
        };

        while( tok.HasMoreTokens() )
        {
            wxString line = tok.GetNextToken();

            if( line.StartsWith( wxT( "```" ) ) )
            {
                if( inCode )
                {
                    flushCode();
                    inCode = false;
                }
                else { inCode = true; }
                continue;
            }

            if( inCode ) { codeBuf += line + wxT( "\n" ); continue; }

            wxString stripped = line.Strip( wxString::both );
            if( stripped.IsEmpty() )
            {
                pendingBlank = hasOutput;
                continue;
            }

            size_t headingLevel = 0;
            while( headingLevel < stripped.length() && headingLevel < 4
                   && stripped[headingLevel] == '#' )
                ++headingLevel;

            bool isHeading = headingLevel > 0
                             && ( headingLevel >= 2
                                  || ( headingLevel < stripped.length()
                                       && wxIsspace( stripped[headingLevel] ) ) );

            if( isHeading )
            {
                wxString title = stripped.Mid( headingLevel ).Strip( wxString::both );
                beginLine();
                const wxFont& titleFont = headingLevel == 1 ? h1Font
                                              : headingLevel == 2 ? h2Font : h3Font;
                writeInline( title, titleFont, titleFont );
            }
            else if( stripped.StartsWith( wxT( "**" ) )
                     && stripped.EndsWith( wxT( "**" ) ) && stripped.length() > 4 )
            {
                beginLine();
                wxString title = stripped.Mid( 2, stripped.length() - 4 );
                writeInline( title, h3Font, h3Font );
            }
            else if( stripped.StartsWith( wxT( "- " ) )
                     || stripped.StartsWith( wxT( "* " ) ) )
            {
                beginLine();
                m_text->SetDefaultStyle( wxTextAttr( fg, wxNullColour, baseFont ) );
                m_text->WriteText( wxT( "• " ) );
                writeInline( stripped.Mid( 2 ), baseFont, boldFont );
            }
            else
            {
                beginLine();
                writeInline( stripped, baseFont, boldFont );
            }
        }

        if( inCode )
            flushCode();

        m_text->SetInsertionPoint( 0 );
        m_text->ShowPosition( 0 );
        m_text->SetScrollPos( wxVERTICAL, 0, false );
        m_text->Thaw();
    }

    void OnRightClick( wxMouseEvent& )
    {
        wxMenu menu;
        menu.Append( 1, _( "复制全部" ) );
        menu.Bind( wxEVT_MENU, [this]( wxCommandEvent& )
        {
            if( wxTheClipboard->Open() )
            {
                wxTheClipboard->SetData( new wxTextDataObject( m_msg ) );
                wxTheClipboard->Close();
            }
        }, 1 );
        PopupMenu( &menu );
    }

    void RecalcHeight()
    {
        if( m_inRecalc || !m_text )
            return;

        m_inRecalc = true;
        int av = 36, hPad = 14, vPad = 8, mar = 12;
        int w = GetClientSize().x;
        if( w <= 0 ) w = 400;
        int maxW = wxMax( 120, wxMin( w - 20 - 40, (int)( w * 0.80 ) ) );
        int textW = wxMax( 80, maxW - hPad * 2 );
        int bx = m_isUser ? w - mar - maxW : mar + av + 12;
        int by = 12;

        int imgH = 0;
        for( const auto& bmp : m_images )
        {
            if( !bmp.IsOk() ) continue;
            int ih = bmp.GetHeight();
            if( bmp.GetWidth() > textW && bmp.GetWidth() > 0 )
                ih = ih * textW / bmp.GetWidth();
            imgH += ih + 6;
        }

        int textX = bx + hPad;
        int textY = by + vPad + imgH;

        // GetBestSize() is a control recommendation and does not include the full wrapped
        // document. Force the rich-text buffer to lay out at the actual content width, then
        // use its cached document height so the bubble grows naturally with every line.
        m_text->SetSize( textX, textY, textW, wxMax( 1, m_textHeight ) );
        m_text->Invalidate();
        m_text->LayoutContent( false );
        int textBestH = wxMax( 18, m_text->GetBuffer().GetCachedSize().y + 2 );
        m_textHeight = textBestH;

        int bh = wxMax( imgH + textBestH + vPad * 2, av );
        m_bubbleHeight = bh;
        m_text->SetSize( textX, textY, textW, textBestH );
        m_text->ShowPosition( 0 );
        m_text->SetScrollPos( wxVERTICAL, 0, false );

        wxClientDC dc( this );
        dc.SetFont( wxFont( 8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
        int tw, th;
        dc.GetTextExtent( m_time, &tw, &th );
        int timeH = 4 + th + 4;

        int totalH = 12 + bh + timeH;
        m_lastTotalHeight = totalH;
        SetMinSize( wxSize( -1, totalH ) );
        SetSize( GetSize().x, totalH );
        m_inRecalc = false;
    }

    void OnSize( wxSizeEvent& evt )
    {
        int previousHeight = m_lastTotalHeight;
        RecalcHeight();

        if( previousHeight != m_lastTotalHeight && !m_layoutPending && GetParent() )
        {
            m_layoutPending = true;
            wxWeakRef<AI_CHAT_BUBBLE> self( this );
            GetParent()->CallAfter( [self]()
            {
                AI_CHAT_BUBBLE* bubble = self.get();
                if( !bubble )
                    return;

                bubble->m_layoutPending = false;
                wxWindow* parent = bubble->GetParent();
                if( parent && parent->GetSizer() )
                    parent->GetSizer()->Layout();

                if( wxScrolledWindow* view = wxDynamicCast( parent, wxScrolledWindow ) )
                    view->FitInside();
            } );
        }

        evt.Skip();
    }

    void OnPaint( wxPaintEvent& )
    {
        wxAutoBufferedPaintDC dc( this );
        dc.Clear();
        int w = GetClientSize().x, av = 36, mar = 12, hPad = 14, vPad = 8;
        if( w <= 0 ) return;
        int maxW = wxMax( 120, wxMin( w - 20 - 40, (int)( w * 0.80 ) ) );
        int bx = m_isUser ? w - mar - maxW : mar + av + 12, by = 12;

        int ax = m_isUser ? w - mar - av : mar, ay = 12;
        {
            wxGraphicsContext* gc = wxGraphicsContext::Create( dc );
            if( gc )
            {
                gc->SetAntialiasMode( wxANTIALIAS_DEFAULT );
                wxColour avBg = m_isUser ? C_AVATAR_USER : C_AVATAR_AI;
                gc->SetBrush( gc->CreateBrush( wxBrush( avBg ) ) );
                gc->SetPen( gc->CreatePen( wxPen( C_BG, 2 ) ) );
                gc->DrawEllipse( ax, ay, av, av );
                int cx = ax + av / 2, cy = ay + av / 2;
                gc->SetPen( gc->CreatePen( wxPen( C_TEXT_WHITE, 2 ) ) );
                gc->SetBrush( gc->CreateBrush( wxBrush( *wxTRANSPARENT_BRUSH ) ) );
                if( m_isUser )
                {
                    gc->SetPen( *wxTRANSPARENT_PEN );
                    gc->SetBrush( gc->CreateBrush( wxBrush( C_TEXT_WHITE ) ) );
                    gc->DrawEllipse( cx - 7, cy - 9, 14, 14 );
                    gc->DrawEllipse( cx - 9, cy + 3, 18, 16 );
                }
                else
                {
                    gc->SetPen( *wxTRANSPARENT_PEN );
                    gc->SetBrush( gc->CreateBrush( wxBrush( C_TEXT_WHITE ) ) );
                    wxGraphicsPath starPath = gc->CreatePath();
                    starPath.MoveToPoint( cx, cy - 14 );
                    starPath.AddLineToPoint( cx - 5, cy - 4 );
                    starPath.AddLineToPoint( cx - 14, cy );
                    starPath.AddLineToPoint( cx - 5, cy + 4 );
                    starPath.AddLineToPoint( cx, cy + 14 );
                    starPath.AddLineToPoint( cx + 5, cy + 4 );
                    starPath.AddLineToPoint( cx + 14, cy );
                    starPath.AddLineToPoint( cx + 5, cy - 4 );
                    starPath.CloseSubpath();
                    gc->FillPath( starPath );
                }
                delete gc;
            }
            else
            {
                wxColour avBg = m_isUser ? C_AVATAR_USER : C_AVATAR_AI;
                dc.SetBrush( wxBrush( avBg ) );
                dc.SetPen( wxPen( C_BG, 2 ) );
                dc.DrawCircle( ax + av / 2, ay + av / 2, av / 2 );
            }
        }

        int textW2 = maxW - hPad * 2;
        int bh = m_bubbleHeight;

        if( m_isUser )
        {
            dc.SetBrush( wxBrush( C_SHADOW_USER ) );
            dc.SetPen( *wxTRANSPARENT_PEN );
            dc.DrawRoundedRectangle( bx + 2, by + 2, maxW, bh, 16 );
        }
        else
        {
            dc.SetBrush( wxBrush( C_SHADOW_LIGHT ) );
            dc.SetPen( *wxTRANSPARENT_PEN );
            dc.DrawRoundedRectangle( bx + 1, by + 1, maxW, bh, 16 );
        }

        wxColour bg = m_isUser ? C_USER_BUBBLE : C_AI_BUBBLE;
        if( m_highlightFrames > 0 )
        {
            int boost = m_highlightFrames * 8;
            bg = wxColour( wxMin( 255, bg.Red() + boost ),
                           wxMin( 255, bg.Green() + boost ),
                           wxMin( 255, bg.Blue() + boost ) );
            m_highlightFrames--;
            if( m_highlightFrames == 0 )
                CallAfter( [this]() { Refresh(); } );
        }
        dc.SetBrush( wxBrush( bg ) );
        if( m_isUser )
            dc.SetPen( *wxTRANSPARENT_PEN );
        else
            dc.SetPen( wxPen( C_AI_BUBBLE_BORDER, 1 ) );
        dc.DrawRoundedRectangle( bx, by, maxW, bh, 16 );

        m_text->SetBackgroundColour( bg );

        int iy = by + vPad;
        for( const auto& bmp : m_images )
        {
            if( !bmp.IsOk() ) continue;
            int iw = bmp.GetWidth(), ih = bmp.GetHeight(), drawW = iw, drawH = ih;
            if( iw > textW2 && iw > 0 ) { drawH = ih * textW2 / iw; drawW = textW2; }
            wxBitmap toDraw = bmp;
            if( drawW != iw || drawH != ih )
            {
                wxImage scaled = bmp.ConvertToImage();
                scaled.Rescale( drawW, drawH, wxIMAGE_QUALITY_HIGH );
                toDraw = wxBitmap( scaled );
            }
            dc.DrawBitmap( toDraw, bx + hPad, iy, true );
            iy += drawH + 6;
        }

        dc.SetTextForeground( C_TIME );
        dc.SetFont( wxFont( 8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
        int tw, th;
        dc.GetTextExtent( m_time, &tw, &th );
        dc.DrawText( m_time, m_isUser ? w - mar - tw : mar + av + 12, by + bh + 4 );
    }

    wxRichTextCtrl* m_text;
    wxString m_role, m_msg, m_time;
    bool     m_isUser;
    int      m_highlightFrames;
    std::vector<wxBitmap> m_images;
    int      m_textHeight = 20;
    int      m_bubbleHeight = 36;
    int      m_lastTotalHeight = -1;
    bool     m_inRecalc = false;
    bool     m_layoutPending = false;
};

AI_CHAT_PANEL::AI_CHAT_PANEL( wxWindow* aParent, AI_TOOL_EXECUTOR* aTools )
    : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxSize(380,550) ),
      m_tools(aTools), m_busy(false), m_worker(nullptr)
{
    m_settings = ai_settings_load();
    m_llm.setSettings( m_settings );
    SetBackgroundColour( C_BG );
    initUI();
    setSettings( m_settings );  // Populate model selector in composer
}

AI_CHAT_PANEL::~AI_CHAT_PANEL()
{
    stopStreaming();
}

void AI_CHAT_PANEL::stopStreaming()
{
    m_interrupted = true;
    m_timer.Stop();

    if( m_worker )
    {
        // Detach rather than join: the worker may be blocked inside a network call
        // for up to the request timeout, and joining here would hang the UI thread
        // (including Destroy() on close). The worker's callbacks use a wxWeakRef
        // back to this panel, so they safely no-op if we're destroyed before it
        // finishes. Matches the pattern already used by AI_CHAT_WEBVIEW.
        if( m_worker->joinable() )
            m_worker->detach();
        delete m_worker;
        m_worker = nullptr;
    }
}

void AI_CHAT_PANEL::initUI()
{
    auto* ms = new wxBoxSizer( wxVERTICAL );

    // === 顶栏（简化版：标题 + 模板/设置/清空按钮）===
    m_header = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxSize(-1,44) );
    m_header->SetBackgroundColour( C_HEADER );
    auto* hs = new wxBoxSizer( wxHORIZONTAL );

    m_titleLabel = new wxStaticText( m_header, wxID_ANY, _( "AI 助手" ) );
    m_titleLabel->SetForegroundColour( C_TEXT );
    m_titleLabel->SetFont( m_titleLabel->GetFont().Bold().Scaled(1.1) );
    hs->Add( m_titleLabel, 0, wxALIGN_CENTER_VERTICAL|wxLEFT, 12 );

    hs->AddStretchSpacer();

    m_templateBtn = new wxButton( m_header, wxID_ANY, _( "模板" ), wxDefaultPosition, wxSize(52,28) );
    m_templateBtn->SetBackgroundColour( C_BUTTON );
    m_templateBtn->SetForegroundColour( C_TEXT_SUBTLE );
    m_templateBtn->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_templateBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onTemplateBtn, this );
    m_templateBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        m_templateBtn->SetBackgroundColour( C_BUTTON_HOVER );
        m_templateBtn->SetForegroundColour( C_TEXT );
        m_templateBtn->Refresh();
    });
    m_templateBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_templateBtn->SetBackgroundColour( C_BUTTON );
        m_templateBtn->SetForegroundColour( C_TEXT_SUBTLE );
        m_templateBtn->Refresh();
    });
    hs->Add( m_templateBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 4 );

    m_settingsBtn = new wxButton( m_header, wxID_ANY, _( "设置" ), wxDefaultPosition, wxSize(52,28) );
    m_settingsBtn->SetBackgroundColour( C_BUTTON );
    m_settingsBtn->SetForegroundColour( C_TEXT_SUBTLE );
    m_settingsBtn->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_settingsBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onSettingsBtn, this );
    m_settingsBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        m_settingsBtn->SetBackgroundColour( C_BUTTON_HOVER );
        m_settingsBtn->SetForegroundColour( C_TEXT );
        m_settingsBtn->Refresh();
    });
    m_settingsBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_settingsBtn->SetBackgroundColour( C_BUTTON );
        m_settingsBtn->SetForegroundColour( C_TEXT_SUBTLE );
        m_settingsBtn->Refresh();
    });
    hs->Add( m_settingsBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 4 );

    m_clearBtn = new wxButton( m_header, wxID_ANY, _( "清空" ), wxDefaultPosition, wxSize(52,28) );
    m_clearBtn->SetBackgroundColour( C_BUTTON );
    m_clearBtn->SetForegroundColour( C_TEXT_SUBTLE );
    m_clearBtn->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_clearBtn->Bind( wxEVT_BUTTON, &AI_CHAT_PANEL::onClearBtn, this );
    m_clearBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        m_clearBtn->SetBackgroundColour( C_BUTTON_HOVER );
        m_clearBtn->SetForegroundColour( C_TEXT );
        m_clearBtn->Refresh();
    });
    m_clearBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_clearBtn->SetBackgroundColour( C_BUTTON );
        m_clearBtn->SetForegroundColour( C_TEXT_SUBTLE );
        m_clearBtn->Refresh();
    });
    hs->Add( m_clearBtn, 0, wxALIGN_CENTER_VERTICAL|wxRIGHT, 12 );

    m_header->SetSizer( hs );
    ms->Add( m_header, 0, wxEXPAND );

    // === 对话区 ===
    m_chatView = new wxScrolledWindow( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxVSCROLL | wxFULL_REPAINT_ON_RESIZE );
    m_chatView->SetBackgroundColour( C_BG );
    m_chatSizer = new wxBoxSizer( wxVERTICAL );
    m_chatView->SetSizer( m_chatSizer );
    m_chatView->SetScrollRate( 0, 5 );
    m_chatView->Bind( wxEVT_MOUSEWHEEL, [this]( wxMouseEvent& event )
    {
        scrollConversationByWheel( m_chatView, event );
    } );
    ms->Add( m_chatView, 1, wxEXPAND );

    // When the chat view is resized (dialog maximize/restore), re-layout all
    // bubble panels so their text re-wraps to the new width.
    m_chatView->Bind( wxEVT_SIZE, [this]( wxSizeEvent& evt )
    {
        evt.Skip();
        CallAfter( [this]()
        {
            if( m_chatSizer )
                m_chatSizer->Layout();
            if( m_chatView )
                m_chatView->FitInside();
        } );
    } );

    // === 状态栏 ===
    m_statusLabel = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_statusLabel->SetForegroundColour( C_TEXT_SUBTLE );
    m_statusLabel->SetFont( wxFont(8,wxFONTFAMILY_DEFAULT,wxFONTSTYLE_NORMAL,wxFONTWEIGHT_NORMAL) );
    ms->Add( m_statusLabel, 0, wxEXPAND|wxLEFT|wxRIGHT, 12 );

    // === 新输入组合区 ===
    m_composer = new AI_INPUT_COMPOSER( this );
    m_composer->SetModelProfiles( m_settings );

    // 设置回调
    m_composer->onSend = [this]() { this->onSend(); };
    m_composer->onInterrupt = [this]() { this->onInterrupt(); };
    m_composer->onModelChange = [this](int idx, const wxString& name) { this->onModelChange(idx, name); };

    ms->Add( m_composer, 0, wxEXPAND );

    SetSizer( ms );

    // Events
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

void AI_CHAT_PANEL::addBubble( const wxString& aRole, const wxString& aMsg,
                                const std::vector<wxBitmap>& aImages )
{
    if( !m_chatView || !m_chatSizer ) return;

    AI_CHAT_BUBBLE* bubble = new AI_CHAT_BUBBLE( m_chatView, aRole, aMsg, aImages );
    m_chatSizer->Add( bubble, 0, wxEXPAND | wxLEFT | wxRIGHT, 8 );
    m_chatSizer->Layout();
    m_chatView->FitInside();

    // Scroll to bottom
    int vy = m_chatSizer->GetMinSize().y;
    m_chatView->Scroll( 0, vy );
}

void AI_CHAT_PANEL::appendMsg( const wxString& r, const wxString& m )
{ addBubble(r,m); }

void AI_CHAT_PANEL::setTitle( const wxString& t )
{ m_title=t; if(m_titleLabel) m_titleLabel->SetLabel(t); }

void AI_CHAT_PANEL::hideHeader()
{ if(m_header){ m_header->Hide(); Layout(); } }

void AI_CHAT_PANEL::showStatus( const wxString& aText )
{ if(m_statusLabel) m_statusLabel->SetLabel(aText); }

void AI_CHAT_PANEL::setSettings( const AI_SETTINGS& s )
{
    m_settings = s;

    // Update model selector in composer
    if( m_composer )
        m_composer->SetModelProfiles( s );
}

void AI_CHAT_PANEL::setThinking( bool b )
{
    m_busy = b;
    m_composer->SetGenerating( b );
    // Thinking is now shown as a "..." bubble in the chat, not in the status bar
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
    if(ai_settings_show_dialog(this,m_settings,m_hasKnowledgeBase)){ m_llm.setSettings(m_settings); addBubble(wxT("AI"),_( "设置已更新。")); }
    if(onSettings) onSettings();
}

void AI_CHAT_PANEL::clearAll()
{
    // Stop and join any ongoing streaming worker before touching m_partial/m_llm below --
    // both are read/written from the worker thread while it runs.
    stopStreaming();
    m_busy = false;
    setThinking( false );

    // Clear all bubbles from sizer
    if( m_chatSizer )
    {
        m_chatSizer->Clear( true );  // delete windows
        m_chatSizer->Layout();
        if( m_chatView ) m_chatView->FitInside();
    }

    // Reset LLM: create fresh client to fully clear history + system prompt
    m_llm = AI_API_CLIENT();
    m_llm.setSettings( m_settings );

    // Clear all state
    m_sysCtx.Clear();
    m_composer->ClearAll();
    m_partial.Clear();
    m_pending.Clear();
    m_interrupted = false;

    showWelcome();
}

void AI_CHAT_PANEL::onClearBtn(wxCommandEvent&)
{
    clearAll();
    if(onClear) onClear();
}

wxString AI_CHAT_PANEL::buildPrompt( const wxString& aInput ) const
{
    wxString p = m_sysCtx;
    if(m_getCtx) p += wxT("\n## 当前上下文\n") + m_getCtx( aInput );
    if(m_tools && !m_tools->tools().empty())
        p += wxT("\n## 可用工具\n") + m_tools->toolListForPrompt();
    return p;
}

// === 新的发送/中断方法 ===

void AI_CHAT_PANEL::onSend()
{
    if( m_busy ) return;

    wxString input = m_composer->GetText();
    const auto& attachments = m_composer->GetAttachments();

    if( input.IsEmpty() && attachments.empty() ) return;
    if( input.IsEmpty() ) input = _( "请描述这张图片" );

    // Preprocessing hook: parent handles local commands
    if( onPreProcess && onPreProcess( input ) )
        return;

    // 先提取图片 Base64（必须在 ClearAll 之前！）
    std::vector<wxString> images;
    for( const auto& att : attachments )
    {
        if( att.type == AI_ATTACHMENT_TYPE::IMAGE && !att.base64Data.IsEmpty() )
            images.push_back( att.base64Data );
    }

    // 构建用户消息（包含附件预览）+ 收集图片预览位图供气泡显示
    wxString userMsg = input;
    std::vector<wxBitmap> previews;
    for( const auto& att : attachments )
    {
        if( att.type == AI_ATTACHMENT_TYPE::IMAGE )
        {
            userMsg += wxT( "\n[图片: " ) + att.fileName + wxT( "]" );
            if( att.previewBitmap.IsOk() )
                previews.push_back( att.previewBitmap );
        }
        else
        {
            userMsg += wxT( "\n[文件: " ) + att.fileName + wxT( "]" );
        }
    }

    addBubble( wxT("You"), userMsg, previews );
    m_composer->ClearAll();

    if( !m_llm.isConfigured() )
    {
        addBubble( wxT("AI"), _( "请先在「设置」中配置 API。" ) );
        setThinking( false );
        return;
    }

    sendToLlm( input, images );
}

void AI_CHAT_PANEL::onInterrupt()
{
    stopStreaming();

    setThinking( false );
    addBubble( wxT("AI"), _( "已中断。" ) );
}

void AI_CHAT_PANEL::onModelChange( int aIndex, const wxString& aName )
{
    // 模型切换：清空 LLM 历史，避免旧模型的上下文干扰新模型
    m_llm.clearHistory();

    // Reload settings to pick up latest profiles
    m_settings = ai_settings_load();

    if( !aName.IsEmpty() )
        showStatus( wxString::Format( _( "已切换到: %s" ), aName ) );
}

void AI_CHAT_PANEL::sendToLlm( const wxString& aInput, const std::vector<wxString>& aImages )
{
    setThinking( true );
    m_interrupted = false;
    m_pending = aInput;
    m_partial.Clear();

    // Set system prompt with context (retrieval keyed on the user's question)
    wxString sp = buildPrompt( aInput );
    m_llm.setSystemPrompt( sp );

    bool hasImages = !aImages.empty();

    // Resolve profile: manual selection or auto-detect
    int profileIdx = m_composer->GetSelectedModelIndex();  // -1 = Auto

    if( profileIdx < 0 )
        profileIdx = ai_resolve_profile( m_settings, hasImages );

    // Clamp to valid range; guard against empty profiles (should never happen
    // because ai_settings_load() always adds a default, but belt & suspenders)
    if( m_settings.profiles.empty() )
        m_settings.profiles.push_back( AI_PROFILE() );
    if( profileIdx < 0 || profileIdx >= (int) m_settings.profiles.size() )
        profileIdx = 0;

    const AI_PROFILE& prof = m_settings.profiles[profileIdx];
    wxString ep    = prof.endpoint;
    wxString ak    = prof.apiKey;
    wxString model = prof.model;

    // Apply resolved profile to LLM client
    AI_SETTINGS resolved;
    resolved.endpoint = ep;
    resolved.apiKey   = ak;
    resolved.model    = model;
    m_llm.setSettings( resolved );

    // For images, use blocking call (no streaming)
    if( hasImages )
    {
        addBubble( wxT("AI"), wxT("...") );
        std::vector<wxString> imgs = aImages;
        wxString input = aInput;
        wxWeakRef<AI_CHAT_PANEL> selfRef( this );

        m_worker = new std::thread( [ep, ak, model, imgs, input, selfRef, sp]()
        {
            // Build multimodal request manually
            AI_SETTINGS s; s.endpoint=ep; s.apiKey=ak; s.model=model;
            bool isAnthropic = ep.Lower().Contains( wxT("api.anthropic.com") );

            nlohmann::json req;
            req["model"] = model.ToStdString();
            req["max_tokens"] = 3000;

            // Determine image format: use Anthropic format for Anthropic endpoints
            bool useAnthropicImage = isAnthropic || ep.Lower().Contains( wxT("/anthropic/") );

            nlohmann::json content = nlohmann::json::array();
            for( auto& img : imgs )
            {
                if( useAnthropicImage )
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

            if( useAnthropicImage )
            {
                req["system"] = sp.ToStdString();
                req["messages"] = { {{"role","user"},{"content",content}} };
            }
            else
            {
                req["messages"] = { {{"role","system"},{"content",sp.ToStdString()}}, {{"role","user"},{"content",content}} };
            }

            wxString body = wxString::FromUTF8(req.dump());

            aiLog( wxString::Format( wxT("[IMG] Sending to %s, model=%s, images=%zu, body_size=%zu"),
                    ep, model, imgs.size(), body.Length() ) );

            KICAD_CURL_EASY curl;
            curl.SetURL( ep.ToStdString() );
            curl.SetHeader( "Content-Type", "application/json" );
            if( useAnthropicImage )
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
                    aiLog( wxT("[IMG] Response keys: ") + wxString::FromUTF8(resp.dump(2).substr(0, 500)) );
                    
                    if( useAnthropicImage && resp.contains("content") && resp["content"].is_array() )
                    {
                        for( auto& b : resp["content"] )
                            if( b.contains("text") ) { r = wxString::FromUTF8(b["text"].get<std::string>()); break; }
                    }
                    else if( resp.contains("choices") )
                    {
                        auto& msg = resp["choices"][0]["message"];
                        if( msg.contains("content") )
                        {
                            if( msg["content"].is_string() )
                            {
                                r = wxString::FromUTF8(msg["content"].get<std::string>());
                            }
                            else if( msg["content"].is_array() )
                            {
                                // 多模态响应：content 是数组，提取所有 text 类型的内容
                                wxString fullText;
                                for( auto& part : msg["content"] )
                                {
                                    if( part.contains("type") && part["type"] == "text" && part.contains("text") )
                                    {
                                        if( !fullText.IsEmpty() )
                                            fullText += wxT("\n");
                                        fullText += wxString::FromUTF8(part["text"].get<std::string>());
                                    }
                                }
                                r = fullText;
                            }
                        }
                    }
                    else if( resp.contains("response") )
                    {
                        r = wxString::FromUTF8(resp["response"].get<std::string>());
                    }
                    else if( resp.contains("content") )
                    {
                        if( resp["content"].is_string() )
                            r = wxString::FromUTF8(resp["content"].get<std::string>());
                        else if( resp["content"].is_array() )
                        {
                            for( auto& b : resp["content"] )
                                if( b.contains("text") ) { r = wxString::FromUTF8(b["text"].get<std::string>()); break; }
                        }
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

            if( AI_CHAT_PANEL* self = selfRef.get() )
            {
                auto* ev = new wxThreadEvent(AI_CHAT_DONE);
                ev->SetString(r);
                wxQueueEvent(self, ev);
            }
        } );
        return;
    }

    // Text-only: use streaming via AI_API_CLIENT
    // Create a placeholder bubble that shows "..." while waiting for the
    // first chunk — this is the "AI is thinking" visual indicator.
    addBubble( wxT( "AI" ), wxT( "..." ) );
    m_timer.Start( 60 );

    // Copy the client by value so the worker's callStreaming() call doesn't dereference
    // a pointer to this panel's member after the panel may already be destroyed (the
    // worker is detached, not joined, on shutdown -- see stopStreaming()).
    AI_API_CLIENT llmCopy = m_llm;
    std::mutex& mx = m_mutex;
    wxWeakRef<AI_CHAT_PANEL> selfRef( this );

    m_worker = new std::thread( [llmCopy, aInput, &mx, pr_ptr=&m_partial, selfRef]() mutable
    {
        llmCopy.callStreaming( aInput,
            // chunk callback - called from worker thread. Guard with selfRef: if the
            // panel was destroyed (worker is detached, not joined, on shutdown), mx/
            // pr_ptr point at destroyed members and must not be touched.
            [pr_ptr, &mx, selfRef]( const wxString& chunk )
            {
                if( !selfRef.get() )
                    return;
                std::lock_guard<std::mutex> lk(mx);
                *pr_ptr += chunk;
            },
            // done callback - post event to UI thread, only if the panel still exists.
            // When the stream is interrupted by a CURL error the full text contains
            // whatever chunks arrived before the error — pass the error info so the
            // panel can mark the output as truncated.
            [selfRef, &llmCopy]( const wxString& full )
            {
                if( AI_CHAT_PANEL* self = selfRef.get() )
                {
                    auto* ev = new wxThreadEvent(AI_CHAT_DONE);
                    wxString payload = full;
                    if( !llmCopy.lastError().IsEmpty() )
                    {
                        ev->SetExtraLong( 1 );  // truncated
                        ev->SetString( payload );
                    }
                    else
                    {
                        ev->SetString( payload );
                    }
                    wxQueueEvent(self, ev);
                }
            }
        );
    } );
}

// 记录最后一个气泡（用于流式更新）
static AI_CHAT_BUBBLE* g_lastBubble = nullptr;

void AI_CHAT_PANEL::onTimer(wxTimerEvent&)
{
    if( m_interrupted ) return;

    wxString n;
    {
        std::lock_guard<std::mutex> lk( m_mutex );
        if( m_partial.IsEmpty() ) return;
        n = m_partial;
        m_partial.Clear();
    }

    // Was the view already pinned to the bottom before this update? If the user
    // scrolled up to read earlier messages, don't yank them back down.
    bool wasAtBottom = true;
    if( m_chatView )
    {
        int vx, vy, ux, uy;
        m_chatView->GetViewStart( &vx, &vy );
        m_chatView->GetScrollPixelsPerUnit( &ux, &uy );
        int curY = uy > 0 ? vy * uy : 0;
        int viewH = m_chatView->GetClientSize().y;
        int totalH = m_chatSizer ? m_chatSizer->GetMinSize().y : 0;
        wasAtBottom = ( curY + viewH >= totalH - 20 );
    }

    // 获取最后一个 AI 气泡并更新
    if( m_chatSizer && m_chatSizer->GetChildren().IsEmpty() == false )
    {
        wxSizerItem* lastItem = m_chatSizer->GetChildren().back();
        if( lastItem && lastItem->GetWindow() )
        {
            AI_CHAT_BUBBLE* bubble = dynamic_cast<AI_CHAT_BUBBLE*>( lastItem->GetWindow() );
            if( bubble && bubble->GetRole() == wxT( "AI" ) )
            {
                wxString cur = bubble->GetMessage();
                // Replace the "..." placeholder with the first real chunk
                if( cur == wxT( "..." ) )
                    cur.clear();
                // NoLayout: the Layout()/FitInside() pass below already covers the
                // whole sizer, so doing it a second time inside SetMessage() would
                // be redundant work on every 60ms tick.
                bubble->SetMessageNoLayout( cur + n );
                m_chatSizer->Layout();
                m_chatView->FitInside();

                if( wasAtBottom )
                {
                    int vy = m_chatSizer->GetMinSize().y;
                    m_chatView->Scroll( 0, vy );
                }
            }
        }
    }
}

void AI_CHAT_PANEL::onDone(wxThreadEvent& e)
{
    m_timer.Stop();
    setThinking(false);

    // 如果被中断，不处理结果
    if( m_interrupted )
    {
        if( m_worker )
        {
            if( m_worker->joinable() )
                m_worker->join();
            delete m_worker;
            m_worker = nullptr;
        }
        return;
    }

    wxString f = e.GetString();

    // Append remaining partial text
    {
        std::lock_guard<std::mutex> lk( m_mutex );
        if( !m_partial.IsEmpty() )
        {
            // 更新最后一个 AI 气泡
            if( m_chatSizer && m_chatSizer->GetChildren().IsEmpty() == false )
            {
                wxSizerItem* lastItem = m_chatSizer->GetChildren().back();
                if( lastItem && lastItem->GetWindow() )
                {
                    AI_CHAT_BUBBLE* bubble = dynamic_cast<AI_CHAT_BUBBLE*>( lastItem->GetWindow() );
                    if( bubble && bubble->GetRole() == wxT( "AI" ) )
                    {
                        wxString cur = bubble->GetMessage();
                        bubble->SetMessage( cur + m_partial );
                    }
                }
            }
            f += m_partial;
            m_partial.Clear();
        }
    }

    // 处理错误或空响应。e.GetExtraLong()==1 means the worker encountered a CURL
    // error mid-stream: the text in `f` is a partial (truncated) response.
    bool wasTruncated = ( e.GetExtraLong() == 1 );

    if( f.IsEmpty() || f.StartsWith( wxT( "HTTP" ) ) || f.StartsWith( wxT( "CURL" ) ) )
    {
        wxString err = f;
        if( f.IsEmpty() && !m_llm.lastError().IsEmpty() )
            err = m_llm.lastError();

        // 如果最后一个 AI 气泡是空的或显示 "...", 填充错误消息
        if( m_chatSizer && m_chatSizer->GetChildren().IsEmpty() == false )
        {
            wxSizerItem* lastItem = m_chatSizer->GetChildren().back();
            if( lastItem && lastItem->GetWindow() )
            {
                AI_CHAT_BUBBLE* bubble = dynamic_cast<AI_CHAT_BUBBLE*>( lastItem->GetWindow() );
                if( bubble && bubble->GetRole() == wxT( "AI" ) &&
                    (bubble->GetMessage().IsEmpty() || bubble->GetMessage() == wxT("...")) )
                    bubble->SetMessage( err.IsEmpty() ? _( "无响应。" ) : err );
                else if( !err.IsEmpty() )
                    addBubble( wxT( "AI" ), err );
            }
        }
        else
        {
            addBubble( wxT( "AI" ), err.IsEmpty() ? _( "无响应。" ) : err );
        }
    }
    else
    {
        // If the response was truncated by a connection error, append a visual marker
        // so the user knows the output is incomplete. The partial text is still saved
        // to LLM history (better than losing it entirely).
        wxString displayText = f;
        if( wasTruncated )
            displayText += wxT( "\n\n[输出被截断 — 连接中断]" );

        m_llm.addUserMessage( m_pending );
        m_llm.addAssistantMessage( f );  // history: raw text without marker

        // 更新 UI 上的 AI 气泡（替换 "...")
        if( m_chatSizer && m_chatSizer->GetChildren().IsEmpty() == false )
        {
            wxSizerItem* lastItem = m_chatSizer->GetChildren().back();
            if( lastItem && lastItem->GetWindow() )
            {
                AI_CHAT_BUBBLE* bubble = dynamic_cast<AI_CHAT_BUBBLE*>( lastItem->GetWindow() );
                if( bubble && bubble->GetRole() == wxT( "AI" ) && bubble->GetMessage() == wxT("...") )
                    bubble->SetMessage( displayText );
            }
        }
    }

    // 更新布局
    if( m_chatSizer )
    {
        m_chatSizer->Layout();
        if( m_chatView ) m_chatView->FitInside();
        int vy = m_chatSizer->GetMinSize().y;
        if( m_chatView ) m_chatView->Scroll( 0, vy );
    }

    if( m_worker )
    {
        if( m_worker->joinable() )
            m_worker->join();
        delete m_worker;
        m_worker = nullptr;
    }
}
