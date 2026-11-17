/*
 * KiCad AI - 输入组合区组件（对标 TRAE 输入框）
 * 支持附件待发送区、粘贴上传、多模型切换、Auto 模式
 */
#pragma once

#include "ai_settings.h"
#include <wx/panel.h>
#include <wx/textctrl.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/tglbtn.h>
#include <wx/scrolwin.h>
#include <wx/wrapsizer.h>
#include <wx/bitmap.h>
#include <vector>
#include <functional>

class wxClipboardEvent;
class wxFileDropTarget;

// ===== 附件类型 =====
enum class AI_ATTACHMENT_TYPE
{
    IMAGE,      // 图片 (PNG/JPG/WEBP)
    FILE,       // 普通文件
    SCREENSHOT  // 截图
};

// ===== 单个附件数据 =====
struct AI_ATTACHMENT
{
    AI_ATTACHMENT_TYPE type = AI_ATTACHMENT_TYPE::IMAGE;
    wxString fileName;       // 显示文件名
    wxString filePath;       // 本地路径（临时文件）
    wxString mimeType;       // MIME 类型
    size_t   fileSize = 0;   // 文件大小 bytes
    wxString base64Data;     // Base64 编码（图片发送用）
    wxBitmap thumbnail;      // 缩略图（卡片显示用，36x36）
    wxBitmap previewBitmap;  // 较大预览图（聊天气泡显示用，最大 240px）
};

wxDECLARE_EVENT( AI_INPUT_SEND, wxCommandEvent );
wxDECLARE_EVENT( AI_INPUT_INTERRUPT, wxCommandEvent );
wxDECLARE_EVENT( AI_INPUT_MODEL_CHANGED, wxCommandEvent );

// 自定义事件 ID
const int AI_ID_PASTE = wxID_HIGHEST + 1001;

// ===== 附件卡片组件 =====
class AI_ATTACHMENT_CARD : public wxPanel
{
public:
    AI_ATTACHMENT_CARD( wxWindow* aParent, const AI_ATTACHMENT& aAttachment );

    const AI_ATTACHMENT& GetAttachment() const { return m_attachment; }

    /// 删除回调
    std::function<void( AI_ATTACHMENT_CARD* )> onRemove;

private:
    void onRemoveClick( wxCommandEvent& );
    void onPaint( wxPaintEvent& );
    void onMouseEnter( wxMouseEvent& );
    void onMouseLeave( wxMouseEvent& );
    void onLeftClick( wxMouseEvent& );

    wxString formatFileSize( size_t bytes ) const;

    AI_ATTACHMENT m_attachment;
    bool          m_hover = false;
};

// ===== 附件待发送区 =====
class AI_ATTACHMENT_AREA : public wxPanel
{
public:
    AI_ATTACHMENT_AREA( wxWindow* aParent );

    /// 从文件路径添加附件
    bool AddFile( const wxString& aFilePath );

    /// 从剪贴板添加图片
    bool AddFromClipboard();

    /// 从 wxImage 添加（截图用）
    bool AddImage( const wxImage& aImage, const wxString& aName = "screenshot.png" );

    /// 获取所有附件
    const std::vector<AI_ATTACHMENT>& GetAttachments() const { return m_attachments; }

    /// 清空
    void Clear();

    bool IsEmpty() const { return m_attachments.empty(); }
    size_t Count() const { return m_attachments.size(); }

private:
    void removeCard( AI_ATTACHMENT_CARD* aCard );
    void rebuildLayout();
    void showOrHide();

    std::vector<AI_ATTACHMENT>        m_attachments;
    std::vector<AI_ATTACHMENT_CARD*>  m_cards;
    wxWrapSizer*                      m_wrapSizer;
};

// ===== 自定义文本输入框（支持粘贴拦截） =====
class AI_TEXT_CTRL : public wxTextCtrl
{
public:
    AI_TEXT_CTRL( wxWindow* aParent, wxWindowID aId,
                  const wxString& aValue = wxEmptyString,
                  long aStyle = 0 );

    /// 粘贴回调：返回 true 表示已处理粘贴（拦截了图片）
    std::function<bool()> onPasteHook;

protected:
    void OnPaste( wxClipboardTextEvent& event );

    bool m_pasteHookEnabled = true;
};

// ===== 输入组合区（核心组件） =====
class AI_INPUT_COMPOSER : public wxPanel
{
public:
    AI_INPUT_COMPOSER( wxWindow* aParent );
    ~AI_INPUT_COMPOSER();

    // === 输入内容 ===
    wxString GetText() const;
    void     SetText( const wxString& aText );
    void     ClearAll();
    bool     HasContent() const;  // 有文本或有附件

    // === 附件 ===
    const std::vector<AI_ATTACHMENT>& GetAttachments() const;
    void     AddAttachment( const wxString& aFilePath );

    // === 状态控制 ===
    void     EnableInput( bool aEnable );
    void     SetGenerating( bool aGenerating );  // 显示中断按钮

    // === 模型选择 ===
    void     SetModelProfiles( const AI_SETTINGS& aSettings );
    int      GetSelectedModelIndex() const;      // -1 = Auto, >=0 = 手动选择
    wxString GetSelectedModelName() const;

    // === 回调 ===
    std::function<void()>                     onSend;
    std::function<void()>                     onInterrupt;
    std::function<void(int, const wxString&)> onModelChange;  // (index, name)
    std::function<void()>                     onAttachmentAdd;

private:
    void initUI();
    void initColors();

    // === 事件处理 ===
    void onSendClick( wxCommandEvent& );
    void onInterruptClick( wxCommandEvent& );
    void onModelSelect( wxCommandEvent& );
    void onAttachClick( wxCommandEvent& );
    void onTextChanged( wxCommandEvent& );
    void onTextEnter( wxCommandEvent& );
    bool onPasteHook();
    void onPasteAccel( wxCommandEvent& );  // Ctrl+V 加速器处理
    void adjustInputHeight();

    // === UI 子组件 ===
    AI_ATTACHMENT_AREA* m_attachmentArea = nullptr;
    AI_TEXT_CTRL*       m_textInput = nullptr;
    wxPanel*            m_toolbar = nullptr;

    wxButton*           m_attachBtn = nullptr;
    wxChoice*           m_modelChoice = nullptr;
    wxButton*           m_interruptBtn = nullptr;
    wxButton*           m_sendBtn = nullptr;

    // === 状态 ===
    int     m_minInputHeight = 36;
    int     m_maxInputHeight = 120;
    bool    m_isGenerating = false;

    // === 模型数据 ===
    AI_SETTINGS         m_settings;
    std::vector<wxString> m_modelNames;  // 选项列表：Auto + 各模型名
};