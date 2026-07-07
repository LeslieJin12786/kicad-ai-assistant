/* KiCad AI - 知识库管理（PDF+txt+md 上传） */
#include "ai_knowledge_base.h"
#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>
#include <progress_reporter.h>
#include <widgets/wx_progress_reporters.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <vector>
#include <wx/dir.h>
#include <wx/filedlg.h>
#include <wx/file.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/textfile.h>
#include <wx/tokenzr.h>
#include <wx/translation.h>
#include <wx/utils.h>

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


// ======================================================================
// 纯文本提取（无 m_chunks 副作用，可在工作线程调用）
// ======================================================================
bool AI_KNOWLEDGE_BASE::extractFileText( const wxString& aPath, wxString* aOutText,
                                         wxString* aError, PROGRESS_REPORTER* aReporter )
{
    if( aOutText ) aOutText->Clear();

    wxFileName fn( aPath );
    wxString ext = fn.GetExt().Lower();
    wxString content;

    if( !fn.FileExists() )
    {
        if( aError ) *aError = _( "文件不存在" );
        return false;
    }

    {
        wxFile check( aPath );
        if( check.IsOpened() )
        {
            size_t sz = check.Length();
            if( sz == 0 ) { if(aError)*aError=_("文件为空"); return false; }
            if( sz > 100*1024*1024 ) { if(aError)*aError=_("文件太大(>100MB)"); return false; }
        }
    }

    if( ext==wxT("pdf") )
    {
        // Try pdftotext — check all possible paths
        wxString tmpFile = wxFileName::CreateTempFileName( wxT("kb") );
        wxRemoveFile( tmpFile );
        tmpFile += wxT(".txt");

        bool ok = false;

        if( aReporter ) aReporter->Report( _( "正在提取PDF文本..." ) );

        // Try 1: pdftotext in MSYS2 ucrt64
        wxString cmd1 = wxT("C:/msys64/ucrt64/bin/pdftotext.exe -layout \"")
                      + aPath + wxT("\" \"") + tmpFile + wxT("\"");
        wxExecute( cmd1, wxEXEC_BLOCK | wxEXEC_HIDE_CONSOLE );
        if( wxFileExists(tmpFile) && wxFile(tmpFile).Length()>10 ) ok = true;

        // Try 2: via bash
        if( !ok )
        {
            wxString cmd2 = wxT("C:/msys64/usr/bin/bash.exe -c \"/ucrt64/bin/pdftotext -layout '")
                          + aPath + wxT("' '") + tmpFile + wxT("'\"");
            wxExecute( cmd2, wxEXEC_BLOCK | wxEXEC_HIDE_CONSOLE );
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

                if( aReporter ) aReporter->Report( _( "正在转换PDF页面(OCR)..." ) );

                // Convert first 10 pages to PNG (OCR is slow)
                wxString ppmCmd = ppmExe + wxT(" -png -r 200 -f 1 -l 10 \"")
                                + aPath + wxT("\" \"") + tmpDir + wxT("/page\"");
                wxExecute( ppmCmd, wxEXEC_BLOCK | wxEXEC_HIDE_CONSOLE );

                // Collect all page PNGs before processing (avoid dir modification during iteration)
                wxArrayString pageFiles;
                {
                    wxDir d( tmpDir );
                    wxString f;
                    bool cont = d.IsOpened() && d.GetFirst( &f, wxT("page-*.png"), wxDIR_FILES );
                    while( cont ) { pageFiles.Add( tmpDir + wxT("/") + f ); cont = d.GetNext( &f ); }
                }

                // OCR each page (check cancel + report progress between pages)
                wxString ocrText;
                int      pageNo = 0, nPages = (int) pageFiles.size();
                for( const wxString& imgFile : pageFiles )
                {
                    if( aReporter && aReporter->IsCancelled() ) break;
                    pageNo++;
                    if( aReporter )
                        aReporter->Report( wxString::Format( _( "OCR 识别中 第 %d/%d 页..." ),
                                                             pageNo, nPages ) );
                    if( !wxFileExists(imgFile) ) continue;
                    wxString outFile = tmpDir + wxT("/out");
                    wxString tessCmd = tessExe + wxT(" \"") + imgFile + wxT("\" \"")
                                     + outFile + wxT("\" -l chi_sim+eng --psm 6");
                    wxExecute( tessCmd, wxEXEC_BLOCK | wxEXEC_HIDE_CONSOLE );
                    wxString outTxt = outFile + wxT(".txt");
                    if( wxFileExists(outTxt) )
                    {
                        wxFile of(outTxt);
                        wxString pageText;
                        if( of.ReadAll(&pageText) && !pageText.IsEmpty() )
                            ocrText += pageText + wxT("\n\n");
                        of.Close();  // 先释放句柄,否则 Windows 拒绝删除(error 32)
                    }
                    wxRemoveFile(outTxt);
                }

                // Cleanup page images + temp dir
                for( const wxString& f : pageFiles ) wxRemoveFile(f);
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

        // pdftotext wrote its result to tmpFile — read it back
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
        }
        if( wxFileExists(tmpFile) ) wxRemoveFile( tmpFile );

        if( content.IsEmpty() )
        {
            if( aError )
            {
                bool pdftotextExists = wxFileExists(wxT("C:/msys64/ucrt64/bin/pdftotext.exe"));
                bool hasTesseract = wxFileExists(wxT("C:/msys64/ucrt64/bin/tesseract.exe"));
                *aError = _( "无法提取PDF文本。" );
                if( !pdftotextExists )
                    *aError += _( " pdftotext未安装。" );
                else if( hasTesseract )
                    *aError += _( " OCR已尝试但仍失败，PDF可能加密或损坏。" );
                else
                    *aError += _( " 可能是扫描图片PDF。安装OCR支持: pacman -S mingw-w64-ucrt-x86_64-tesseract-ocr mingw-w64-ucrt-x86_64-tesseract-data-chi-sim mingw-w64-ucrt-x86_64-tesseract-data-eng" );
            }
            return false;
        }
    }
    else if( ext==wxT("txt")||ext==wxT("md") )
    {
        wxFile file( aPath );
        if( !file.IsOpened() )
        {
            if(aError)*aError=_("无法打开文件（可能被占用）");
            return false;
        }
        if( !file.ReadAll(&content) || content.IsEmpty() )
        {
            if(aError)*aError=_("文件内容为空");
            return false;
        }
    }
    else
    {
        if(aError)*aError=_("不支持的文件格式: .")+ext;
        return false;
    }

    if( content.Length() < 20 )
    {
        if(aError)*aError=wxString::Format(_("提取内容过少(%d字符)"),(int)content.Length());
        return false;
    }

    if( aOutText ) *aOutText = content;
    if( aError ) aError->Clear();
    return true;
}


