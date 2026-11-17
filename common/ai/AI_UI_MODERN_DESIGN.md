# KiCad AI 助手 UI 现代化优化方案

> 目标：对标现代 AI 聊天应用（如 ChatGPT、Claude、豆包），打造更精致、更专业的视觉体验。

---

## 一、当前 UI 分析

### 1.1 现有配色方案

| 元素 | 当前颜色 | 问题 |
|------|---------|------|
| 背景 | `#FFFFFF` 纯白 | 过于刺眼，缺乏层次感 |
| 顶栏 | `#F5F5F5` 浅灰 | 与背景区分度不够 |
| 用户气泡 | `#DCEDF5` 浅蓝 | 对比度低，不够突出 |
| AI 气泡 | `#F5F5F5` 浅灰 | 与背景接近，视觉层级混乱 |
| 强调色 | `#4285F4` Google蓝 | 过于普遍，缺乏品牌个性 |
| 文本 | `#1E1E1E` 深黑 | 对比度太强，阅读疲劳 |

### 1.2 现有问题总结

- **缺乏深度**：所有元素都是平面的，没有阴影/层次
- **对比度问题**：气泡和背景区分度低
- **圆角过小**：气泡圆角不够圆润
- **按钮样式单调**：纯纯色填充，无悬停效果
- **没有过渡动画**：交互生硬
- **头像简陋**：简单的绿色/蓝色圆点

---

## 二、现代 UI 设计方案

### 2.1 新配色方案

```
┌─────────────────────────────────────────────────────────────┐
│                    主色调系 (Primary)                      │
├─────────────┬──────────┬──────────────────────────────────┤
│ 元素         │ 颜色     │ 说明                              │
├─────────────┼──────────┼──────────────────────────────────┤
│ 背景        │ #F8FAFC  │ 极浅的冷灰色，护眼不刺眼           │
│ 顶栏        │ #FFFFFF  │ 纯白顶栏，与内容区分               │
│ 顶栏阴影    │ 0 2px 8px rgba(0,0,0,0.04) │ 细微阴影分隔 │
│ 用户气泡    │ #4F46E5  │ 靛蓝色（现代专业感）               │
│ AI 气泡     │ #FFFFFF  │ 纯白气泡，带边框                  │
│ 气泡边框    │ #E2E8F0  │ 浅灰边框，区分气泡与背景          │
│ 强调色      │ #4F46E5  │ 统一靛蓝，替代 Google 蓝          │
│ 文字主色    │ #1E293B  │ 深灰而非纯黑，更柔和             │
│ 文字辅助色  │ #64748B  │ 中等灰，用于次要文字             │
│ 文字弱化色  │ #94A3B8  │ 浅灰，用于提示/状态             │
└─────────────┴──────────┴──────────────────────────────────┘

┌─────────────────────────────────────────────────────────────┐
│                    状态色系 (Status)                       │
├─────────────┬──────────┬──────────────────────────────────┤
│ 元素         │ 颜色     │ 说明                              │
├─────────────┼──────────┼──────────────────────────────────┤
│ 成功        │ #10B981  │ 翠绿色                            │
│ 警告        │ #F59E0B  │ 琥珀色                            │
│ 错误        │ #EF4444  │ 红色                              │
│ 信息        │ #3B82F6  │ 蓝色                              │
└─────────────┴──────────┴──────────────────────────────────┘
```

### 2.2 布局规范

