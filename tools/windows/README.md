# 启动本机 KiCad 定制版本

本目录保存已验证的 Windows 启动脚本。脚本放在安装根目录中使用，以该目录下的 `current-version.json` 选择已经编译、安装并验证的程序版本。

在仓库根目录将脚本复制到本机安装目录：

```powershell
Copy-Item -LiteralPath "tools\windows\Launch-KiCad.ps1" -Destination "D:\kicad-install\Launch-KiCad.ps1"
```

其他电脑应将脚本放到自己的安装根目录，按实际 MSYS2 位置调整脚本中的 `$taskRuntime`，然后使用对应脚本路径启动。`current-version.json` 由本机安装与验证流程生成，不随源码提交；只复制脚本不会生成可运行的新版程序。

统一启动命令：

```powershell
powershell.exe -NoProfile -File "D:\kicad-install\Launch-KiCad.ps1"
```

打开指定工程：

```powershell
powershell.exe -NoProfile -File "D:\kicad-install\Launch-KiCad.ps1" -Project "D:\工程目录\工程名.kicad_pro"
```

先核对当前安装版本：

```powershell
powershell.exe -NoProfile -File "D:\kicad-install\Launch-KiCad.ps1" -Info
```

完整功能版的 SourceCommit 应为 8fc6934443c35864ddfbefacf31a7e175131c77d，Features 应包含 schematic-history、ai-assistant、calculation-book。若显示 legacy installation，则新版尚未完成安装，仍是旧安装目录。

当前完整功能版已编译、安装并通过运行验证，统一脚本实际启动 `D:\kicad-install\versions\8fc6934443\bin\kicad.exe`。版本历史窗口已验证可显示两版记录、R2 从 10k 到 4.7k 的变更以及原理图预览；AI 助手与计算书后端也已验证。`D:\kicad-install\bin` 仍保留旧安装，其他 AI 工具应使用上面的统一脚本。

启动脚本会选择 current-version.json 指定的安装目录，并配置对应 bin 和 C:\msys64\ucrt64\bin 的 DLL 搜索路径、数据目录以及计算书 Python 后端。其他 AI 工具应执行以上脚本，并检查 -Info 的结果。

中文界面需要安装目录中的翻译文件，例如 `share\kicad\internat\zh_CN\kicad.mo`。启动脚本通过 `KICAD_STOCK_DATA_HOME` 指向同一版本的数据目录，使已有的语言设置可以正常加载中文翻译；翻译资源未安装或数据目录不匹配时，界面可能显示英文。

版本历史入口在原理图编辑器的“文件 → 版本历史…”；需要先把原理图保存到 KiCad 工程。保存后的版本会列在窗口左侧，选择版本可以查看变更元器件和原理图预览，也可以点击“恢复此版本…”回到旧版本。恢复前会保存当前内容作为一个版本。

Git 提交和 push 更新的是源码；本机运行的程序还需要编译并安装。启动后可核对进程的完整路径，当前已经打开的旧程序窗口不会因为更新安装目录而自动变成新版。
