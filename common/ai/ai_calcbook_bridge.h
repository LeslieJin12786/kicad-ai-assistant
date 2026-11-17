/*
 * This program source code file is part of KICAD, a free EDA CAD application.
 *
 * Copyright (C) 2026 KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <functional>

#include <wx/string.h>

class AI_TOOL_EXECUTOR;

/**
 * 计算书（calculation book）后端桥接。
 *
 * 数值计算与文档排版交给本地 Python 后端（`kicad_mcp.calcbook`），KiCad 侧只负责
 * 收集原理图信息、把公式写成 JSON、调用后端、把结果交给模型。这样模型永远不自己
 * 算数字，文档里的每个数与公式都可追溯。
 *
 * 环境变量：
 *   KICAD_CALCBOOK_PYTHON —— 指定解释器（默认 %LOCALAPPDATA%\kicad-calcbook\venv，其次 PATH 上的 python）
 *   KICAD_CALCBOOK_HOME   —— 指定后端模块目录（默认安装目录的 share/kicad/calcbook）
 */
namespace AI_CALCBOOK
{

/// 后端是否就绪；不就绪时 aError 返回原因（含如何配置）。
bool     Available( wxString* aError = nullptr );

/// 实际会使用的 Python 解释器路径。
wxString PythonExecutable();

/// 后端模块根目录（应包含 kicad_mcp 包）。
wxString ModuleHome();

/**
 * 运行一个后端命令。
 *
 * @param aCommand  knowledge / compute / review / render / plot / library
 * @param aJobJson  job JSON（UTF-8 文本）
 * @param aError    失败原因
 * @return 后端返回的结果 JSON；失败返回空串
 */
wxString Run( const wxString& aCommand, const wxString& aJobJson, wxString* aError = nullptr );

/**
 * 向工具执行器注册 calc_book_* 工具。
 *
 * @param aTools     工具执行器
 * @param aOutputDir 生成文件放在哪里（一般为工程目录下的 calcbook/）
 */
void RegisterTools( AI_TOOL_EXECUTOR& aTools, std::function<wxString()> aOutputDir );

/// 注入 system prompt 的说明文字（含 doc 结构与铁律）。
wxString PromptExtension();

} // namespace AI_CALCBOOK
