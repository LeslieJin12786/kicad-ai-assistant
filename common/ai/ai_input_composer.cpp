/*
 * KiCad AI - 输入组合区组件实现
 */
#include "ai_input_composer.h"
#include "ai_image_utils.h"
#include <wx/accel.h>
#include <wx/clipbrd.h>
#include <wx/dcbuffer.h>
#include <wx/dataobj.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/font.h>
#include <wx/log.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

wxDEFINE_EVENT( AI_INPUT_SEND, wxCommandEvent );
wxDEFINE_EVENT( AI_INPUT_INTERRUPT, wxCommandEvent );
wxDEFINE_EVENT( AI_INPUT_MODEL_CHANGED, wxCommandEvent );

// Aspect-preserving preview for chat-bubble display, computed from the original
// (undownscaled) image before it gets rescaled further down to a 36x36 icon.
static wxBitmap makePreviewBitmap( const wxImage& aSrc, int aMaxDim = 240 )
{
    wxImage preview = aSrc;
    int     w       = aSrc.GetWidth();
    int     h       = aSrc.GetHeight();
    double  scale   = wxMin( 1.0, (double) aMaxDim / wxMax( w, h ) );

    if( scale < 1.0 )
        preview.Rescale( (int) ( w * scale ), (int) ( h * scale ), wxIMAGE_QUALITY_HIGH );

    return wxBitmap( preview );
}

// ===== 现代配色方案 =====
static const wxColour C_BG( 248, 250, 252 );           // #F8FAFC
static const wxColour C_INPUT_BG( 255, 255, 255 );      // #FFFFFF
static const wxColour C_INPUT_BORDER( 226, 232, 240 );  // #E2E8F0
static const wxColour C_INPUT_FOCUS( 79, 70, 229 );     // #4F46E5
static const wxColour C_CARD_BG( 255, 255, 255 );       // #FFFFFF
static const wxColour C_CARD_HOVER( 248, 250, 252 );    // #F8FAFC
static const wxColour C_CARD_BORDER( 226, 232, 240 );   // #E2E8F0
static const wxColour C_CARD_BORDER_HOVER( 203, 213, 225 ); // #CBD5E1
static const wxColour C_TEXT( 30, 41, 59 );             // #1E293B
static const wxColour C_TEXT_SUBTLE( 100, 116, 139 );   // #64748B
static const wxColour C_TEXT_MUTED( 148, 163, 184 );    // #94A3B8
static const wxColour C_ACCENT( 79, 70, 229 );          // #4F46E5
static const wxColour C_ACCENT_HOVER( 67, 56, 202 );    // #4338CA
static const wxColour C_BTN_BG( 241, 245, 249 );        // #F1F5F9
static const wxColour C_BTN_BG_HOVER( 226, 232, 240 );  // #E2E8F0
static const wxColour C_REMOVE( 226, 232, 240 );        // #E2E8F0
static const wxColour C_REMOVE_HOVER( 239, 68, 68 );    // #EF4444
static const wxColour C_ERROR( 239, 68, 68 );           // #EF4444
static const wxColour C_ERROR_HOVER( 220, 38, 38 );     // #DC2626

// ===== AI_ATTACHMENT_CARD 实现 =====