// ======================================================================
// 分块：把原始文本切成 ~400-900 字符的段落块（修复旧的按行切碎问题）
// ======================================================================
void AI_KNOWLEDGE_BASE::addTextAsChunks( const wxString& aSource, const wxString& aText )
{
    // Sanitize: strip non-printable chars that break JSON, keep whitespace
    wxString content;
    content.reserve( aText.Length() );
    for( size_t i=0; i<aText.Length(); i++ )
    {
        wxChar c = aText[i];
        if( (c>=32 && c<65535 && c!=0xFFFD) || c=='\n' || c=='\r' || c=='\t' )
            content += c;
    }
    content.Replace( wxT("\r\n"), wxT("\n") );
    content.Replace( wxT("\r"), wxT("\n") );

    const size_t TARGET = 700;   // soft target size per chunk
    const size_t HARD   = 1400;  // hard cap (split very long single lines)

    wxString title = wxFileName( aSource ).GetName();
    wxString cur;

    auto flush = [&]()
    {
        wxString t = cur.Strip( wxString::both );
        if( t.Length() >= 10 )
        {
            KB_CHUNK c; c.source = aSource; c.title = title; c.text = t;
            m_chunks.push_back( c );
        }
        cur.Clear();
    };

    wxStringTokenizer lines( content, wxT("\n"), wxTOKEN_RET_EMPTY_ALL );
    while( lines.HasMoreTokens() )
    {
        wxString line = lines.GetNextToken();
        wxString stripped = line.Strip( wxString::both );

        // Markdown header → becomes the title of following chunks
        if( stripped.StartsWith(wxT("## ")) || stripped.StartsWith(wxT("### "))
            || stripped.StartsWith(wxT("# ")) )
        {
            flush();
            title = stripped.AfterFirst(' ').Strip( wxString::both );
            continue;
        }

        // Blank line = paragraph boundary: flush if we already have a decent block
        if( stripped.IsEmpty() )
        {
            if( cur.Strip(wxString::both).Length() >= TARGET/2 )
                flush();
            continue;
        }

        // Pathologically long single line: hard-split it
        while( stripped.Length() > HARD )
        {
            flush();
            KB_CHUNK c; c.source=aSource; c.title=title; c.text=stripped.Left(HARD);
            m_chunks.push_back( c );
            stripped = stripped.Mid( HARD );
        }

        if( !cur.IsEmpty() ) cur += wxT("\n");
        cur += stripped;

        if( cur.Length() >= TARGET )
            flush();
    }
    flush();
}


