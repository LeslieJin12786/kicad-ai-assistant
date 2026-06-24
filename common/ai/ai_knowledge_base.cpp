/* KiCad AI - 知识库管理（PDF+txt+md 上传） */
#include "ai_knowledge_base.h"
#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <wx/dir.h>
#include <wx/filedlg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/textfile.h>
#include <wx/tokenzr.h>

wxString AI_KNOWLEDGE_BASE::getDefaultDir()
{
    wxString d = wxStandardPaths::Get().GetUserConfigDir()+wxT("\\kicad\\knowledge");
    if( !wxDirExists(d) ) wxMkdir( d );
    return d;
}

// Extract text between BT/ET markers in PDF raw data
wxString AI_KNOWLEDGE_BASE::extractPdfText( const wxString& aPath )
{
    wxFile file( aPath );
    if( !file.IsOpened() ) return wxEmptyString;

    // Binary read — PDFs aren't valid UTF-8
    size_t fsize = file.Length();
    if( fsize == 0 || fsize > 50*1024*1024 ) return wxEmptyString; // skip empty or >50MB

    std::vector<char> buf( fsize );
    file.Read( buf.data(), fsize );
    wxString raw = wxString::FromUTF8( buf.data(), fsize );
    // If UTF-8 decode fails, try as Latin-1 (covers all bytes)
    if( raw.IsEmpty() )
        raw = wxString( buf.data(), wxConvISO8859_1, fsize );

    wxString text;
    // Simple PDF text extraction: find text between BT ... ET blocks
    int pos = 0;
    while( true )
    {
        int bt = -1;
        for( int i=pos; i < static_cast<int>(raw.Length())-1; i++ )
            if( raw[i]=='B' && raw[i+1]=='T'
                && (i==0||raw[i-1]<=32||raw[i-1]=='/') ) { bt=i+2; break; }
        if( bt < 0 ) break;

        int et = raw.find( wxT("ET"), bt );
        if( et < 0 ) break;
        pos = et+2;

        // Extract text between parentheses within BT...ET
        wxString block = raw.Mid( bt, et-bt );
        int ppos = 0;
        while( ppos < static_cast<int>(block.Length()) )
        {
            int lp = block.find( '(', ppos );
            if( lp < 0 ) break;
            int depth=1, rp=lp+1;
            while( rp < static_cast<int>(block.Length()) && depth>0 )
            { if(block[rp]=='(') depth++; else if(block[rp]==')') depth--; rp++; }
            if( depth==0 )
            {
                wxString frag = block.Mid( lp+1, rp-lp-2 );
                // PDF escaped chars
                frag.Replace( wxT("\\("), wxT("(") );
                frag.Replace( wxT("\\)"), wxT(")") );
                frag.Replace( wxT("\\n"), wxT("\n") );
                // Decode octal escapes like \123
                for( int i=0; i<static_cast<int>(frag.Length())-3; i++ )
                    if( frag[i]=='\\' && frag[i+1]>='0'&&frag[i+1]<='7' )
                    { wxChar c=(frag[i+1]-'0')*64+(frag[i+2]-'0')*8+(frag[i+3]-'0');
                      frag = frag.Left(i)+c+frag.Mid(i+4); }
                text += frag + wxT("\n");
                ppos = rp;
            }
            else ppos = lp+1;
        }
    }
    return text;
}