AI_ATTACHMENT_CARD::AI_ATTACHMENT_CARD( wxWindow* aParent, const AI_ATTACHMENT& aAttachment )
    : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
               wxFULL_REPAINT_ON_RESIZE | wxBORDER_NONE ),
      m_attachment( aAttachment )
{
    SetBackgroundStyle( wxBG_STYLE_PAINT );
    SetBackgroundColour( C_CARD_BG );

    Bind( wxEVT_PAINT, &AI_ATTACHMENT_CARD::onPaint, this );
    Bind( wxEVT_LEFT_DOWN, &AI_ATTACHMENT_CARD::onLeftClick, this );
    Bind( wxEVT_ENTER_WINDOW, &AI_ATTACHMENT_CARD::onMouseEnter, this );
    Bind( wxEVT_LEAVE_WINDOW, &AI_ATTACHMENT_CARD::onMouseLeave, this );

    // 使用 sizer 管理布局
    auto* sizer = new wxBoxSizer( wxVERTICAL );
    sizer->Add( 0, 60, 0 );
    SetSizer( sizer );
    SetMinSize( wxSize( 140, 60 ) );
    SetMaxSize( wxSize( 140, 60 ) );

    wxButton* removeBtn = new wxButton( this, wxID_ANY, wxT( "×" ),
                                        wxDefaultPosition, wxSize( 16, 16 ),
                                        wxBORDER_NONE );
    removeBtn->SetBackgroundColour( C_REMOVE );
    removeBtn->SetForegroundColour( C_TEXT );
    removeBtn->SetFont( wxFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );
    removeBtn->Bind( wxEVT_BUTTON, &AI_ATTACHMENT_CARD::onRemoveClick, this );
    removeBtn->Move( wxPoint( 120, 4 ) );
}

void AI_ATTACHMENT_CARD::onRemoveClick( wxCommandEvent& )
{
    if( onRemove )
        onRemove( this );
}

void AI_ATTACHMENT_CARD::onPaint( wxPaintEvent& )
{
    wxAutoBufferedPaintDC dc( this );
    wxRect r = GetClientRect();

    // 背景 + 边框
    wxColour bg = m_hover ? C_CARD_HOVER : C_CARD_BG;
    wxColour border = m_hover ? C_CARD_BORDER_HOVER : C_CARD_BORDER;
    dc.SetBrush( wxBrush( bg ) );
    dc.SetPen( wxPen( border, 1 ) );
    dc.DrawRoundedRectangle( r, 10 );

    // 缩略图或图标
    int iconSize = 36;
    int iconX = 10, iconY = 12;

    if( m_attachment.type == AI_ATTACHMENT_TYPE::IMAGE && m_attachment.thumbnail.IsOk() )
    {
        // 显示缩略图（圆角效果）
        wxBitmap thumb = m_attachment.thumbnail;
        if( thumb.GetWidth() > iconSize || thumb.GetHeight() > iconSize )
        {
            wxImage img = thumb.ConvertToImage();
            img.Rescale( iconSize, iconSize, wxIMAGE_QUALITY_HIGH );
            thumb = wxBitmap( img );
        }
        dc.DrawBitmap( thumb, iconX, iconY, false );
    }
    else
    {
        // 文件图标
        dc.SetBrush( wxBrush( C_TEXT_MUTED ) );
        dc.SetPen( *wxTRANSPARENT_PEN );
        dc.DrawRoundedRectangle( iconX, iconY, iconSize, iconSize, 6 );
        dc.SetTextForeground( *wxWHITE );
        dc.SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );
        wxString iconText = m_attachment.type == AI_ATTACHMENT_TYPE::IMAGE ? wxT( "IMG" ) : wxT( "FILE" );
        int tw, th;
        dc.GetTextExtent( iconText, &tw, &th );
        dc.DrawText( iconText, iconX + (iconSize-tw)/2, iconY + (iconSize-th)/2 );
    }

    // 文件名
    dc.SetTextForeground( C_TEXT );
    dc.SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    wxString name = m_attachment.fileName;
    if( name.Length() > 14 )
        name = name.Left( 11 ) + wxT( "..." );
    dc.DrawText( name, iconX + iconSize + 8, iconY + 2 );

    // 文件大小
    dc.SetTextForeground( C_TEXT_MUTED );
    dc.SetFont( wxFont( 8, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    wxString sizeStr = formatFileSize( m_attachment.fileSize );
    dc.DrawText( sizeStr, iconX + iconSize + 8, iconY + 18 );
}

void AI_ATTACHMENT_CARD::onMouseEnter( wxMouseEvent& )
{
    m_hover = true;
    SetBackgroundColour( C_CARD_HOVER );
    Refresh();
}

void AI_ATTACHMENT_CARD::onMouseLeave( wxMouseEvent& )
{
    m_hover = false;
    SetBackgroundColour( C_CARD_BG );
    Refresh();
}

void AI_ATTACHMENT_CARD::onLeftClick( wxMouseEvent& )
{
    // 点击卡片主体（不是删除按钮）- 可以预览
    // TODO: 实现图片预览弹窗
}

wxString AI_ATTACHMENT_CARD::formatFileSize( size_t bytes ) const
{
    if( bytes < 1024 )
        return wxString::Format( wxT( "%zu B" ), bytes );
    else if( bytes < 1024 * 1024 )
        return wxString::Format( wxT( "%.1f KB" ), bytes / 1024.0 );
    else
        return wxString::Format( wxT( "%.1f MB" ), bytes / (1024.0 * 1024.0) );
}

// ===== AI_ATTACHMENT_AREA 实现 =====

AI_ATTACHMENT_AREA::AI_ATTACHMENT_AREA( wxWindow* aParent )
    : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxSize( -1, 0 ),
               wxBORDER_NONE )
{
    SetBackgroundColour( C_BG );

    m_wrapSizer = new wxWrapSizer( wxHORIZONTAL );
    SetSizer( m_wrapSizer );

    Hide();
}