```
┌─────────────────────────────────────────────────┐
│ 顶栏 (48px)                                    │
│  ┌─────────────┬─────────────────┬─────────┐   │
│  │ 标题        │ 空白            │ 按钮区  │   │
│  └─────────────┴─────────────────┴─────────┘   │
│  ↓ 8px 阴影                                      │
├─────────────────────────────────────────────────┤
│ 对话区 (可滚动)                                 │
│                                                 │
│   用户气泡                                       │
│   ┌──────────────────────────────┐               │
│   │   文字内容                    │ ← 最大宽度 60%│
│   └──────────────────────────────┘               │
│                        ↑ 16px 间距               │
│   AI 气泡                                        │
│   ┌──────────────────────────────┐               │
│   │   文字内容                    │ ← 最大宽度 70%│
│   └──────────────────────────────┘               │
│                        ↑ 16px 间距               │
├─────────────────────────────────────────────────┤
│ 状态栏 (24px)                                   │
│  ↓ 8px                                          │
├─────────────────────────────────────────────────┤
│ 输入区 (自适应高度)                              │
│  ┌──────────────────────────────────────────┐   │
│  │ 附件待发送区 (有附件时显示)               │   │
│  │  ┌──────┐ ┌──────┐                      │   │
│  │  │ 卡片 │ │ 卡片 │                      │   │
│  │  └──────┘ └──────┘                      │   │
│  └──────────────────────────────────────────┘   │
│  ┌──────────────────────────────────────────┐   │
│  │ 输入框 (圆角 + 边框 + 聚焦状态)          │   │
│  └──────────────────────────────────────────┘   │
│  ┌──────────────────────────────────────────┐   │
│  │ [+] 附件   Auto/模型   [停止]/[发送]    │   │
│  └──────────────────────────────────────────┘   │
└─────────────────────────────────────────────────┘
```

### 2.3 组件设计细节

#### 2.3.1 气泡设计

**用户气泡（靛蓝色）**：
- 背景：`#4F46E5` 纯色填充
- 文字：`#FFFFFF` 白色
- 圆角：`18px 18px 4px 18px`（右上角平直，模拟指向）
- 阴影：`0 4px 12px rgba(79, 70, 229, 0.25)`
- 最大宽度：容器宽度的 60%

**AI 气泡（白色边框）**：
- 背景：`#FFFFFF` 白色
- 边框：`1px solid #E2E8F0`
- 文字：`#1E293B` 深灰
- 圆角：`18px 18px 18px 4px`（左下角平直）
- 阴影：`0 2px 8px rgba(0, 0, 0, 0.04)`
- 最大宽度：容器宽度的 70%

#### 2.3.2 头像设计

**AI 头像**：
- 圆形，直径 36px
- 背景：渐变 `linear-gradient(135deg, #6366F1 0%, #8B5CF6 100%)`
- 图标：白色机器人/闪电形状
- 边框：`2px solid #FFFFFF`
- 阴影：`0 2px 4px rgba(0, 0, 0, 0.1)`

**用户头像**：
- 圆形，直径 36px
- 背景：渐变 `linear-gradient(135deg, #3B82F6 0%, #1D4ED8 100%)`
- 图标：白色用户形状
- 边框：`2px solid #FFFFFF`
- 阴影：`0 2px 4px rgba(0, 0, 0, 0.1)`

#### 2.3.3 按钮设计

**主按钮（发送）**：
- 背景：`#4F46E5`
- 悬停：`#4338CA`（加深 5%）
- 文字：`#FFFFFF`
- 圆角：`8px`
- 阴影：`0 2px 8px rgba(79, 70, 229, 0.3)`
- 悬停阴影：`0 4px 12px rgba(79, 70, 229, 0.4)`
- 过渡：`all 0.2s ease`

**次按钮（附件/设置）**：
- 背景：`#F1F5F9`
- 悬停：`#E2E8F0`
- 文字：`#64748B`
- 悬停文字：`#475569`
- 圆角：`8px`
- 过渡：`all 0.2s ease`

**危险按钮（停止）**：
- 背景：`#EF4444`
- 悬停：`#DC2626`
- 文字：`#FFFFFF`
- 圆角：`8px`
- 阴影：`0 2px 8px rgba(239, 68, 68, 0.3)`

#### 2.3.4 输入框设计

