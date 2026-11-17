# KiCad AI 助手输入框升级设计方案

> 目标：对标 TRAE 输入框功能，在现有 `AI_CHAT_PANEL` 基础上重构输入区域，实现附件待发送区、多模型切换、增强工具栏等功能。

---

## 一、功能清单（对标 TRAE）

| 序号 | 功能模块 | 功能描述 | 优先级 | 现有状态 |
|------|---------|---------|--------|---------|
| 1 | **附件待发送区** | 上传的图片/文件以卡片形式展示在输入框上方 | P0 | ❌ 无（直接发到对话里） |
| 2 | **粘贴上传** | Ctrl+V 粘贴剪贴板图片/文件直接加入待发送区 | P0 | ❌ 无 |
| 3 | **文件卡片** | 显示文件名、类型、大小，带删除按钮 | P0 | ❌ 无 |
| 4 | **多文件支持** | 支持同时上传多个文件，可逐个删除 | P0 | ❌ 无 |
| 5 | **模型选择器** | 下拉切换模型 / Auto 模式 | P0 | ✅ 已有（在顶栏） |
| 6 | **Auto 模式** | 自动根据任务类型选择最优模型 | P0 | ✅ 已有基础 |
| 7 | **发送按钮** | 主色按钮，支持 Enter 发送 | P0 | ✅ 已有 |
| 8 | **中断按钮** | 生成中可中断请求 | P1 | ❌ 无 |
| 9 | **附件按钮** | 点击打开文件选择器（多选） | P0 | ✅ 已有（+号） |
| 10 | **截图按钮** | 快速截图插入 | P2 | ❌ 无 |
| 11 | **多行自适应** | 输入框自动增高，有最大高度 | P1 | ❌ 单行 |
| 12 | **上下文状态栏** | 显示当前 PCB/原理图信息 | P1 | ✅ 已有（statusLabel） |
| 13 | **语音输入** | 语音转文字 | P3 | ❌ 无 |

---

## 二、整体架构设计

### 2.1 模块划分

```
AI_CHAT_PANEL (现有主面板)
└── AI_INPUT_COMPOSER (新增：输入组合区)
    ├── AI_ATTACHMENT_AREA (新增：附件待发送区)
    │   └── AI_ATTACHMENT_CARD (新增：单个附件卡片)
    ├── wxTextCtrl (文本输入区，多行自适应)
    └── AI_INPUT_TOOLBAR (新增：底部工具栏)
        ├── [附件按钮] [截图按钮] [速通模式]   ← 左侧
        └── [模型选择] [中断] [发送]           ← 右侧
```

### 2.2 核心数据结构

```cpp
// 附件类型
enum class AI_ATTACHMENT_TYPE
{
    IMAGE,      // 图片 (PNG/JPG/WEBP)
    FILE,       // 普通文件 (文本、代码等)
    SCREENSHOT  // 截图
};

// 单个附件
struct AI_ATTACHMENT
{
    AI_ATTACHMENT_TYPE type;
    wxString fileName;       // 显示用文件名
    wxString filePath;       // 本地路径（临时文件路径）
    wxString mimeType;       // MIME 类型
    size_t   fileSize;       // 文件大小 (bytes)
    wxString base64Data;     // Base64 编码（图片用）
    wxBitmap thumbnail;      // 缩略图（图片用）
};
```

---

## 三、UI 布局设计

### 3.1 输入区整体结构

```
┌─────────────────────────────────────────────────┐
│  附件待发送区 (Attachment Area)                 │
│  ┌──────────┐ ┌──────────┐                      │
│  │ 🖼️ img1  │ │ 📄 file1 │  ×  附件卡片        │
│  │ PNG 200K │ │ TXT 12K  │                      │
│  └──────────┘ └──────────┘                      │
├─────────────────────────────────────────────────┤
│  文本输入区 (Multi-line TextCtrl)               │
│  ┌─────────────────────────────────────────┐    │
│  │  请输入问题...                          │    │
│  │                                         │    │
│  └─────────────────────────────────────────┘    │
├─────────────────────────────────────────────────┤
│  底部工具栏 (Toolbar)                           │
│  📎  🖼️  ⚡速通          🔽Auto Model  ⏹️  ➡️  │
└─────────────────────────────────────────────────┘
```

### 3.2 附件卡片样式