void AI_KNOWLEDGE_BASE::writeCache( const wxString& aSourceName, const wxString& aText )
{
    wxString dir = getDefaultDir();
    wxString ext = wxFileName( aSourceName ).GetExt().Lower();

    // txt/md 直接以原名存入知识库目录；其它（pdf 等）存为 "<原名>.txt"
    wxString cacheName = ( ext==wxT("txt") || ext==wxT("md") )
                             ? aSourceName
                             : aSourceName + wxT(".txt");
    wxString cachePath = dir + wxFileName::GetPathSeparator() + cacheName;

    wxFile f;
    if( f.Create( cachePath, true /* overwrite */ ) )
    {
        f.Write( aText );
        f.Close();
    }
}


bool AI_KNOWLEDGE_BASE::addFile( const wxString& aPath, wxString* aError )
{
    wxString text;
    if( !extractFileText( aPath, &text, aError, nullptr ) )
        return false;

    addTextAsChunks( wxFileName( aPath ).GetFullName(), text );

    if( aError ) aError->Clear();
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

    // Per-file extraction result (filled by worker; no m_chunks access there)
    struct FileOut { wxString name, path, text, error; bool ok=false; bool processed=false; };
    std::vector<FileOut> outs( paths.size() );
    for( size_t i=0; i<paths.size(); i++ )
    {
        outs[i].path = paths[i];
        outs[i].name = wxFileName( paths[i] ).GetFullName();
    }

    WX_PROGRESS_REPORTER reporter( aParent, _( "导入知识库文档" ), 1, PR_CAN_ABORT );
    reporter.SetMaxProgress( (int) paths.size() );

    // Heavy extraction runs off the UI thread; the reporter methods are thread-safe.
    auto fut = std::async( std::launch::async, [&]()
    {
        for( size_t i=0; i<outs.size(); i++ )
        {
            if( reporter.IsCancelled() ) break;
            reporter.Report( wxString::Format( _( "正在处理 (%d/%d): %s" ),
                                               (int)i+1, (int)outs.size(), outs[i].name ) );
            outs[i].processed = true;
            outs[i].ok = extractFileText( outs[i].path, &outs[i].text, &outs[i].error, &reporter );
            reporter.AdvanceProgress();
        }
    } );

    // Keep the UI responsive + drive the cancellable progress dialog.
    while( fut.wait_for( std::chrono::milliseconds( 100 ) ) != std::future_status::ready )
        reporter.KeepRefreshing();
    fut.get();

    bool cancelled = reporter.IsCancelled();

    // Merge results + persist on the main thread.
    for( auto& o : outs )
    {
        if( !o.processed )
            continue;  // skipped because the user cancelled

        if( o.ok && !o.text.IsEmpty() )
        {
            int before = (int) m_chunks.size();
            addTextAsChunks( o.name, o.text );
            int added = (int) m_chunks.size() - before;

            if( added > 0 )
            {
                res.filesOk++;
                res.chunksAdded += added;
                res.log += wxString::Format( wxT("  OK  %s (%d段)\n"), o.name, added );
                writeCache( o.name, o.text );  // persist for next session
            }
            else
            {
                res.filesFailed++;
                res.log += wxString::Format( wxT("  FAIL  %s: %s\n"), o.name,
                                             _( "内容无法解析为有效段落" ) );
            }
        }
        else
        {
            res.filesFailed++;
            res.log += wxString::Format( wxT("  FAIL  %s: %s\n"), o.name,
                                         o.error.IsEmpty() ? _( "未知错误" ) : o.error );
        }
    }

    if( cancelled )
        res.log += _( "\n(已取消部分文件)" );

    res.log += wxString::Format( _( "\n成功:%d  失败:%d  知识库段落总数:%d" ),
                                 res.filesOk, res.filesFailed, (int)m_chunks.size() );
    return res;
}