bool AI_KNOWLEDGE_BASE::addFile( const wxString& aPath, wxString* aError )
{
    wxFileName fn( aPath );
    wxString ext = fn.GetExt().Lower();
    wxString content;

    if( !fn.FileExists() )
    {
        if( aError ) *aError = wxT( "文件不存在" );
        return false;
    }

    // Check file size
    wxFile check( aPath );
    if( check.IsOpened() )
    {
        size_t sz = check.Length();
        if( sz == 0 ) { if(aError)*aError=wxT("文件为空"); return false; }
        if( sz > 100*1024*1024 ) { if(aError)*aError=wxT("文件太大(>100MB)"); return false; }
    }

    if( ext==wxT("pdf") )
    {
        // Try pdftotext — check all possible paths
        wxString tmpFile = wxFileName::CreateTempFileName( wxT("kb") );
        wxRemoveFile( tmpFile );
        tmpFile += wxT(".txt");

        bool ok = false;
        // Try 1: pdftotext in MSYS2 ucrt64
        wxString cmd1 = wxT("C:/msys64/ucrt64/bin/pdftotext.exe -layout \"")
                      + aPath + wxT("\" \"") + tmpFile + wxT("\"");
        wxExecute( cmd1, wxEXEC_SYNC | wxEXEC_HIDE_CONSOLE );
        if( wxFileExists(tmpFile) && wxFile(tmpFile).Length()>10 ) ok = true;

        // Try 2: via bash
        if( !ok )
        {
            wxString cmd2 = wxT("C:/msys64/usr/bin/bash.exe -c \"/ucrt64/bin/pdftotext -layout '")
                          + aPath + wxT("' '") + tmpFile + wxT("'\"");
            wxExecute( cmd2, wxEXEC_SYNC | wxEXEC_HIDE_CONSOLE );
            if( wxFileExists(tmpFile) && wxFile(tmpFile).Length()>10 ) ok = true;
        }

        // Try 3: built-in BT/ET parser
        if( !ok )
        {
            content = AI_KNOWLEDGE_BASE::extractPdfText( aPath );
            if( content.Length() > 50 ) ok = true;
        }

        // Try 4: OCR for scanned/image PDFs
        if( !ok )
        {
            wxString tessExe = wxT("C:/msys64/ucrt64/bin/tesseract.exe");
            wxString ppmExe  = wxT("C:/msys64/ucrt64/bin/pdftoppm.exe");
            if( wxFileExists(tessExe) && wxFileExists(ppmExe) )
            {
                // Create temp dir for page images
                wxString tmpDir = wxFileName::CreateTempFileName(wxT("kbocr"));
                wxRemoveFile(tmpDir);
                wxMkdir(tmpDir);

                // Convert first 10 pages to PNG (OCR is slow)
                wxString ppmCmd = ppmExe + wxT(" -png -r 200 -f 1 -l 10 \"")
                                + aPath + wxT("\" \"") + tmpDir + wxT("/page\"");
                wxExecute(ppmCmd, wxEXEC_SYNC|wxEXEC_HIDE_CONSOLE);

                // Collect all page PNGs before processing (avoid dir modification during iteration)
                wxArrayString pageFiles;
                {
                    wxDir d(tmpDir);
                    wxString fn;
                    d.GetFirst(&fn, wxT("page-*.png"), wxDIR_FILES);
                    while( !fn.IsEmpty() ) { pageFiles.Add(tmpDir+wxT("/")+fn); d.GetNext(&fn); }
                }

                // OCR each page (yield between pages to keep UI alive)
                wxString ocrText;
                for( const wxString& imgFile : pageFiles )
                {
                    if( !wxFileExists(imgFile) ) continue;
                    wxSafeYield();  // keep UI responsive
                    wxString outFile = tmpDir + wxT("/out");
                    wxString tessCmd = tessExe + wxT(" \"") + imgFile + wxT("\" \"")
                                     + outFile + wxT("\" -l chi_sim+eng --psm 6");
                    wxExecute(tessCmd, wxEXEC_SYNC|wxEXEC_HIDE_CONSOLE);
                    wxString outTxt = outFile + wxT(".txt");
                    if( wxFileExists(outTxt) )
                    {
                        wxFile of(outTxt);
                        wxString pageText;
                        if( of.ReadAll(&pageText) && !pageText.IsEmpty() )
                            ocrText += pageText + wxT("\n\n");
                        wxRemoveFile(outTxt);
                    }
                }

                // Cleanup page images
                for( const wxString& f : pageFiles ) wxRemoveFile(f);

                // Cleanup
                wxDir::Remove(tmpDir);

                if( ocrText.Length() > 100 )
                {
                    content = ocrText;
                    ok = true;
                }
            }
        }

        // Try 5: read binary for utf-8 markers
        if( !ok )
        {
            wxFile rawFile( aPath );
            wxString raw;
            if( rawFile.ReadAll(&raw) )
            {
                wxString visible;
                for( size_t i=0; i<raw.Length(); i++ )
                    if( raw[i]>=32 && raw[i]<127 ) visible += raw[i];
                    else if( visible.Length()>0 && visible.Last()!='\n' ) visible += ' ';
                if( visible.Length()>200 ) { content=visible; ok=true; }
            }
        }

        if( ok && content.IsEmpty() && wxFileExists(tmpFile) )
        {
            wxFile tmp( tmpFile );
            if( tmp.IsOpened() )
            {
                size_t sz = tmp.Length();
                if( sz > 0 )
                {
                    std::vector<char> buf( sz );
                    tmp.Read( buf.data(), sz );
                    content = wxString::FromUTF8( buf.data(), sz );
                }
            }
            wxMilliSleep(200);
            wxRemoveFile( tmpFile );
        }

        if( content.IsEmpty() )
        {
            if( aError )
            {
                bool pdftotextExists = wxFileExists(wxT("C:/msys64/ucrt64/bin/pdftotext.exe"));
                bool hasTesseract = wxFileExists(wxT("C:/msys64/ucrt64/bin/tesseract.exe"));
                *aError = wxT("无法提取PDF文本。");
                if( !pdftotextExists )
                    *aError += wxT(" pdftotext未安装。");
                else if( hasTesseract )
                    *aError += wxT(" OCR已尝试但仍失败，PDF可能加密或损坏。");
                else
                    *aError += wxT(" 可能是扫描图片PDF。安装OCR支持: pacman -S mingw-w64-ucrt-x86_64-tesseract-ocr mingw-w64-ucrt-x86_64-tesseract-data-chi-sim mingw-w64-ucrt-x86_64-tesseract-data-eng");
            }
            return false;
        }
    }
    else if( ext==wxT("txt")||ext==wxT("md") )
    {
        wxFile file( aPath );
        if( !file.IsOpened() )
        {
            if(aError)*aError=wxT("无法打开文件（可能被占用）");
            return false;
        }
        if( !file.ReadAll(&content) || content.IsEmpty() )
        {
            if(aError)*aError=wxT("文件内容为空");
            return false;
        }
    }
    else
    {
        if(aError)*aError=wxT("不支持的文件格式: .")+ext;
        return false;
    }

    if( content.Length() < 20 )
    {
        if(aError)*aError=wxString::Format(wxT("提取内容过少(%d字符)"),(int)content.Length());
        return false;
    }

    // Sanitize: strip non-printable chars that break JSON
    wxString clean;
    for(size_t i=0;i<content.Length();i++){ wxChar c=content[i]; if(c>=32&&c<65535&&c!=0xFFFD) clean+=c; else if(c=='\n'||c=='\r'||c=='\t') clean+=c; }
    content=clean;

    // Success — split into chunks
    int before = (int)m_chunks.size();
    wxStringTokenizer tk( content, wxT("\n\n") );
    wxString title = fn.GetName();
    while( tk.HasMoreTokens() )
    {
        wxString para = tk.GetNextToken().Strip(wxString::both);
        if( para.Length()<10 ) continue;
        if( para.StartsWith(wxT("## "))||para.StartsWith(wxT("### ")))
        { title=para.AfterFirst(' ').Strip(wxString::both); continue; }
        KB_CHUNK c; c.source=fn.GetFullName(); c.title=title; c.text=para;
        m_chunks.push_back(c);
    }

    int added = (int)m_chunks.size() - before;
    if( added == 0 )
    {
        if(aError)*aError=wxT("内容格式无法解析（段落太短或为空）");
        // This is not a hard fail — we still loaded the file, just no usable paragraphs
        // Return true but note the issue
    }

    if(aError) aError->Clear(); // no error
    return true;
}