bool AI_ATTACHMENT_AREA::AddFile( const wxString& aFilePath )
{
    if( !wxFileName::FileExists( aFilePath ) )
        return false;

    AI_ATTACHMENT att;
    att.filePath = aFilePath;
    att.fileName = wxFileName( aFilePath ).GetFullName();

    wxFileName fn( aFilePath );
    att.fileSize = (size_t) fn.GetSize().GetValue();

    // 判断是否为图片
    if( AI_IMAGE::isValidImage( aFilePath ) )
    {
        att.type = AI_ATTACHMENT_TYPE::IMAGE;
        att.mimeType = AI_IMAGE::getMimeType( aFilePath );
        att.base64Data = AI_IMAGE::imageToBase64DataUrl( aFilePath, 1024 );  // 发送用尺寸

        // 加载预览图 + 缩略图（预览图先算，避免对同一张图重复解码）
        wxImage img( aFilePath );
        if( img.IsOk() )
        {
            att.previewBitmap = makePreviewBitmap( img );
            img.Rescale( 36, 36, wxIMAGE_QUALITY_HIGH );
            att.thumbnail = wxBitmap( img );
        }
    }
    else
    {
        att.type = AI_ATTACHMENT_TYPE::FILE;
        att.mimeType = wxT( "application/octet-stream" );
    }

    m_attachments.push_back( att );
    rebuildLayout();
    showOrHide();
    return true;
}

bool AI_ATTACHMENT_AREA::AddFromClipboard()
{
    if( !wxTheClipboard->Open() )
        return false;

    bool success = false;

    // 检查是否有图片
    if( wxTheClipboard->IsSupported( wxDF_BITMAP ) )
    {
        wxBitmapDataObject bmpObj;
        if( wxTheClipboard->GetData( bmpObj ) )
        {
            wxImage img = bmpObj.GetBitmap().ConvertToImage();
            if( img.IsOk() )
                success = AddImage( img, wxT( "clipboard.png" ) );
        }
    }

    wxTheClipboard->Close();
    return success;
}

bool AI_ATTACHMENT_AREA::AddImage( const wxImage& aImage, const wxString& aName )
{
    if( !aImage.IsOk() )
        return false;

    AI_ATTACHMENT att;
    att.type = AI_ATTACHMENT_TYPE::IMAGE;
    att.fileName = aName;
    att.mimeType = wxT( "image/png" );

    // 保存临时文件
    wxFileName tmpFn = wxFileName::CreateTempFileName( wxT( "kicad_ai_img_" ) );
    tmpFn.SetExt( wxT( "png" ) );
    wxString tmpPath = tmpFn.GetFullPath();

    aImage.SaveFile( tmpPath, wxBITMAP_TYPE_PNG );
    att.filePath = tmpPath;

    wxFile f( tmpPath );
    att.fileSize = (size_t) f.Length();

    // 创建 Base64（用于发送）
    att.base64Data = AI_IMAGE::imageToBase64DataUrl( tmpPath, 1024 );

    // 预览图 + 缩略图
    att.previewBitmap = makePreviewBitmap( aImage );
    wxImage thumb = aImage;
    thumb.Rescale( 36, 36, wxIMAGE_QUALITY_HIGH );
    att.thumbnail = wxBitmap( thumb );

    m_attachments.push_back( att );
    rebuildLayout();
    showOrHide();
    return true;
}

