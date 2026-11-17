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

#include <ai/ai_calcbook_bridge.h>

#include <atomic>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>
#include <paths.h>
#include <wx/ffile.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/log.h>
#include <wx/utils.h>

#include <ai/ai_tool_executor.h>

namespace
{

std::atomic<int> s_counter{ 0 };

wxString EnvOrEmpty( const wxChar* aName )
{
    wxString value;
    if( wxGetEnv( aName, &value ) )
        return value;
    return wxEmptyString;
}

/// 读整个文件（按 UTF-8 解释）
bool ReadUtf8( const wxString& aPath, wxString* aOut )
{
    wxFFile stream( aPath, wxT( "rb" ) );
    return stream.IsOpened() && stream.ReadAll( aOut, wxConvUTF8 );
}

bool WriteUtf8( const wxString& aPath, const wxString& aText )
{
    wxFFile stream( aPath, wxT( "wb" ) );
    return stream.IsOpened() && stream.Write( aText, wxConvUTF8 );
}

wxString TempFile( const wxString& aTag )
{
    wxFileName folder( wxFileName::GetTempDir(), wxEmptyString );
    folder.AppendDir( wxT( "kicad-calcbook" ) );
    wxFileName::Mkdir( folder.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    const int stamp = ++s_counter;
    wxFileName file( folder.GetPath(),
                     wxString::Format( wxT( "%s-%ld-%d.json" ), aTag, wxGetProcessId(), stamp ) );
    return file.GetFullPath();
}

/// 把路径包成命令行参数
wxString Quote( const wxString& aPath )
{
    return wxT( "\"" ) + aPath + wxT( "\"" );
}

} // namespace


namespace AI_CALCBOOK
{

wxString PythonExecutable()
{
    const wxString override = EnvOrEmpty( wxT( "KICAD_CALCBOOK_PYTHON" ) );

    if( !override.IsEmpty() )
        return override;

    const wxString localAppData = EnvOrEmpty( wxT( "LOCALAPPDATA" ) );

    if( !localAppData.IsEmpty() )
    {
        wxFileName venv( localAppData, wxEmptyString );
        venv.AppendDir( wxT( "kicad-calcbook" ) );
        venv.AppendDir( wxT( "venv" ) );
        venv.AppendDir( wxT( "Scripts" ) );
        venv.SetFullName( wxT( "python.exe" ) );

        if( wxFileExists( venv.GetFullPath() ) )
            return venv.GetFullPath();
    }

    // 让系统在 PATH 上找；找不到时 Run() 会给出可读的报错
    return wxT( "python" );
}


wxString ModuleHome()
{
    const wxString override = EnvOrEmpty( wxT( "KICAD_CALCBOOK_HOME" ) );

    if( !override.IsEmpty() )
        return override;

    const wxString candidates[] = {
        PATHS::GetStockDataPath( false ) + wxT( "/calcbook" ),
        PATHS::GetExecutablePath() + wxT( "/../tools/calcbook" ),
        PATHS::GetExecutablePath() + wxT( "/../../tools/calcbook" ),
        wxT( "D:/kicadorigin/kicad-mcp" ),
        wxT( "C:/kicadorigin/kicad-mcp" ) };

    for( const wxString& candidate : candidates )
    {
        if( wxFileExists( candidate + wxT( "/kicad_mcp/calcbook/cli.py" ) ) )
            return candidate;
    }

    return wxEmptyString;
}


bool Available( wxString* aError )
{
    const wxString python = PythonExecutable();
    const wxString home = ModuleHome();

    if( home.IsEmpty() )
    {
        if( aError )
            *aError = _( "找不到计算书后端（kicad_mcp/calcbook）。请安装随程序附带的计算书文件，"
                         "或设置 KICAD_CALCBOOK_HOME 指向仓库的 tools/calcbook 目录。" );
        return false;
    }

    if( python.Contains( wxT( "/" ) ) || python.Contains( wxT( "\\" ) ) )
    {
        if( !wxFileExists( python ) )
        {
            if( aError )
                *aError = wxString::Format( _( "找不到 Python 解释器：%s" ), python );
            return false;
        }
    }

    return true;
}


wxString Run( const wxString& aCommand, const wxString& aJobJson, wxString* aError )
{
    if( !Available( aError ) )
        return wxEmptyString;

    const wxString python = PythonExecutable();
    const wxString home = ModuleHome();
    const wxString jobPath = TempFile( wxT( "job" ) );
    const wxString outPath = TempFile( wxT( "out" ) );

    if( !WriteUtf8( jobPath, aJobJson ) )
    {
        if( aError )
            *aError = wxString::Format( _( "无法写入临时文件：%s" ), jobPath );
        return wxEmptyString;
    }

    wxExecuteEnv backendEnv;
    wxGetEnvMap( &backendEnv.env );
    backendEnv.env[wxT( "PYTHONPATH" )] = home;
    backendEnv.env[wxT( "PYTHONIOENCODING" )] = wxT( "utf-8" );

    const wxString command = Quote( python ) + wxT( " -X utf8 -m kicad_mcp.calcbook.cli " )
                             + aCommand + wxT( " --input " ) + Quote( jobPath ) + wxT( " --output " )
                             + Quote( outPath );

    wxLogDebug( wxT( "calbook backend: %s" ), command );

    const int exitCode = wxExecute( command, wxEXEC_BLOCK | wxEXEC_HIDE_CONSOLE, nullptr,
                                    &backendEnv );
    wxString  result;

    if( !ReadUtf8( outPath, &result ) || result.IsEmpty() )
    {
        if( aError )
        {
            *aError = wxString::Format(
                    _( "计算书后端没有返回结果（退出码 %d）。请确认已安装 Python 依赖：\n"
                       "  %s -m pip install pint sympy python-docx pypdf matplotlib\n"
                       "以及后端目录 %s 存在。" ),
                    exitCode, python, home );
        }

        wxRemoveFile( jobPath );
        wxRemoveFile( outPath );
        return wxEmptyString;
    }

    wxRemoveFile( jobPath );
    wxRemoveFile( outPath );
    return result;
}


void RegisterTools( AI_TOOL_EXECUTOR& aTools, std::function<wxString()> aOutputDir )
{
    using nlohmann::json;

    // 每次调用都重新取输出目录：工程可能刚被另存到别处
    auto runCommand = [aOutputDir]( const wxString& aCommand, json aJob ) -> wxString
    {
        if( aOutputDir )
            aJob["out_dir"] = aOutputDir().utf8_string();

        wxString error;
        wxString result = Run( aCommand, wxString::FromUTF8( aJob.dump() ), &error );

        if( result.IsEmpty() )
            throw std::runtime_error( error.utf8_string() );

        return result;
    };

    const wxString docSchema = wxT(
            R"({"type":"object","properties":{"doc":{"type":"object","description":"计算书文档：title/designer/requirements/inputs/cases/steps/checks/sections"}},"required":["doc"],"additionalProperties":false})" );

    aTools.addTool(
            { wxT( "calc_book_knowledge" ),
              _( "查某类电路（BUCK/BOOST/LLC/T型三电平/逆变输出滤波/差分采样/绝缘阻抗/GFCI）的计算书专家清单："
                 "必须算哪些量、要扫描哪些工况、校核判据、知识点和易错点。写计算书前先查一次。" ),
              wxT( R"({"type":"object","properties":{"query":{"type":"string","maxLength":200}},"required":["query"],"additionalProperties":false})" ),
              [runCommand]( const wxString& args )
              {
                  json job;
                  job["query"] = json::parse( args.utf8_string() ).value( "query", "" );
                  return runCommand( wxT( "knowledge" ), job );
              } } );

    aTools.addTool(
            { wxT( "calc_book_compute" ),
              _( "用带单位的计算引擎求值计算书里的全部公式（支持多工况扫描、最恶劣值、校核判定）。"
                 "文档里的每个数字都必须来自这里，不要自己算。返回 variables/cases/worst/checks/errors。" ),
              docSchema,
              [runCommand]( const wxString& args )
              {
                  json job;
                  job["doc"] = json::parse( args.utf8_string() ).at( "doc" );
                  return runCommand( wxT( "compute" ), job );
              } } );

    aTools.addTool(
            { wxT( "calc_book_review" ),
              _( "检查计算书是否完整：设计要求、最恶劣工况扫描、校核项、假设标注、是否引用了未计算的变量。"
                 "issues 里没有 error 级问题才值得生成文档。" ),
              docSchema,
              [runCommand]( const wxString& args )
              {
                  json job;
                  job["doc"] = json::parse( args.utf8_string() ).at( "doc" );
                  return runCommand( wxT( "review" ), job );
              } } );

    aTools.addTool(
            { wxT( "calc_book_render" ),
              _( "生成计算书文件：docx（Mathcad 版式）/ pdf / md（LaTeX 公式）/ ipynb（可重算）/ mcdx（Mathcad 定义块）。"
                 "返回各文件绝对路径，请把它们和校核结论一起告诉用户。" ),
              wxT( R"({"type":"object","properties":{"doc":{"type":"object"},"formats":{"type":"array","items":{"type":"string"}},"filename":{"type":"string","maxLength":120}},"required":["doc"],"additionalProperties":false})" ),
              [runCommand]( const wxString& args )
              {
                  json in  = json::parse( args.utf8_string() );
                  json job;
                  job["doc"] = in.at( "doc" );

                  if( in.contains( "formats" ) )
                      job["formats"] = in["formats"];

                  if( in.contains( "filename" ) )
                      job["filename"] = in["filename"];

                  return runCommand( wxT( "render" ), job );
              } } );

    aTools.addTool(
            { wxT( "calc_book_plot" ),
              _( "按公式画图：curve 曲线 / family 一族曲线 / surface 三维曲面 / tolerance 容差分布。"
                 "返回的 image_block 放进文档 sections 的 blocks 里即可入文档。" ),
              wxT( R"({"type":"object","properties":{"doc":{"type":"object"},"spec":{"type":"object","description":"图表定义：type/title/expr 或 step/x/y/param/tolerances/vars"}},"required":["doc","spec"],"additionalProperties":false})" ),
              [runCommand]( const wxString& args )
              {
                  json in = json::parse( args.utf8_string() );
                  json job;
                  job["doc"]  = in.at( "doc" );
                  job["spec"] = in.at( "spec" );
                  return runCommand( wxT( "plot" ), job );
              } } );
}


wxString PromptExtension()
{
    return _( "## 计算书（calculation book）能力\n"
              "当用户要求“根据原理图的某个电路输出/生成一份计算书、计算文档或校核报告”时，走下面这套流程；"
              "其它问题的回答方式不受影响。\n\n"
              "步骤：\n"
              "1) calc_book_knowledge(query=拓扑名) 取该电路的专家清单（必须算哪些量、要扫描哪些工况、"
              "校核判据、知识点、易错点）。没有对应卡片时会返回通用清单。\n"
              "2) 从原理图快照里取器件值、型号、网络连接；原理图给不出的设计输入（输入电压范围、功率、"
              "开关频率、最高环温、器件手册参数）先一次性问用户。用户说“按默认”时用默认值，"
              "并在 inputs 里把 assume 设为 true。\n"
              "3) 自己规划章节、写公式，组织成 doc 对象（结构见下）。\n"
              "4) calc_book_compute(doc) 求值：errors 必须清空；checks 不通过就调整选型参数，"
              "或在文档里写清风险与处置。\n"
              "5) calc_book_review(doc) 直到没有 error 级问题；需要配图用 calc_book_plot。\n"
              "6) calc_book_render(doc, formats=[...]) 生成文件，把返回的路径和校核结论一起告诉用户。\n\n"
              "doc 结构：\n"
              "- title / designer / date / revision\n"
              "- requirements: [{name, value, note}]\n"
              "- inputs: [{symbol, expr, unit, desc, source, assume}]  expr 必须带单位（如 \"360 V\"）；"
              "source 写 原理图 / 用户 / 手册 / 假设\n"
              "- cases: [{name, set:{符号: 值}}]  至少覆盖最恶劣工况组合\n"
              "- steps: [{symbol, name, expr, unit, desc, worst}]  worst 取 max 或 min，"
              "聚合结果可在后续公式里用 <符号>_max 引用\n"
              "- checks: [{name, expr, desc, per_case}]  expr 必须是比较表达式，如 \"I_sat >= I_pk*1.2\"\n"
              "- sections: [{title, blocks:[...]}]  block 类型：text(md) / note(level=assume|warn|info) / "
              "vars(symbols) / steps(symbols) / case_table(symbols) / checks / table(header,rows，值可写 {{符号}}) / "
              "image(path,caption) / knowledge(md)\n\n"
              "铁律：\n"
              "- 文档里的每个数字都必须来自 calc_book_compute 的返回，禁止自己算或凭经验写数值。\n"
              "- 公式里可以用单位名（mm、ohm、mH、kHz）和常数 mu_0；数值与单位之间要写乘号（1.0*T，不是 1.0 T）。\n"
              "- 单独写一节“知识点”，讲清原理与工程权衡：为什么这样取值、有哪些限制、常见坑。\n"
              "- 默认输出 docx+pdf+md；用户点名的格式优先（ipynb 可重算，mcdx 是 Mathcad 定义块）。\n\n" );
}

} // namespace AI_CALCBOOK