int AI_KNOWLEDGE_BASE::loadFromDirectory( const wxString& aDir )
{
    m_knowledgeDir = aDir; m_chunks.clear();

    // 启动时只加载文本缓存（*.txt / *.md），不在 UI 线程重跑 PDF 提取/OCR。
    // 上传的 PDF 已在 uploadFile 中被缓存为 <名>.txt，会在此被加载。
    wxArrayString files;
    wxDir::GetAllFiles( aDir, &files, wxT("*.txt"), wxDIR_FILES );
    wxDir::GetAllFiles( aDir, &files, wxT("*.md"),  wxDIR_FILES );
    for( const wxString& p : files )
        addFile( p, nullptr );
    return (int)m_chunks.size();
}


void AI_KNOWLEDGE_BASE::clearDiskCache()
{
    wxString dir = getDefaultDir();
    wxArrayString files;
    wxDir::GetAllFiles( dir, &files, wxT("*.txt"), wxDIR_FILES );
    wxDir::GetAllFiles( dir, &files, wxT("*.md"),  wxDIR_FILES );
    for( const wxString& f : files )
        wxRemoveFile( f );
}


// ======================================================================
// 检索：中文友好的关键词评分
// ======================================================================
static inline bool kb_isCJK( wxChar c )
{
    return ( c>=0x4E00 && c<=0x9FFF )   // CJK Unified Ideographs
        || ( c>=0x3400 && c<=0x4DBF )   // Extension A
        || ( c>=0xF900 && c<=0xFAFF );  // Compatibility Ideographs
}

std::vector<wxString> AI_KNOWLEDGE_BASE::buildQueryTerms( const wxString& aQuery ) const
{
    std::vector<wxString> terms;
    wxString q = aQuery.Lower();

    // Latin/digit words (length >= 2)
    wxString word;
    for( size_t i=0; i<q.Length(); i++ )
    {
        wxChar c = q[i];
        if( (c>='a'&&c<='z') || (c>='0'&&c<='9') )
            word += c;
        else { if( word.Length()>=2 ) terms.push_back( word ); word.Clear(); }
    }
    if( word.Length()>=2 ) terms.push_back( word );

    // CJK: 2-grams from each run (single char if run length 1)
    wxString run;
    auto flushRun = [&]()
    {
        if( run.Length()==1 )
            terms.push_back( run );
        else
            for( size_t j=0; j+1<run.Length(); j++ ) terms.push_back( run.Mid(j,2) );
        run.Clear();
    };
    for( size_t i=0; i<q.Length(); i++ )
    {
        wxChar c = q[i];
        if( kb_isCJK(c) ) run += c;
        else flushRun();
    }
    flushRun();

    std::sort( terms.begin(), terms.end() );
    terms.erase( std::unique( terms.begin(), terms.end() ), terms.end() );
    return terms;
}