void AI_ATTACHMENT_AREA::removeCard( AI_ATTACHMENT_CARD* aCard )
{
    // 从列表移除附件
    const AI_ATTACHMENT& att = aCard->GetAttachment();
    for( auto it = m_attachments.begin(); it != m_attachments.end(); ++it )
    {
        if( it->filePath == att.filePath )
        {
            m_attachments.erase( it );
            break;
        }
    }

    rebuildLayout();
    showOrHide();
}

void AI_ATTACHMENT_AREA::rebuildLayout()
{
    // 清空现有卡片
    for( auto* card : m_cards )
        card->Destroy();
    m_cards.clear();

    // 重新创建卡片
    for( const auto& att : m_attachments )
    {
        auto* card = new AI_ATTACHMENT_CARD( this, att );
        card->onRemove = [this]( AI_ATTACHMENT_CARD* c ) { this->removeCard( c ); };
        m_wrapSizer->Add( card, 0, wxALIGN_LEFT | wxTOP | wxLEFT, 4 );
        m_cards.push_back( card );
    }

    Layout();
}

void AI_ATTACHMENT_AREA::showOrHide()
{
    if( m_attachments.empty() )
    {
        Hide();
        SetMinSize( wxSize( -1, 0 ) );
    }
    else
    {
        Show();
        int rowCount = (int)( m_cards.size() / 3 ) + 1;
        int height = rowCount * 68 + 8;
        SetMinSize( wxSize( -1, wxMin( height, 150 ) ) );
    }

    // 通知所有父窗口重新布局，确保整个面板都能正确调整大小
    wxWindow* win = this;
    while( win )
    {
        if( win->GetSizer() )
            win->GetSizer()->Layout();
        win = win->GetParent();
    }

    if( !m_attachments.empty() )
        Refresh();
}

void AI_ATTACHMENT_AREA::Clear()
{
    // 删除临时文件
    for( const auto& att : m_attachments )
    {
        if( att.type == AI_ATTACHMENT_TYPE::SCREENSHOT || att.type == AI_ATTACHMENT_TYPE::IMAGE )
        {
            if( wxFileName::FileExists( att.filePath ) )
                wxRemoveFile( att.filePath );
        }
    }

    m_attachments.clear();
    rebuildLayout();
    showOrHide();
}

// ===== AI_TEXT_CTRL 实现 =====

AI_TEXT_CTRL::AI_TEXT_CTRL( wxWindow* aParent, wxWindowID aId,
                            const wxString& aValue, long aStyle )
    : wxTextCtrl( aParent, aId, aValue, wxDefaultPosition, wxDefaultSize,
                  aStyle | wxTE_PROCESS_ENTER | wxTE_MULTILINE | wxBORDER_NONE )
{
    SetBackgroundColour( C_INPUT_BG );

    // 绑定粘贴事件
    Bind( wxEVT_TEXT_PASTE, &AI_TEXT_CTRL::OnPaste, this );
}

void AI_TEXT_CTRL::OnPaste( wxClipboardTextEvent& event )
{
    // 先检查是否有粘贴拦截回调
    if( onPasteHook && onPasteHook() )
    {
        // 回调返回 true 表示已处理（拦截了图片）
        return;
    }

    // 默认粘贴行为
    event.Skip();
}

// ===== AI_INPUT_COMPOSER 实现 =====

AI_INPUT_COMPOSER::AI_INPUT_COMPOSER( wxWindow* aParent )
    : wxPanel( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE )
{
    SetBackgroundColour( C_BG );
    initUI();
}

AI_INPUT_COMPOSER::~AI_INPUT_COMPOSER()
{
}