```
┌─────────────────────┐
│  ┌──┐  filename.png  │ ×
│  │🖼️│  PNG · 195.9 KB│
│  └──┘                │
└─────────────────────┘
   圆角卡片 · 悬停高亮 · 右上角删除
```

---

## 四、详细设计

### 4.1 AI_ATTACHMENT_CARD（附件卡片组件）

**职责**：展示单个附件，支持删除

```cpp
class AI_ATTACHMENT_CARD : public wxPanel
{
public:
    AI_ATTACHMENT_CARD( wxWindow* aParent, const AI_ATTACHMENT& aAttachment );

    /// 获取附件数据
    const AI_ATTACHMENT& GetAttachment() const { return m_attachment; }

    /// 删除回调
    std::function<void( AI_ATTACHMENT_CARD* )> onRemove;

private:
    void onRemoveClick( wxCommandEvent& );
    void onPaint( wxPaintEvent& );
    void onMouseEnter( wxMouseEvent& );
    void onMouseLeave( wxMouseEvent& );

    AI_ATTACHMENT m_attachment;
    bool m_hover = false;
};
```

### 4.2 AI_ATTACHMENT_AREA（附件待发送区）

**职责**：管理所有待发送附件卡片，支持添加/删除/遍历

```cpp
class AI_ATTACHMENT_AREA : public wxScrolledWindow
{
public:
    AI_ATTACHMENT_AREA( wxWindow* aParent );

    /// 添加附件（从文件路径）
    bool AddFile( const wxString& aFilePath );

    /// 添加附件（从剪贴板图片）
    bool AddFromClipboard();

    /// 添加附件（从 wxImage）
    bool AddImage( const wxImage& aImage, const wxString& aName = "screenshot.png" );

    /// 获取所有附件
    const std::vector<AI_ATTACHMENT>& GetAttachments() const { return m_attachments; }

    /// 清空所有附件
    void Clear();

    /// 是否为空
    bool IsEmpty() const { return m_attachments.empty(); }

    /// 附件数量
    size_t Count() const { return m_attachments.size(); }

private:
    void removeCard( AI_ATTACHMENT_CARD* aCard );
    void rebuildLayout();

    std::vector<AI_ATTACHMENT> m_attachments;
    std::vector<AI_ATTACHMENT_CARD*> m_cards;
    wxWrapSizer* m_wrapSizer;  // 自动换行布局
};
```

### 4.3 AI_INPUT_COMPOSER（输入组合区 - 核心）

**职责**：整合附件区、输入框、工具栏，处理粘贴、发送逻辑

```cpp
class AI_INPUT_COMPOSER : public wxPanel
{
public:
    AI_INPUT_COMPOSER( wxWindow* aParent );

    /// 获取输入文本
    wxString GetText() const;

    /// 设置输入文本
    void SetText( const wxString& aText );

    /// 获取所有附件
    const std::vector<AI_ATTACHMENT>& GetAttachments() const;

    /// 清空输入和附件
    void ClearAll();

    /// 启用/禁用输入
    void EnableInput( bool aEnable );

    /// 设置模型列表
    void SetModels( const wxArrayString& aModels, int aSelected = 0 );

    /// 获取当前选中模型索引 (-1 = Auto)
    int GetSelectedModel() const;

    /// 设置生成中状态（显示中断按钮）
    void SetGenerating( bool aGenerating );

    // === 事件回调 ===
    std::function<void()> onSend;           // 点击发送
    std::function<void()> onInterrupt;      // 点击中断
    std::function<void(int)> onModelChange; // 模型切换
    std::function<void()> onAttachmentAdd;  // 添加了附件

private:
    void onSendClick( wxCommandEvent& );
    void onInterruptClick( wxCommandEvent& );
    void onModelSelect( wxCommandEvent& );
    void onAttachClick( wxCommandEvent& );
    void onScreenshotClick( wxCommandEvent& );
    void onPaste( wxClipboardEvent& );      // 捕获粘贴
    void onTextEnter( wxCommandEvent& );
    void onTextChanged( wxCommandEvent& );  // 自适应高度

    /// 处理剪贴板数据
    bool handleClipboardData();

    /// 调整输入框高度
    void adjustInputHeight();

    AI_ATTACHMENT_AREA* m_attachmentArea;
    wxTextCtrl*         m_textInput;
    wxPanel*            m_toolbar;
    wxButton*           m_attachBtn;
    wxButton*           m_screenshotBtn;
    wxToggleButton*     m_quickModeBtn;     // 速通模式
    wxChoice*           m_modelChoice;
    wxButton*           m_interruptBtn;
    wxButton*           m_sendBtn;

    int m_minInputHeight;
    int m_maxInputHeight;
    bool m_isGenerating;
};
```