int AI_KNOWLEDGE_BASE::scoreText( const std::vector<wxString>& aTerms, const wxString& aText ) const
{
    if( aTerms.empty() ) return 0;
    wxString tl = aText.Lower();
    int score = 0, covered = 0;
    for( const wxString& t : aTerms )
    {
        int cnt = 0; int pos = 0;
        while( cnt < 3 )
        {
            int f = tl.find( t, pos );
            if( f == wxNOT_FOUND ) break;
            cnt++; pos = f + (int)t.Length();
        }
        if( cnt > 0 ) { covered++; score += cnt * (int)t.Length(); }
    }
    if( covered > 1 ) score += covered * 2;  // reward chunks matching many distinct terms
    return score;
}

wxString AI_KNOWLEDGE_BASE::keywordSearch( const wxString& aQuery, int aMax ) const
{
    if( m_chunks.empty() ) return wxEmptyString;
    std::vector<wxString> terms = buildQueryTerms( aQuery );
    std::vector<std::pair<int,size_t>> scored;
    for( size_t i=0; i<m_chunks.size(); i++ )
    { int s=scoreText(terms,m_chunks[i].text); if(s>0) scored.push_back({s,i}); }
    std::sort( scored.begin(), scored.end(), [](auto&a,auto&b){return a.first>b.first;} );
    wxString r; int c=0;
    for( auto&[sc,idx]:scored )
    { if(c++>=aMax)break; r+=wxString::Format(wxT("[%s - %s]\n%s\n\n"),m_chunks[idx].source,m_chunks[idx].title,m_chunks[idx].text); }
    return r;
}

wxString AI_KNOWLEDGE_BASE::retrieveContext( const wxString& aQuery, int aMaxChars ) const
{
    if( m_chunks.empty() ) return wxEmptyString;

    // Total footprint
    size_t total = 0;
    for( const auto& c : m_chunks ) total += c.text.Length() + c.title.Length() + 16;

    wxString out;

    // Small KB → inject everything, grouped by source.
    if( (int)total <= aMaxChars )
    {
        wxString lastSrc;
        for( const auto& c : m_chunks )
        {
            if( c.source != lastSrc ) { out += wxT("\n【") + c.source + wxT("】\n"); lastSrc = c.source; }
            out += c.text + wxT("\n\n");
        }
        return out;
    }

    // Large KB → rank chunks by the query and fill up to the budget.
    std::vector<wxString> terms = buildQueryTerms( aQuery );
    std::vector<std::pair<int,size_t>> scored;
    for( size_t i=0; i<m_chunks.size(); i++ )
    { int s=scoreText(terms,m_chunks[i].text); if(s>0) scored.push_back({s,i}); }
    std::sort( scored.begin(), scored.end(), [](auto&a,auto&b){return a.first>b.first;} );

    int used = 0;

    // No keyword hit at all → fall back to the start of the KB so the model
    // at least sees the document content.
    if( scored.empty() )
    {
        for( const auto& c : m_chunks )
        {
            wxString piece = wxString::Format( wxT("[%s - %s]\n%s\n\n"), c.source, c.title, c.text );
            if( used + (int)piece.Length() > aMaxChars ) break;
            out += piece; used += (int)piece.Length();
        }
        return out;
    }

    for( auto&[sc,idx] : scored )
    {
        const KB_CHUNK& c = m_chunks[idx];
        wxString piece = wxString::Format( wxT("[%s - %s]\n%s\n\n"), c.source, c.title, c.text );
        if( used + (int)piece.Length() > aMaxChars )
        {
            if( used == 0 ) out += piece.Left( aMaxChars );  // single huge chunk: truncate
            break;
        }
        out += piece; used += (int)piece.Length();
    }
    return out;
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