void AI_INPUT_COMPOSER::initUI()
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    // === 附件待发送区 ===
    m_attachmentArea = new AI_ATTACHMENT_AREA( this );
    mainSizer->Add( m_attachmentArea, 0, wxEXPAND | wxLEFT | wxRIGHT, 8 );

    // === 文本输入框容器（带边框和圆角效果）===
    wxPanel* inputPanel = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE );
    inputPanel->SetBackgroundColour( C_INPUT_BG );

    wxBoxSizer* inputSizer = new wxBoxSizer( wxVERTICAL );

    m_textInput = new AI_TEXT_CTRL( inputPanel, wxID_ANY, wxEmptyString );
    m_textInput->SetHint( _( "输入问题，粘贴图片，Enter 发送..." ) );
    m_textInput->SetFont( wxFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_textInput->SetMinSize( wxSize( -1, m_minInputHeight ) );
    m_textInput->SetMaxSize( wxSize( -1, m_maxInputHeight ) );
    m_textInput->SetBackgroundColour( C_INPUT_BG );

    // 设置粘贴拦截回调
    m_textInput->onPasteHook = [this]() { return this->onPasteHook(); };

    inputSizer->Add( m_textInput, 0, wxEXPAND | wxALL, 10 );
    inputPanel->SetSizer( inputSizer );
    mainSizer->Add( inputPanel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8 );

    Bind( wxEVT_TEXT, &AI_INPUT_COMPOSER::onTextChanged, this, m_textInput->GetId() );
    Bind( wxEVT_TEXT_ENTER, &AI_INPUT_COMPOSER::onTextEnter, this, m_textInput->GetId() );

    // === 底部工具栏 ===
    m_toolbar = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxSize( -1, 40 ) );
    m_toolbar->SetBackgroundColour( C_BG );

    wxBoxSizer* toolbarSizer = new wxBoxSizer( wxHORIZONTAL );

    // 左侧：附件按钮（带悬停效果）
    m_attachBtn = new wxButton( m_toolbar, wxID_ANY, wxT( "+" ),
                                wxDefaultPosition, wxSize( 32, 28 ), wxBORDER_NONE );
    m_attachBtn->SetBackgroundColour( C_BTN_BG );
    m_attachBtn->SetForegroundColour( C_TEXT_SUBTLE );
    m_attachBtn->SetFont( wxFont( 14, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );
    m_attachBtn->SetToolTip( _( "上传图片或文件" ) );
    m_attachBtn->Bind( wxEVT_BUTTON, &AI_INPUT_COMPOSER::onAttachClick, this );
    m_attachBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        if( m_attachBtn->IsEnabled() ) {
            m_attachBtn->SetBackgroundColour( C_BTN_BG_HOVER );
            m_attachBtn->SetForegroundColour( C_TEXT );
            m_attachBtn->Refresh();
        }
    });
    m_attachBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_attachBtn->SetBackgroundColour( C_BTN_BG );
        m_attachBtn->SetForegroundColour( C_TEXT_SUBTLE );
        m_attachBtn->Refresh();
    });
    toolbarSizer->Add( m_attachBtn, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8 );

    toolbarSizer->AddStretchSpacer();

    // 右侧：模型选择器
    m_modelChoice = new wxChoice( m_toolbar, wxID_ANY,
                                  wxDefaultPosition, wxSize( 100, 28 ) );
    m_modelChoice->SetBackgroundColour( C_BTN_BG );
    m_modelChoice->SetForegroundColour( C_TEXT_SUBTLE );
    m_modelChoice->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_modelChoice->Append( _( "Auto" ) );
    m_modelChoice->SetSelection( 0 );
    m_modelChoice->Bind( wxEVT_CHOICE, &AI_INPUT_COMPOSER::onModelSelect, this );
    toolbarSizer->Add( m_modelChoice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    // 右侧：中断按钮（初始隐藏，带悬停效果）
    m_interruptBtn = new wxButton( m_toolbar, wxID_ANY, _( "停止" ),
                                   wxDefaultPosition, wxSize( 52, 28 ), wxBORDER_NONE );
    m_interruptBtn->SetBackgroundColour( C_ERROR );
    m_interruptBtn->SetForegroundColour( *wxWHITE );
    m_interruptBtn->SetFont( wxFont( 9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    m_interruptBtn->Bind( wxEVT_BUTTON, &AI_INPUT_COMPOSER::onInterruptClick, this );
    m_interruptBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        m_interruptBtn->SetBackgroundColour( C_ERROR_HOVER );
        m_interruptBtn->Refresh();
    });
    m_interruptBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_interruptBtn->SetBackgroundColour( C_ERROR );
        m_interruptBtn->Refresh();
    });
    m_interruptBtn->Hide();
    toolbarSizer->Add( m_interruptBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4 );

    // 右侧：发送按钮（带悬停效果）
    m_sendBtn = new wxButton( m_toolbar, wxID_ANY, _( "发送" ),
                              wxDefaultPosition, wxSize( 56, 28 ), wxBORDER_NONE );
    m_sendBtn->SetBackgroundColour( C_ACCENT );
    m_sendBtn->SetForegroundColour( *wxWHITE );
    m_sendBtn->SetFont( wxFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );
    m_sendBtn->Bind( wxEVT_BUTTON, &AI_INPUT_COMPOSER::onSendClick, this );
    m_sendBtn->Bind( wxEVT_ENTER_WINDOW, [this]( wxMouseEvent& ) {
        if( m_sendBtn->IsEnabled() ) {
            m_sendBtn->SetBackgroundColour( C_ACCENT_HOVER );
            m_sendBtn->Refresh();
        }
    });
    m_sendBtn->Bind( wxEVT_LEAVE_WINDOW, [this]( wxMouseEvent& ) {
        m_sendBtn->SetBackgroundColour( C_ACCENT );
        m_sendBtn->Refresh();
    });
    toolbarSizer->Add( m_sendBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    m_toolbar->SetSizer( toolbarSizer );
    mainSizer->Add( m_toolbar, 0, wxEXPAND | wxBOTTOM, 4 );

    SetSizer( mainSizer );
    Layout();

    // 设置 Ctrl+V 加速器，确保图片粘贴能被正确拦截
    wxAcceleratorEntry entries[1];
    entries[0].Set( wxACCEL_CTRL, 'V', AI_ID_PASTE );
    wxAcceleratorTable accel( 1, entries );
    SetAcceleratorTable( accel );
    Bind( wxEVT_MENU, &AI_INPUT_COMPOSER::onPasteAccel, this, AI_ID_PASTE );
}