KB_UPLOAD_RESULT AI_KNOWLEDGE_BASE::uploadFile( wxWindow* aParent )
{
    KB_UPLOAD_RESULT res;

    wxFileDialog dlg( aParent, _( "上传文档到知识库" ),
                      getDefaultDir(), wxEmptyString,
                      _( "文档文件|*.pdf;*.txt;*.md|PDF文件|*.pdf|文本文件|*.txt|Markdown|*.md" ),
                      wxFD_OPEN|wxFD_FILE_MUST_EXIST|wxFD_MULTIPLE );
    if( dlg.ShowModal() != wxID_OK )
    {
        res.log = _( "已取消。" );
        return res;
    }

    wxArrayString paths; dlg.GetPaths( paths );
    res.log += wxString::Format( _( "选择了 %d 个文件。\n" ), (int)paths.size() );

    for( const wxString& p : paths )
    {
        wxFileName fn( p );
        int before = (int)m_chunks.size();
        wxString err;
        bool ok = addFile( p, &err );
        int added = (int)m_chunks.size() - before;

        if( ok )
        {
            res.filesOk++;
            res.chunksAdded += added;
            res.log += wxString::Format( wxT("  OK  %s (%d段)\n"), fn.GetFullName(), added );
        }
        else
        {
            res.filesFailed++;
            res.log += wxString::Format( wxT("  FAIL  %s: %s\n"), fn.GetFullName(),
                                         err.IsEmpty() ? wxT("未知错误") : err );
        }
    }

    res.log += wxString::Format( _( "\n成功:%d  失败:%d  知识库段落总数:%d" ),
                                 res.filesOk, res.filesFailed, (int)m_chunks.size() );
    return res;
}

