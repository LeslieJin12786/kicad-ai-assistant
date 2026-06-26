/*
 * KiCad AI - 评审规则实现
 */
#include "ai_review_rules.h"
#include <fstream>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/tokenzr.h>


wxString ai_review_rules_path()
{
    return wxStandardPaths::Get().GetUserDataDir()
           + wxFileName::GetPathSeparator() + wxT( "ai_review_rules.txt" );
}


static wxString default_rules()
{
    return wxT(
        "# 在这里写下项目参数和评审提醒，AI 评审时会参考这些内容\n"
        "# 每行一条，# 开头的行为注释\n"
    );
}


void ai_review_rules_ensure_exists()
{
    wxString path = ai_review_rules_path();
    if( wxFileName::FileExists( path ) )
        return;

    wxFileName fn( path );
    fn.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    std::ofstream ofs( path.ToStdString() );
    if( ofs.is_open() )
        ofs << default_rules().ToUTF8().data();
}


wxString ai_review_rules_load()
{
    ai_review_rules_ensure_exists();

    std::ifstream ifs( ai_review_rules_path().ToStdString() );
    if( !ifs.is_open() )
        return wxEmptyString;

    std::string content( ( std::istreambuf_iterator<char>( ifs ) ),
                          std::istreambuf_iterator<char>() );
    return wxString::FromUTF8( content );
}


void ai_review_rules_save( const wxString& aText )
{
    std::ofstream ofs( ai_review_rules_path().ToStdString() );
    if( ofs.is_open() )
        ofs << aText.ToUTF8().data();
}


wxString ai_review_rules_for_prompt()
{
    wxString raw = ai_review_rules_load();
    if( raw.IsEmpty() )
        return wxEmptyString;

    // Strip comment lines
    wxString rules;
    wxStringTokenizer tkz( raw, wxT( "\n" ) );
    while( tkz.HasMoreTokens() )
    {
        wxString line = tkz.GetNextToken().Strip( wxString::both );
        if( line.IsEmpty() || line.StartsWith( wxT( "#" ) ) )
            continue;
        rules += wxT( "- " ) + line + wxT( "\n" );
    }

    if( rules.IsEmpty() )
        return wxEmptyString;

    wxString p;
    p += wxT( "## 项目背景知识\n" );
    p += wxT( "以下是用户积累的项目参数和经验，请在回答时作为参考背景，但不要强制套用：\n\n" );
    p += rules;
    p += wxT( "\n" );
    return p;
}