### 4.4 对 AI_CHAT_PANEL 的改造

将现有的输入区替换为 `AI_INPUT_COMPOSER`，并调整相关逻辑：

```cpp
// 现有代码（需替换）:
wxTextCtrl* m_input;
wxButton *m_sendBtn, *m_uploadBtn;
wxChoice* m_modelChoice;
std::vector<wxString> m_images;

// 改为:
AI_INPUT_COMPOSER* m_composer;

// 发送时获取附件:
void AI_CHAT_PANEL::onSend( wxCommandEvent& )
{
    wxString text = m_composer->GetText();
    const auto& attachments = m_composer->GetAttachments();

    // 从 attachments 中提取图片 base64
    std::vector<wxString> images;
    for( const auto& att : attachments )
    {
        if( att.type == AI_ATTACHMENT_TYPE::IMAGE )
            images.push_back( att.base64Data );
    }

    // ... 发送逻辑

    m_composer->ClearAll();
}
```

---

## 五、关键交互流程

### 5.1 粘贴图片流程

```
用户 Ctrl+V
    ↓
AI_INPUT_COMPOSER::onPaste()
    ↓
检查剪贴板内容
    ├─ 是图片 → AddImage() → 创建 AI_ATTACHMENT_CARD
    ├─ 是文件 → AddFile() → 创建 AI_ATTACHMENT_CARD
    └─ 是文本 → 正常粘贴到输入框
    ↓
触发 onAttachmentAdd 回调
```

### 5.2 发送流程

```
点击发送 / Enter
    ↓
获取文本 + 附件列表
    ↓
有内容？→ 否 → 返回
    ↓
是
    ↓
添加用户气泡（包含文本+附件预览）
    ↓
清空输入区
    ↓
SetGenerating(true) → 显示中断按钮
    ↓
调用 sendToLlm( text, images )
```

### 5.3 中断流程

```
点击中断按钮
    ↓
设置 m_interrupted = true
    ↓
worker 线程检测到中断标志 → 终止请求
    ↓
onDone 中处理中断状态
    ↓
SetGenerating(false) → 恢复发送按钮
```

---

## 六、模型切换设计

### 6.1 模型选择器位置调整

**现状**：模型选择器在顶部 Header 栏
**建议**：移到底部工具栏右侧（靠近发送按钮，更符合操作习惯）

### 6.2 Auto 模式逻辑

```cpp
int ai_resolve_profile( const AI_SETTINGS& aSettings, bool aHasImage,
                        bool aIsQuickMode /* 新增 */ )
{
    // 速通模式 → 优先选择 fast/cheaper 模型
    if( aIsQuickMode )
    {
        // 找标记为 fast 的模型，或默认第一个
    }

    // 有图片 → 找支持 vision 的模型
    if( aHasImage )
    {
        // 找支持视觉的模型
    }

    // 复杂任务 → 选最强模型
    // ...
}
```

### 6.3 模型列表数据结构扩展

```cpp
struct AI_PROFILE
{
    wxString name;        // 显示名称（如 "GPT-4o"）
    wxString model;       // 模型 ID
    wxString endpoint;
    wxString apiKey;
    bool supportsVision;  // 是否支持图片
    bool isFast;          // 是否为快速模型（速通模式用）
    int maxTokens;
};
```

---

## 七、实施步骤

### Phase 1: 核心功能（P0）
1. ✅ 创建 `AI_ATTACHMENT` 数据结构
2. ✅ 实现 `AI_ATTACHMENT_CARD` 组件
3. ✅ 实现 `AI_ATTACHMENT_AREA` 附件区
4. ✅ 实现 `AI_INPUT_COMPOSER` 输入组合区
5. ✅ 支持粘贴上传图片
6. ✅ 集成到 `AI_CHAT_PANEL`
7. ✅ 模型选择器移到底部工具栏

### Phase 2: 增强功能（P1）
1. 中断生成功能
2. 输入框多行自适应高度
3. 截图功能（调用系统截图工具或 wxWidgets 截图）
4. 速通模式开关

### Phase 3: 进阶功能（P2-P3）
1. 拖拽文件上传
2. 图片预览（点击放大）
3. 语音输入（需集成语音识别 SDK）
4. 文件类型图标美化

