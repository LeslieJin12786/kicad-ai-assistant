# KiCad - PCB EDA Application

Fork of [KiCad](https://www.kicad.org/) with built-in AI Assistant features on branch `ai-assistant-dev`.

## Tech Stack

- **Language**: C++20
- **GUI**: wxWidgets 3.2 (wxMSW on Windows)
- **Build**: CMake 4.3 + Ninja
- **JSON**: nlohmann/json (thirdparty)
- **HTTP**: libcurl via `KICAD_CURL_EASY` wrapper
- **Compilers**: GCC 16.1 (MSYS2 UCRT64 MinGW-w64) or MSVC
- **Platform**: Windows 11 x64 (primary), Linux/macOS supported upstream

## Directory Structure

```
kicad/
├── common/          # Shared code (curl wrapper, settings, base classes)
├── kicad/           # KiCad project manager + AI Assistant dialog
├── pcbnew/          # PCB editor + AI Layout Analysis dialog
│   ├── dialogs/     # Dialog implementations
│   ├── tools/       # Tool actions (board inspection, etc.)
│   └── board.h      # Core BOARD data structure
├── eeschema/        # Schematic editor + AI Schematic Review dialog
│   ├── dialogs/     # Dialog implementations
│   ├── tools/       # Tool actions (sch_inspection, etc.)
│   └── schematic.h  # Core SCHEMATIC data structure
├── include/         # Public headers (board_design_settings, netinfo, etc.)
├── libs/kimath/     # Math library (geometry, polygon conversion)
├── thirdparty/      # Third-party dependencies
└── build-ucrt64/    # Current build directory (MSYS2 UCRT64 Debug)
```

## Build & Install

**Prerequisites**: MSYS2 UCRT64 environment with required packages.

```bash
# Open MSYS2 UCRT64 terminal, then:

# Build specific target
cd /d/kicadorigin/kicad/build-ucrt64
ninja _pcbnew.dll      # PCB editor DLL
ninja _eeschema.dll    # Schematic editor DLL
ninja pcbnew_kiface_objects   # Compile-only (no link)

# Strip + install (debug DLLs are ~4GB, stripped ~70MB)
strip -o /d/kicad-install/bin/_pcbnew.dll pcbnew/_pcbnew.dll
strip -o /d/kicad-install/bin/_eeschema.dll eeschema/_eeschema.dll

# Full install (may fail on missing eeschema.exe — edit cmake_install.cmake to skip)
cmake --install .

# Run
export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:/d/kicad-install/bin:$PATH"
/d/kicad-install/bin/kicad.exe
/d/kicad-install/bin/pcbnew.exe
```

## Key APIs for AI Features

### PCB (BOARD)
```cpp
// From pcbnew/board.h
aBoard->GetCopperLayerCount()          // Number of copper layers
aBoard->GetLayerName(layerId)          // Layer name string
aBoard->GetLayerType(layerId)          // LAYER_T enum
aBoard->ComputeBoundingBox()           // BOX2I board dimensions
aBoard->GetDesignSettings()            // BOARD_DESIGN_SETTINGS&
aBoard->Footprints()                   // FOOTPRINTS container (ref, value, pads, lib)
aBoard->Tracks()                       // TRACKS container (tracks + vias)
aBoard->Zones()                        // ZONES container
aBoard->GetNetInfo() / BeginNets()     // NETINFO_LIST iteration
aBoard->Markers()                      // DRC markers
pcbIUScale.IUTomm(iu)                  // IU to mm conversion (1 IU = 1 nm in pcbnew)
```

### Schematic (SCHEMATIC)
```cpp
// From eeschema/schematic.h, sch_symbol.h, sch_pin.h
sch.Schematic().Hierarchy()            // SCH_SHEET_LIST (iterate sheets)
sheetPath.LastScreen()                 // SCH_SCREEN for current sheet
screen->Items()                        // EE_RTREE of SCH_ITEMs
sym->GetField(FIELD_T::REFERENCE)      // Reference ("R1", "U1")
sym->GetField(FIELD_T::VALUE)          // Value ("10K", "STM32")
sym->GetPins(&sheetPath)               // Pin list with sheet context
pin->GetDefaultNetName(sheetPath)      // Net name for a pin
pin->GetNumber() / GetName()           // Pin number and name
pin->GetElectricalTypeName()           // Pin type display name
```

## Coding Conventions

- **Style**: clang-format with `_clang-format` config (BasedOnStyle: LLVM)
- **Indentation**: 4 spaces
- **Naming**: UpperCamelCase for classes, snake_case for namespaces, `m_` prefix for members
- **I18N**: All user-facing strings wrapped in `_( "string" )` macro
- **Copyright**: GPL v2 with standard KiCad header block
- **Comments**: Doxygen-style `/** */` for classes and public methods
- **Assertions**: Use `wxCHECK`, `wxASSERT`, `assert()` for invariants
- **Dialogs**: Inherit from `DIALOG_SHIM`, call `finishDialogSettings()` at the end of constructor

## AI Feature Commands (Schematic Review)

Built-in commands in the conversational interface:
- `find <ref>` / `<ref>` — Component details with all pin connections
- `net <name>` — Net connectivity with all connected pins
- `pin <ref> <num>` — Single pin details
- `summary` / `help` — Schematic overview / command list
- Any other input → Sent to LLM API (if configured) with schematic context as system prompt

## Current Branch Status

`ai-assistant-dev` 已实现：
- KiCad 管理器的 AI Assistant 对话框（原型）
- PCB AI Layout Analysis：层叠/尺寸/设计规则/元件/网络/过孔/Zone/DRC + 几何坐标 + 网络间距计算
- Schematic AI Review：元件/引脚/网络 + 对话界面 + LLM + 流式输出 + 评审模板 + 知识库(PDF OCR)
- 共享 AI 基础设施：`common/ai/` (api_client, settings, review_templates, knowledge_base)
- Crash fix: degenerate chamfered shapes (shape_poly_set, convert_basic_shapes_to_polygon)

---

## 华秋 Copilot (kicad-mcp) 功能清单分析

华秋 Copilot 是基于 Python MCP (Model Context Protocol) 的 KiCad AI 助手，通过 KiCad IPC API 与编辑器交互。

### 架构概览

```
kicad-mcp/           # MCP Server (Python, FastMCP)
├── schematic_tools.py  # 原理图操作 (24个工具)
├── pcb_tools.py        # PCB 操作 (18个工具)
├── common_tools.py     # 通用操作 (zoom/pan/view)
├── kicad_client.py     # KiCad IPC HTTP 客户端
├── server.py           # FastMCP 服务入口
└── schema.py           # 数据模型

kicad-mcp-server/     # 遗留版本,已合并到 kicad-mcp

kicad-mcp-client/      # AI Agent 客户端 (Python)
├── mcp_client.py      # MCP 协议客户端
├── nng_server.py      # NNG 协议桥接
├── start_rec_send.py  # 录音/发送入口
└── mcp_agent.config.yaml  # 模型配置 (gpt-4o-mini)
```

### 已实现的 MCP 工具（30+ 个）

**原理图工具 (schematic_tools.py)**：
| 工具 | 功能 |
|------|------|
| `get_current_kicad_project` | 获取工程 XML 网表 |
| `generate_net_labels` | AI 自动生成网络标签 |
| `place_all_net_labels` | 批量放置网络标签 |
| `draw_multi_wires` | 批量绘制电气连线 |
| `draw_multi_buses` | 批量绘制总线 |
| `create_local_label` | 创建局部标签 |
| `create_global_label` | 创建全局标签 |
| `create_hier_label` | 创建层次标签 |
| `create_class_label` | 创建类别标签 |
| `create_textbox` / `create_common_text` | 创建文本框/注释 |
| `create_table` | 创建表格 |
| `create_hier_sheet` | 创建层次图纸 |
| `query_symbol_pin` | 查询元件引脚信息 |
| `query_symbol_library` | 查询符号库 |
| `place_symbol` | 放置元件 |
| `move_symbol` / `rotate_symbol` | 移动/旋转元件 |
| `modify_symbol_value` / `modify_symbol_reference` | 修改元件值/位号 |
| `create_symbol_library` / `create_symbol_pin` | 创建符号库/引脚 |
| `importNonKicadSchematic` | 导入非 KiCad 格式 |
| `importVectorGraphicsFile` | 导入矢量图形 |
| `exportNetlist` | 导出网表 |
| `runERCCheck` | 运行 ERC |
| `showSpiceSimulator` | 打开 SPICE 仿真 |
| `openSchematicSetupDlg` | 原理图设置 |
| `openSymbolLibraryBrowser` | 符号库浏览器 |
| `showBusSyntaxHelp` | 总线语法帮助 |

**PCB 工具 (pcb_tools.py)**：
| 工具 | 功能 |
|------|------|
| `create_pcb_track` | 创建走线 |
| `create_pcb_via` | 创建过孔 |
| `create_pcb_pad` / `move_pcb_pad` | 创建/移动焊盘 |
| `rotate_pcb_pad` | 旋转焊盘 |
| `modify_pcb_pad_number/size/drill_size/drill_shape` | 修改焊盘属性 |
| `set_pcb_pad_new_position` | 设置焊盘位置 |
| `query_pcb_layer_names` | 查询层名称 |
| `query_pcb_all_footprint_info` | 查询所有封装信息 |
| `query_pcb_footprint_info` | 查询指定封装 |
| `move_pcb_footprint` / `rotate_pcb_footprint` | 移动/旋转封装 |
| `modify_pcb_footprint_reference` | 修改封装位号 |
| `set_pcb_footprint_position` | 设置封装位置 |

**通用工具 (common_tools.py)**：
| 工具 | 功能 |
|------|------|
| `queryCurrentFrameType` | 查询当前编辑器类型 |
| `zoom_to_fit` / `zoom_in` / `zoom_out` | 缩放控制 |
| `pan_view` | 平移视图 |
| `draw_circle/arc/bezier/rectangle` | 绘制图形 |

### 华秋 Copilot 的技术架构特点

1. **MCP 协议**：通过 Python FastMCP 暴露工具，LLM Agent 自动选择和调用
2. **KiCad IPC API**：HTTP POST 到 localhost 的 KiCad SDK 端点
3. **TypeChat 验证**：使用 TypeChat 做 LLM 输出结构化验证
4. **NNG 协议**：client 端用 NNG (Nanomsg Next Gen) 做进程间通信
5. **模型**：默认使用 `gpt-4o-mini`，通过 OpenAI API

---

## DeepSeek-V4-Pro 多模态能力分析

### 结论：✅ DeepSeek-V4-Pro 支持多模态

根据官方文档和社区验证，`deepseek-v4-pro` **支持图像输入**，使用 OpenAI 兼容格式。

### API 调用格式

```
POST https://api.deepseek.com/v1/chat/completions
```

```json
{
  "model": "deepseek-v4-pro",
  "messages": [{
    "role": "user",
    "content": [
      { "type": "image_url", "image_url": { "url": "data:image/jpeg;base64,/9j/4AAQ..." } },
      { "type": "text", "text": "请分析这张电路图" }
    ]
  }]
}
```

### 图片要求

| 参数 | 限制 |
|------|------|
| 格式 | JPEG, PNG, WEBP |
| 大小 | ≤ 4MB (Base64 后 ~5.3MB) |
| 分辨率 | ≤ 4096px |
| 数量 | 最多 4 张/请求 |
| 编码 | Base64 Data URL (`data:image/jpeg;base64,...`) |
| Token 消耗 | 512×512 ≈ 800-1500 visual tokens |

### 注意

- `deepseek-v4-flash` 和 `deepseek-v3` **不**支持图像
- `content` 数组中**图片在前、文本在后**
- 还支持 PDF/视频通过 `deepseek-ocr-2` 和专用端点

### 模型切换机制设计

我们已有 `ai_settings.cpp` 存储 endpoint/model/key。图片识别模型可独立配置：

```json
{
  "endpoint": "https://api.deepseek.com/v1/chat/completions",
  "model": "deepseek-v4-pro",
  "api_key": "...",
  "vision_endpoint": "https://api.openai.com/v1/chat/completions",
  "vision_model": "gpt-4o",
  "vision_api_key": "..."
}
```

- `vision_model` 为空 → 使用主模型（DeepSeek V4 Pro 已支持）
- `vision_model` 设为 `gpt-4o` → 切到 OpenAI 处理图像
- 配置界面增加 Vision 相关字段

---

## 交互式窗口实现方案

### 华秋 Copilot 的 UI 方式

华秋 Copilot 使用**外部进程**模式：
- MCP Server 通过 `stdio` 与 AI Client 通信
- AI Client 是独立的 Python 进程
- 用户通过 Claude Code / VS Code / Cherry Studio 等外部工具交互
- UI 由外部工具的 WebView/终端提供

### 我们的实现方案：嵌入 KiCad wxWidgets 窗口

```
┌──────────────────────────────────────┐
│ KiCad 主窗口 (wxFrame)             │
│  ┌───────────────────────────────┐  │
│  │ 编辑区 (Schematic / PCB)     │  │
│  │                               │  │
│  │                 ┌──────────┐  │  │
│  │                 │ AI 助手  │  │  │
│  │                 │ 侧边栏   │  │  │
│  │                 │ (wxPanel)│  │  │
│  │                 │          │  │  │
│  │                 │ 对话历史 │  │  │
│  │                 │ 输入框   │  │  │
│  │                 │ [📎上传]│  │  │
│  │                 └──────────┘  │  │
│  └───────────────────────────────┘  │
└──────────────────────────────────────┘
```

### 技术选型

| 组件 | 技术 | 理由 |
|------|------|------|
| 窗口容器 | `wxAuiNotebook` / `wxPanel` dockable | 可停靠/浮动/关闭，原生 wxWidgets |
| 对话显示 | `wxRichTextCtrl` | 支持文字格式、图片内嵌显示 |
| 图片上传 | `wxFileDialog` → C++ 压缩 → Base64 | 复用现有的图片处理能力 |
| Markdown 渲染 | 简易 wxTE_RICH2 格式化 | 避免引入 WebView 的重量级依赖 |
| LLM 通信 | `KICAD_CURL_EASY` (已有) | 同当前 API 客户端 |
| 流式输出 | `wxTimer` + `std::thread` (已有) | 同当前实现 |
| 上下文管理 | 共享 `AI_API_CLIENT` | 同当前实现 |

### 关键实现步骤

1. 创建 `common/ai/ai_chat_panel.h/.cpp` — 可复用的聊天面板组件
2. 改造 `kicad/dialogs/dialog_ai_assistant` — 嵌入聊天面板 + MCP 工具调用路由
3. 注册侧边栏 dockable panel 到 Schematic Editor 和 PCB Editor
4. 实现图片上传 + 压缩 + Base64 编码链

---

## 图片识别完整技术方案

### 流程图

```
用户选择图片 (wxFileDialog)
    │
    ▼
C++ 加载 & 压缩
  - wxImage::Rescale() → max 1024px
  - 格式检测 (JPEG/PNG/WEBP)
    │
    ▼
Base64 编码
  - wxMemoryBuffer → base64_encode()
  - 生成 Data URL: "data:image/jpeg;base64,..."
    │
    ▼
构建多模态 OpenAI 请求
  - content[] 数组: [image_url, text]
  - 用户文本放在图片之后
    │
    ▼
发送到 API (model 取决于配置)
  - DeepSeek V4 Pro: /v1/chat/completions
  - GPT-4o 备选: /v1/chat/completions
    │
    ▼
流式接收 & 显示回复
```

### 代码架构

```cpp
// common/ai/ai_image_utils.h
namespace AI_IMAGE {
    wxString imageToBase64DataUrl( const wxString& aPath, int aMaxWidth=1024 );
    bool     isValidImage( const wxString& aPath );
    wxString getMimeType( const wxString& aPath );
}

// common/ai/ai_api_client.h 新增:
class AI_API_CLIENT {
    // 已有: callBlocking(), callStreaming()
    // 新增:
    wxString callVision( const wxString& aUserText,
                         const std::vector<wxString>& aImageDataUrls );
};
```

### 图片压缩策略

| 原始分辨率 | 压缩后 | 方法 |
|-----------|--------|------|
| ≤ 1024px | 不压缩 | 直接使用 |
| 1024-2048px | 1024px | wxImage::Rescale |
| > 2048px | 1024px | Rescale + JPEG quality 80 |

### 模型切换逻辑

```cpp
struct AI_SETTINGS {
    wxString endpoint, model, apiKey;        // 主模型
    wxString vision_endpoint, vision_model, vision_apiKey;  // 视觉模型(新增)
};

wxString AI_API_CLIENT::getVisionModel() const {
    if( !m_settings.vision_model.IsEmpty() )
        return m_settings.vision_model;  // 用户指定的专用视觉模型
    return m_settings.model;             // 回退到主模型(DeepSeek V4 Pro)
}
```

---

## 整体架构设计

### 模块划分

```
common/ai/                    # 共享 AI 基础设施
├── ai_api_client.h/.cpp      # API 客户端 (已有,扩展 vision)
├── ai_settings.h/.cpp        # 设置管理 (已有,扩展 vision 字段)
├── ai_chat_panel.h/.cpp      # [新增] 可复用聊天面板 (wxPanel)
├── ai_image_utils.h/.cpp     # [新增] 图片压缩+编码
├── ai_review_templates.h/.cpp # 评审模板 (已有)
├── ai_knowledge_base.h/.cpp   # 知识库 (已有)
├── ai_tool_executor.h/.cpp    # [新增] MCP 工具执行器接口
└── ai_plugin.h               # [新增] 插件接口定义

pcbnew/ai/
├── pcb_geometry_analyzer.h/.cpp    # PCB 几何分析 (已有)
├── pcb_tool_adapter.h/.cpp        # [新增] PCB 工具适配器

eeschema/ai/
├── sch_tool_adapter.h/.cpp        # [新增] 原理图工具适配器

kicad/dialogs/
├── dialog_ai_assistant.h/.cpp     # [改造] 主 AI 助手窗口
└── dialog_ai_assistant_base.h/.cpp # [新增] wxFB 自动生成

pcbnew/dialogs/
├── dialog_ai_layout_analysis.h/.cpp  # PCB AI 对话 (已有)
└── panel_ai_sidebar.h/.cpp           # [新增] 可停靠侧边栏

eeschema/dialogs/
├── dialog_ai_schematic_review.h/.cpp # 原理图 AI 对话 (已有)
└── panel_ai_sidebar.h/.cpp           # [新增] 可停靠侧边栏
```

### 数据流

```
用户输入 (文本/图片)
    │
    ▼
AI Chat Panel (wxPanel)
    │
    ├── 纯文本? → AI_API_CLIENT::callStreaming()
    │                    │
    │                    ├── DeepSeek V4 Pro
    │                    │    └── 原理图/PCB 上下文 + 评审模板 + 知识库
    │                    │
    │                    └── 流式返回 → wxTimer 更新 UI
    │
    ├── 含图片? → 压缩 + Base64
    │              └── AI_API_CLIENT::callVision()
    │                    └── 视觉模型 (DeepSeek V4 Pro / GPT-4o)
    │
    └── MCP 工具调用? → AI 决定调用工具
                         └── 解析工具名+参数
                              └── 调用 KiCad SDK API (HTTP)
                                   └── 返回结果 → LLM 解读

上下文注入 (每次调用):
    ├── 原理图: SCHEMATIC → 完整拓扑数据
    ├── PCB: BOARD → DRC详情 + 几何坐标 + 网络间距
    ├── 选中对象: 当前选中的元件/网络/走线
    └── 知识库: 匹配的相关论文段落
```

### 插件化扩展接口

```cpp
// common/ai/ai_plugin.h
class AI_PLUGIN {
public:
    virtual ~AI_PLUGIN() = default;
    virtual wxString name() const = 0;
    virtual wxString description() const = 0;
    virtual wxString category() const = 0; // "review", "layout", "signal_integrity", etc.

    // 返回该插件需要的额外上下文数据
    virtual wxString buildContext( BOARD* ) { return {}; }
    virtual wxString buildContext( SCHEMATIC* ) { return {}; }

    // 返回该插件注入 system prompt 的指导文本
    virtual wxString systemPromptExtension() const = 0;

    // 工具定义 (可被 LLM 调用)
    struct ToolDef { wxString name, desc, paramsSchema; };
    virtual std::vector<ToolDef> tools() const { return {}; }
    virtual wxString executeTool( const wxString& aName, const wxString& aArgsJson ) { return {}; }
};

// 注册插件 (初始化时调用)
void ai_register_plugin( std::unique_ptr<AI_PLUGIN> aPlugin );
```

---

## 开发计划

### Phase 1 (本次) — 交互式对话 + 图片识别 + 功能对齐

| 步骤 | 文件 | 内容 |
|------|------|------|
| 1 | `common/ai/ai_chat_panel.h/.cpp` | 可复用聊天面板 (对话显示+输入框+上传按钮) |
| 2 | `common/ai/ai_image_utils.h/.cpp` | 图片压缩+Base64编码 |
| 3 | `common/ai/ai_api_client.h/.cpp` | 新增 `callVision()` 方法 |
| 4 | `common/ai/ai_settings.h/.cpp` | 新增 vision 模型配置字段 |
| 5 | `kicad/dialogs/dialog_ai_assistant` | 改造为完整 AI 助手窗口 |
| 6 | `pcbnew/dialogs/panel_ai_sidebar` | PCB 可停靠侧边栏 |
| 7 | `eeschema/dialogs/panel_ai_sidebar` | 原理图可停靠侧边栏 |
| 8 | `common/ai/ai_tool_executor` | MCP 工具调用框架 |
| 9 | Settings UI | 视觉模型配置页面 |

### Phase 2 (后续) — 插件化扩展

| 步骤 | 内容 |
|------|------|
| 10 | `common/ai/ai_plugin.h` | 插件接口 |
| 11 | `pcbnew/ai/auto_router_plugin` | 自动布线插件 |
| 12 | `pcbnew/ai/length_tuner_plugin` | 等长匹配插件 |
| 13 | `pcbnew/ai/drc_fixer_plugin` | DRC 智能修复插件 |
| 14 | `eeschema/ai/sym_wizard_plugin` | 符号向导插件 |

### Phase 3 (预留) — 高级功能

- 音频输入 (语音→文字)
- 实时协作 (多人 AI 辅助)
- 设计意图理解 (从自然语言到原理图)
- 自动 BOM 生成与优化

---

## AI 原理图评审 System Prompt 规则（当前版本）

> **重要**：以下规则经过实际验证效果良好，修改前请充分测试。
> 文件位置：`eeschema/dialogs/dialog_ai_schematic_review.cpp` → `systemPrompt()`

### 角色设定
```
你是一位资深逆变器硬件工程师，精通功率电子拓扑设计、
MOSFET/IGBT驱动电路、磁性元件设计、EMC和热设计。
```

### 评审重点（4 个维度）
```
1) 功率拓扑合理性
2) 关键器件选型
3) 驱动电路设计
4) 保护电路完整性
```

### 回答风格约束
```
回答要专业、准确、简洁
```

### 项目上下文提醒
```
注意：本文件可能只是整个项目的一个子板，未连接引脚可能是与其他板的接口，无需关注
```

### 知识库注入
- 检索关键词：`逆变器 功率 MOSFET IGBT 驱动 变压器 电感 EMC 热设计`
- 取前 5 条匹配结果注入上下文

### 原理图数据格式
AI 收到的原理图数据按以下结构分类提取（非原始元件列表）：
```
## 原理图概览
文件: xxx.kicad_sch
元件: X 个, 网络: X 个, 引脚: X 个

### 功率半导体      ← Q/M/MOSFET/IGBT
### 驱动IC          ← IR21xx/IR20xx 等驱动芯片
### 控制IC          ← 其他 U 开头的 IC
### 磁性元件        ← T(变压器)/L(电感)
### 连接器          ← J/P
### 电源网络        ← VCC/VDC/GND/VBUS/+15V/-15V/HV+/HV- 相关网络
### 其他器件统计    ← R/C/D 等按前缀分组计数
```

### 评审模板（可选）
用户可在对话框中选择评审模板，模板会替换默认角色设定，注入特定评审方向的 prompt。
模板定义在 `common/ai/ai_review_templates.cpp`。

### 已知效果
- 使用 `deepseek-v4-pro` 模型效果良好
- `mimo-v2.5-pro` 模型因上下文窗口较小，对长原理图数据处理不佳
- 上下文大小对评审质量有显著影响，当前版本通过器件分类有效控制了上下文长度

### UI 风格
- 亮色主题（白色背景、深色文字）
- 用户消息右对齐，AI 消息左对齐
- 自动加载原理图数据（无需手动点击）
- 清空功能彻底重置 LLM 历史 + UI + 上下文