**常态**：
- 背景：`#FFFFFF`
- 边框：`1px solid #E2E8F0`
- 圆角：`12px`
- 文字：`#1E293B`
- 占位符：`#94A3B8`

**聚焦态**：
- 边框：`2px solid #4F46E5`
- 阴影：`0 0 0 3px rgba(79, 70, 229, 0.1)`
- 过渡：`all 0.2s ease`

**多行自适应**：
- 最小高度：36px
- 最大高度：140px
- 行高：1.5

#### 2.3.5 附件卡片设计

**常态**：
- 背景：`#FFFFFF`
- 边框：`1px solid #E2E8F0`
- 圆角：`10px`
- 阴影：`0 1px 4px rgba(0, 0, 0, 0.04)`

**悬停态**：
- 边框：`1px solid #CBD5E1`
- 阴影：`0 2px 8px rgba(0, 0, 0, 0.08)`
- 背景：`#F8FAFC`

**删除按钮**：
- 圆形，直径 20px
- 背景：`#E2E8F0`
- 悬停：`#EF4444`（红色）
- 图标：`×` 白色
- 过渡：`all 0.2s ease`

---

## 三、wxWidgets 实现方案

### 3.1 颜色定义

```cpp
// 主色调系
static const wxColour C_BG( 248, 250, 252 );          // #F8FAFC
static const wxColour C_HEADER_BG( 255, 255, 255 );   // #FFFFFF
static const wxColour C_USER_BUBBLE( 79, 70, 229 );    // #4F46E5
static const wxColour C_AI_BUBBLE( 255, 255, 255 );    // #FFFFFF
static const wxColour C_BUBBLE_BORDER( 226, 232, 240 ); // #E2E8F0
static const wxColour C_ACCENT( 79, 70, 229 );        // #4F46E5
static const wxColour C_ACCENT_HOVER( 67, 56, 202 );   // #4338CA

// 文字色系
static const wxColour C_TEXT( 30, 41, 59 );           // #1E293B
static const wxColour C_TEXT_SUBTLE( 100, 116, 139 ); // #64748B
static const wxColour C_TEXT_MUTED( 148, 163, 184 );  // #94A3B8
static const wxColour C_TEXT_WHITE( 255, 255, 255 );  // #FFFFFF

// 状态色系
static const wxColour C_SUCCESS( 16, 185, 129 );      // #10B981
static const wxColour C_WARNING( 245, 158, 11 );      // #F59E0B
static const wxColour C_ERROR( 239, 68, 68 );         // #EF4444
static const wxColour C_INFO( 59, 130, 246 );         // #3B82F6

// 按钮色系
static const wxColour C_BTN_SECONDARY( 241, 245, 249 ); // #F1F5F9
static const wxColour C_BTN_SECONDARY_HOVER( 226, 232, 240 ); // #E2E8F0
```

### 3.2 气泡绘制优化

```cpp
void AI_CHAT_BUBBLE::onPaint( wxPaintEvent& )
{
    wxAutoBufferedPaintDC dc( this );
    wxRect r = GetClientRect();

    // 气泡背景和阴影
    if( m_isUser )
    {
        // 用户气泡：靛蓝色填充，向右对齐
        dc.SetBrush( wxBrush( C_USER_BUBBLE ) );
        dc.SetPen( *wxTRANSPARENT_PEN );
        // 绘制圆角矩形（右上角平直）
        dc.DrawRoundedRectangle( r.x, r.y, r.width, r.height, 18 );
        // 手动绘制右上角的直角
        dc.SetPen( wxPen( C_USER_BUBBLE, 1 ) );
        dc.DrawLine( r.x + r.width - 18, r.y, r.x + r.width, r.y );
        dc.DrawLine( r.x + r.width, r.y, r.x + r.width, r.y + 18 );
    }
    else
    {
        // AI 气泡：白色背景 + 边框
        dc.SetBrush( wxBrush( C_AI_BUBBLE ) );
        dc.SetPen( wxPen( C_BUBBLE_BORDER, 1 ) );
        dc.DrawRoundedRectangle( r.x, r.y, r.width, r.height, 18 );
        // 手动绘制左下角的直角
        dc.DrawLine( r.x, r.y + r.height - 18, r.x, r.y + r.height );
        dc.DrawLine( r.x, r.y + r.height, r.x + 18, r.y + r.height );
    }

    // 绘制文字
    dc.SetTextForeground( m_isUser ? C_TEXT_WHITE : C_TEXT );
    dc.SetFont( wxFont( 13, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    dc.DrawText( m_text, r.x + 16, r.y + 12 );
}
```