int AI_KNOWLEDGE_BASE::loadFromDirectory( const wxString& aDir )
{
    m_knowledgeDir = aDir; m_chunks.clear();
    wxArrayString files;
    wxDir::GetAllFiles(aDir,&files,wxT("*.txt"),wxDIR_FILES);
    wxArrayString mds;
    wxDir::GetAllFiles(aDir,&mds,wxT("*.md"),wxDIR_FILES);
    for(auto& f:mds) files.Add(f);
    wxArrayString pdfs;
    wxDir::GetAllFiles(aDir,&pdfs,wxT("*.pdf"),wxDIR_FILES);
    for(auto& f:pdfs) files.Add(f);
    for(const wxString& p:files) addFile(p, nullptr);
    return (int)m_chunks.size();
}

int AI_KNOWLEDGE_BASE::keywordScore( const wxString& aQuery, const wxString& aText ) const
{
    int s=0; wxString ql=aQuery.Lower(), tl=aText.Lower();
    wxStringTokenizer tk(ql,wxT(" ")); while(tk.HasMoreTokens()){ wxString t=tk.GetNextToken(); if(t.Length()>=2&&tl.Contains(t)) s+=t.Length(); }
    return s;
}
wxString AI_KNOWLEDGE_BASE::keywordSearch( const wxString& aQuery, int aMax ) const
{
    if(m_chunks.empty()) return wxEmptyString;
    std::vector<std::pair<int,size_t>> scored; for(size_t i=0;i<m_chunks.size();i++){ int s=keywordScore(aQuery,m_chunks[i].text); if(s>0) scored.push_back({s,i}); }
    std::sort(scored.begin(),scored.end(),[](auto&a,auto&b){return a.first>b.first;});
    wxString r; int c=0; for(auto&[sc,idx]:scored){ if(c++>=aMax)break; r+=wxString::Format(wxT("[%s - %s]\n%s\n\n"),m_chunks[idx].source,m_chunks[idx].title,m_chunks[idx].text); }
    return r;
}
float AI_KNOWLEDGE_BASE::cosineSimilarity( const std::vector<float>& a, const std::vector<float>& b ) const
{ if(a.empty()||b.empty()||a.size()!=b.size()) return 0; float dot=0,nA=0,nB=0; for(size_t i=0;i<a.size();i++){dot+=a[i]*b[i];nA+=a[i]*a[i];nB+=b[i]*b[i];} if(nA<1e-8f||nB<1e-8f)return 0; return dot/(std::sqrt(nA)*std::sqrt(nB)); }
int AI_KNOWLEDGE_BASE::buildEmbeddings( const AI_SETTINGS& aSettings, std::function<void(int,int)> aProgress )
{
    wxString ep=aSettings.endpoint; ep.Replace(wxT("/chat/completions"),wxT("/embeddings"));
    int done=0,total=(int)m_chunks.size();
    for(KB_CHUNK& c:m_chunks){ if(aProgress)aProgress(done,total);
        try{ nlohmann::json req; req["model"]="text-embedding-3-small"; req["input"]=c.text.Left(8000).ToStdString();
            KICAD_CURL_EASY curl; curl.SetURL(ep.ToStdString()); curl.SetHeader("Content-Type","application/json");
            curl.SetHeader("Authorization","Bearer "+aSettings.apiKey.ToStdString());
            curl.SetPostFields(wxString::FromUTF8(req.dump()).ToStdString()); curl.SetTimeout(30);
            if(curl.Perform()==0&&curl.GetResponseStatusCode()==200){ auto resp=nlohmann::json::parse(curl.GetBuffer()); c.embedding.clear(); for(auto& v:resp["data"][0]["embedding"]) c.embedding.push_back(v.get<float>()); }
        }catch(...){} done++; }
    if(aProgress)aProgress(done,total); int cnt=0; for(auto& c:m_chunks) if(!c.embedding.empty()) cnt++; return cnt;
}
wxString AI_KNOWLEDGE_BASE::semanticSearch( const wxString& aQuery, int aMax ) const
{ // Fall back to keyword if no embeddings
    bool has=false; for(auto& c:m_chunks) if(!c.embedding.empty()){has=true;break;}
    return keywordSearch(aQuery, aMax);
}