bool AI_INPUT_COMPOSER::onPasteHook()
{
    // 检查剪贴板是否有图片
    if( m_attachmentArea->AddFromClipboard() )
    {
        if( onAttachmentAdd )
            onAttachmentAdd();
        return true;  // 已处理，不让文本框粘贴
    }
    return false;
}

void AI_INPUT_COMPOSER::onPasteAccel( wxCommandEvent& )
{
    // Ctrl+V 加速器：先检查图片，再让文本框处理文本粘贴
    if( !m_attachmentArea->AddFromClipboard() )
    {
        // 不是图片，模拟文本粘贴
        m_textInput->Paste();
    }
    else
    {
        if( onAttachmentAdd )
            onAttachmentAdd();
    }
}

void AI_INPUT_COMPOSER::onAttachClick( wxCommandEvent& )
{
    wxFileDialog dlg( this, _( "选择图片或文件" ), wxEmptyString, wxEmptyString,
                      _( "图片|*.jpg;*.jpeg;*.png;*.webp|所有文件|*.*" ),
                      wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE );

    if( dlg.ShowModal() == wxID_OK )
    {
        wxArrayString paths;
        dlg.GetPaths( paths );

        for( const auto& path : paths )
        {
            if( m_attachmentArea->AddFile( path ) )
            {
                if( onAttachmentAdd )
                    onAttachmentAdd();
            }
        }
    }
}

void AI_INPUT_COMPOSER::onTextChanged( wxCommandEvent& )
{
    adjustInputHeight();
}

void AI_INPUT_COMPOSER::onTextEnter( wxCommandEvent& )
{
    wxCommandEvent evt;
    onSendClick( evt );
}

