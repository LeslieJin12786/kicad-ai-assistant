# 原生 AI 助手的计算书后端

本目录包含从 `kicad-mcp` 提取的计算书模块，保留原项目的 MIT 许可证。
原生 KiCad 助手通过本地 Python CLI 调用它，不需要运行 MCP 服务。

## 安装与运行

需要 Python 3.11 或更新版本。在仓库根目录运行：

```powershell
python -m venv "$env:LOCALAPPDATA\kicad-calcbook\venv"
& "$env:LOCALAPPDATA\kicad-calcbook\venv\Scripts\python.exe" -m pip install -r tools/calcbook/requirements.txt
$env:KICAD_CALCBOOK_HOME = (Resolve-Path tools/calcbook).Path
```

从这个终端启动 KiCad。正常的 CMake 安装会把后端复制到
`share/kicad/calcbook`，安装后不需要设置 `KICAD_CALCBOOK_HOME`。
Linux/macOS 或使用其他虚拟环境时，设置 `KICAD_CALCBOOK_PYTHON`
为该环境的 Python 可执行文件路径。

打开原理图编辑器的「检查 → AI 原理图助手」，要求根据电路生成计算书。
助手会查询拓扑知识、收集设计输入、调用带单位的计算引擎、检查工况和判据，
然后生成文档。文件默认保存在原理图旁边的 `calcbook/` 目录。
支持 Word、Markdown、HTML、可重算的 Notebook、Mathcad 定义块和图表。
PDF 导出还需要系统中可用的 Chromium 浏览器或 wkhtmltopdf。

## 独立验证

```powershell
python -m pip install pytest -r tools/calcbook/requirements.txt
python -m pytest tools/calcbook/tests -q
```

测试涵盖单位、真实电路数值、多工况、校核、知识检索、CLI、文档输出和图表。
不上传虚拟环境、API 配置或工程生成文件。