### 3.3 头像绘制优化

```cpp
void AI_CHAT_BUBBLE::drawAvatar( wxDC& dc, const wxRect& aRect )
{
    int size = 36;
    wxPoint center( aRect.x + aRect.width / 2, aRect.y + aRect.height / 2 );
    int radius = size / 2;

    // 绘制渐变背景
    wxGradientBrush gradBrush(
        center,
        m_isUser ? wxColour(59, 130, 246) : wxColour(99, 102, 241),  // 起点色
        wxPoint(center.x + radius, center.y + radius),
        m_isUser ? wxColour(29, 78, 216) : wxColour(139, 92, 246)   // 终点色
    );

    dc.SetBrush( gradBrush );
    dc.SetPen( wxPen( C_HEADER_BG, 2 ) ); // 白色边框
    dc.DrawCircle( center, radius );

    // 绘制图标（简化版）
    dc.SetTextForeground( C_TEXT_WHITE );
    dc.SetFont( wxFont( 16, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );
    wxString icon = m_isUser ? wxT( "👤" ) : wxT( "🤖" );
    int tw, th;
    dc.GetTextExtent( icon, &tw, &th );
    dc.DrawText( icon, center.x - tw/2, center.y - th/2 );
}
```

### 3.4 按钮样式优化

```cpp
// 创建主按钮
wxButton* createPrimaryButton( wxWindow* parent, const wxString& label )
{
    auto* btn = new wxButton( parent, wxID_ANY, label,
                              wxDefaultPosition, wxDefaultSize,
                              wxBORDER_NONE );
    btn->SetBackgroundColour( C_ACCENT );
    btn->SetForegroundColour( C_TEXT_WHITE );
    btn->SetFont( wxFont( 10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD ) );

    // 设置圆角（需要自定义绘制或平台特定）
    // wxWidgets 默认不支持圆角按钮，需要自定义绘制

    // 绑定悬停事件
    btn->Bind( wxEVT_ENTER_WINDOW, [btn]( wxMouseEvent& ) {
        btn->SetBackgroundColour( C_ACCENT_HOVER );
        btn->Refresh();
    });
    btn->Bind( wxEVT_LEAVE_WINDOW, [btn]( wxMouseEvent& ) {
        btn->SetBackgroundColour( C_ACCENT );
        btn->Refresh();
    });

    return btn;
}
```

### 3.5 输入框样式优化