void AI_INPUT_COMPOSER::adjustInputHeight()
{
    int numLines = m_textInput->GetNumberOfLines();
    int lineHeight = m_textInput->GetCharHeight();
    int padding = 10;

    int newHeight = numLines * lineHeight + padding;
    newHeight = wxMax( m_minInputHeight, wxMin( newHeight, m_maxInputHeight ) );

    if( m_textInput->GetMinSize().y != newHeight )
    {
        m_textInput->SetMinSize( wxSize( -1, newHeight ) );
        Layout();
    }
}

void AI_INPUT_COMPOSER::onSendClick( wxCommandEvent& )
{
    if( m_isGenerating )
        return;

    if( !HasContent() )
        return;

    if( onSend )
        onSend();
}

void AI_INPUT_COMPOSER::onInterruptClick( wxCommandEvent& )
{
    if( onInterrupt )
        onInterrupt();
}

void AI_INPUT_COMPOSER::onModelSelect( wxCommandEvent& )
{
    int sel = m_modelChoice->GetSelection();
    wxString name = m_modelChoice->GetStringSelection();

    if( onModelChange )
        onModelChange( sel == 0 ? -1 : sel - 1, name );  // Auto = -1, 其他 = 索引-1
}

// === 公共方法实现 ===

wxString AI_INPUT_COMPOSER::GetText() const
{
    return m_textInput->GetValue().Strip( wxString::both );
}

void AI_INPUT_COMPOSER::SetText( const wxString& aText )
{
    m_textInput->SetValue( aText );
}

void AI_INPUT_COMPOSER::ClearAll()
{
    m_textInput->Clear();
    m_attachmentArea->Clear();
    adjustInputHeight();
}

bool AI_INPUT_COMPOSER::HasContent() const
{
    return !GetText().IsEmpty() || !m_attachmentArea->IsEmpty();
}

const std::vector<AI_ATTACHMENT>& AI_INPUT_COMPOSER::GetAttachments() const
{
    return m_attachmentArea->GetAttachments();
}

void AI_INPUT_COMPOSER::AddAttachment( const wxString& aFilePath )
{
    if( m_attachmentArea->AddFile( aFilePath ) )
    {
        if( onAttachmentAdd )
            onAttachmentAdd();
    }
}

void AI_INPUT_COMPOSER::EnableInput( bool aEnable )
{
    m_textInput->Enable( aEnable );
    m_attachBtn->Enable( aEnable );
    m_sendBtn->Enable( aEnable );
    m_modelChoice->Enable( aEnable );
}

void AI_INPUT_COMPOSER::SetGenerating( bool aGenerating )
{
    m_isGenerating = aGenerating;

    if( aGenerating )
    {
        m_sendBtn->Hide();
        m_interruptBtn->Show();
        m_textInput->Enable( false );
        m_attachBtn->Enable( false );
    }
    else
    {
        m_interruptBtn->Hide();
        m_sendBtn->Show();
        m_textInput->Enable( true );
        m_attachBtn->Enable( true );
    }

    m_toolbar->GetSizer()->Layout();
}

void AI_INPUT_COMPOSER::SetModelProfiles( const AI_SETTINGS& aSettings )
{
    m_settings = aSettings;
    m_modelNames.clear();

    m_modelChoice->Clear();
    m_modelChoice->Append( _( "Auto" ) );  // 第一个选项

    // 添加所有已配置的模型
    for( const auto& prof : aSettings.profiles )
    {
        wxString displayName = prof.name.IsEmpty() ? prof.model : prof.name;
        if( !prof.apiKey.IsEmpty() )  // 只显示有 API key 的
        {
            m_modelNames.push_back( displayName );
            m_modelChoice->Append( displayName );
        }
    }

    m_modelChoice->SetSelection( 0 );  // 默认 Auto
}

int AI_INPUT_COMPOSER::GetSelectedModelIndex() const
{
    int sel = m_modelChoice->GetSelection();
    return sel == 0 ? -1 : sel - 1;  // Auto = -1
}

wxString AI_INPUT_COMPOSER::GetSelectedModelName() const
{
    return m_modelChoice->GetStringSelection();
}