---

## 八、wxWidgets 技术要点

### 8.1 捕获 wxTextCtrl 的粘贴事件

```cpp
// 方法：继承 wxTextCtrl，重写 OnPaste
class AI_TEXT_CTRL : public wxTextCtrl
{
protected:
    void OnPaste( wxClipboardEvent& event ) override
    {
        // 先检查剪贴板是否有图片/文件
        if( wxTheClipboard->Open() )
        {
            if( wxTheClipboard->IsSupported( wxDF_BITMAP ) )
            {
                // 处理图片粘贴
                // ... 通知父窗口
                wxTheClipboard->Close();
                return; // 不继续默认粘贴
            }
            wxTheClipboard->Close();
        }
        event.Skip(); // 继续默认文本粘贴
    }
};
```

### 8.2 多行输入框自适应高度

```cpp
void AI_INPUT_COMPOSER::adjustInputHeight()
{
    wxTextCtrl* tc = m_textInput;
    int lineHeight = tc->GetCharHeight();
    int numLines = tc->GetNumberOfLines();
    int newHeight = numLines * lineHeight + 10; // + padding

    newHeight = wxMax( m_minInputHeight, wxMin( newHeight, m_maxInputHeight ) );

    // 用 SetMinSize + Layout 调整
    tc->SetMinSize( wxSize( -1, newHeight ) );
    Layout();
}
```

### 8.3 截图功能

```cpp
// 方案1：使用 wxWidgets 截屏
wxBitmap AI_INPUT_COMPOSER::takeScreenshot()
{
    wxDisplay display( wxDisplay::GetFromWindow( this ) );
    wxRect rect = display.GetGeometry();
    wxScreenDC screenDC;
    wxBitmap bitmap( rect.width, rect.height );
    wxMemoryDC memDC( bitmap );
    memDC.Blit( 0, 0, rect.width, rect.height, &screenDC, rect.x, rect.y );
    return bitmap;
}

// 方案2：调用系统截图工具（Windows: SnippingTool, Linux: scrot, etc.）
// 更灵活但跨平台复杂
```

### 8.4 中断 HTTP 请求

```cpp
// 在 KICAD_CURL_EASY 中增加中断支持
// 使用 CURLOPT_XFERINFOFUNCTION 定期检查中断标志

// 或更简单：设置一个原子标志，线程循环中检测
std::atomic<bool> m_interrupted;

// worker 线程中：
while( /* 读取数据 */ )
{
    if( m_interrupted.load() )
    {
        // 取消请求
        curl_easy_pause( handle, CURLPAUSE_RECV );
        break;
    }
}
```

---

## 九、与现有代码的集成点

### 9.1 修改文件清单

| 文件 | 修改内容 |
|------|---------|
| `common/ai/ai_chat_panel.h` | 新增 `AI_INPUT_COMPOSER` 成员，移除旧输入控件 |
| `common/ai/ai_chat_panel.cpp` | 重构 `initUI()` 中的输入区部分 |
| `common/ai/ai_chat_panel.h` 或新文件 | 新增 `AI_ATTACHMENT_CARD` 类 |
| `common/ai/ai_chat_panel.h` 或新文件 | 新增 `AI_ATTACHMENT_AREA` 类 |
| `common/ai/ai_chat_panel.h` 或新文件 | 新增 `AI_INPUT_COMPOSER` 类 |
| `common/ai/ai_settings.h` | 扩展 `AI_PROFILE` 结构体 |
| `common/ai/ai_settings.cpp` | 更新设置加载/保存逻辑 |
| `common/ai/ai_api_client.h` | 增加中断支持接口 |
| `common/ai/ai_api_client.cpp` | 实现中断逻辑 |

### 9.2 向后兼容

- `AI_CHAT_PANEL` 的公共 API 保持不变（`appendMsg`, `clearAll`, `showStatus` 等）
- 新增功能通过新方法暴露
- 旧的 `m_images` 向量内部迁移为 `AI_ATTACHMENT` 列表

---

## 十、总结

本次升级的核心价值：

1. **附件待发送区** — 解决"先看图再提问"的交互痛点，支持粘贴即上传
2. **模型选择优化** — 移到底部更顺手，Auto 模式更智能
3. **中断功能** — 提升用户体验，避免等待无用生成
4. **多行输入** — 支持复杂问题的输入

建议优先实现 Phase 1 的核心功能，预计改动量中等，可在现有架构上平滑升级。