```cpp
// 自定义输入框（带聚焦状态）
class AI_TEXT_CTRL : public wxTextCtrl
{
public:
    AI_TEXT_CTRL( wxWindow* parent, wxWindowID id, const wxString& value )
        : wxTextCtrl( parent, id, value, wxDefaultPosition, wxDefaultSize,
                      wxTE_PROCESS_ENTER | wxTE_MULTILINE | wxBORDER_NONE )
    {
        SetBackgroundColour( C_HEADER_BG );
        SetForegroundColour( C_TEXT );

        // 绑定聚焦事件
        Bind( wxEVT_SET_FOCUS, [this]( wxFocusEvent& ) {
            m_hasFocus = true;
            Refresh();
        });
        Bind( wxEVT_KILL_FOCUS, [this]( wxFocusEvent& ) {
            m_hasFocus = false;
            Refresh();
        });
    }

    void OnPaint( wxPaintEvent& ) override
    {
        wxAutoBufferedPaintDC dc( this );
        wxRect r = GetClientRect();

        // 绘制背景和边框
        dc.SetBrush( wxBrush( C_HEADER_BG ) );
        dc.SetPen( wxPen( m_hasFocus ? C_ACCENT : C_BUBBLE_BORDER, m_hasFocus ? 2 : 1 ) );
        dc.DrawRoundedRectangle( r, 12 );

        // 如果有聚焦，绘制外发光效果
        if( m_hasFocus )
        {
            dc.SetPen( wxPen( wxColour(79, 70, 229, 30), 3 ) );
            dc.DrawRoundedRectangle( r.x - 1, r.y - 1, r.width + 2, r.height + 2, 13 );
        }

        // 绘制文字（调用基类）
        // ... 需要手动处理文字绘制
    }

private:
    bool m_hasFocus = false;
};
```

---

## 四、实施步骤

### Phase 1: 配色方案升级（P0）

| 文件 | 修改内容 |
|------|---------|
| `ai_chat_panel.cpp` | 更新所有颜色常量为新配色 |
| `ai_input_composer.cpp` | 更新输入区颜色常量 |

### Phase 2: 气泡样式升级（P0）

| 文件 | 修改内容 |
|------|---------|
| `ai_chat_panel.cpp` | 重写 `AI_CHAT_BUBBLE::onPaint()` 方法 |
| `ai_chat_panel.cpp` | 添加头像渐变绘制 |
| `ai_chat_panel.cpp` | 添加气泡阴影效果 |

### Phase 3: 按钮和输入框升级（P1）

| 文件 | 修改内容 |
|------|---------|
| `ai_input_composer.cpp` | 按钮悬停效果 |
| `ai_input_composer.cpp` | 输入框聚焦状态 |
| `ai_input_composer.cpp` | 附件卡片样式升级 |

### Phase 4: 动画过渡（P2）

| 文件 | 修改内容 |
|------|---------|
| `ai_chat_panel.cpp` | 气泡淡入动画 |
| `ai_input_composer.cpp` | 按钮/卡片过渡效果 |

---

## 五、设计对比

### 当前设计 vs 现代设计

```
当前：
┌─────────────────────────────────────┐
│  AI 助手 [设置] [清空]              │ ← 浅灰背景
├─────────────────────────────────────┤
│                                     │
│    你是谁                           │ ← 浅蓝气泡，小圆角
│                                     │
│  AI: 我是...                        │ ← 浅灰气泡，无区分
│                                     │
├─────────────────────────────────────┤
│  [输入框] [发送]                    │ ← 简单边框
└─────────────────────────────────────┘

现代：
┌─────────────────────────────────────┐
│  AI 助手 [模板] [设置] [清空]       │ ← 白色背景，阴影分隔
├─────────────────────────────────────┤
│                                     │
│  🤖 AI: 我是你的设计助手...         │ ← 白色气泡，圆角，边框
│                                     │
│  👤 你是谁                          │ ← 靛蓝气泡，白色文字
│                                     │
├─────────────────────────────────────┤
│  ┌─────────────────────────────┐    │
│  │ 输入问题...                 │    │ ← 圆角输入框
│  └─────────────────────────────┘    │
│  [+] 附件   Auto   [发送]           │ ← 主按钮带阴影
└─────────────────────────────────────┘
```

---

## 六、总结

本次优化的核心价值：

1. **视觉层次**：通过背景色、边框、阴影建立清晰的视觉层级
2. **现代感**：更大的圆角、渐变头像、柔和配色
3. **交互反馈**：按钮悬停效果、输入框聚焦状态
4. **品牌一致性**：统一的靛蓝色调，专业感更强

建议优先实施 Phase 1 和 Phase 2，这两个阶段改动量不大但视觉提升最明显。