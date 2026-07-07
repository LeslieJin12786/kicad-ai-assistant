/* KiCad AI - 知识库管理（PDF/txt/md 上传 + 检索） */
#pragma once
#include "ai_settings.h"
#include <functional>
#include <map>
#include <vector>
#include <wx/string.h>
class wxWindow;
class PROGRESS_REPORTER;

struct KB_CHUNK { wxString source, title, text; std::vector<float> embedding; };

struct KB_UPLOAD_RESULT
{
    int      chunksAdded = 0;
    int      filesOk     = 0;
    int      filesFailed = 0;
    wxString log;  // 详细日志：成功/失败的文件及原因
};

class AI_KNOWLEDGE_BASE
{
public:
    int loadFromDirectory( const wxString& aDir );
    KB_UPLOAD_RESULT uploadFile( wxWindow* aParent );

    const std::vector<KB_CHUNK>& chunks() const { return m_chunks; }
    int    chunkCount() const { return (int)m_chunks.size(); }
    bool   isEmpty()    const { return m_chunks.empty(); }

    /// 为给定查询挑选最相关的知识库文本，总长度不超过 aMaxChars。
    /// 知识库很小则整体注入；较大则按查询相关度排序取高分片段。
    wxString retrieveContext( const wxString& aQuery, int aMaxChars ) const;

    wxString keywordSearch( const wxString& aQuery, int aMaxChunks=3 ) const;
    int      buildEmbeddings( const AI_SETTINGS& aSettings,
                              std::function<void(int,int)> aProgress=nullptr );
    wxString semanticSearch( const wxString& aQuery, int aMaxChunks=3 ) const;
    void     clear() { m_chunks.clear(); }

    static wxString getDefaultDir();
    static wxString extractPdfText( const wxString& aPath );

    /// Delete all cached knowledge files from disk (scoped to getDefaultDir() only).
    static void clearDiskCache();

private:
    std::vector<KB_CHUNK> m_chunks;
    wxString m_knowledgeDir;

    // 纯文本提取（不改动 m_chunks，可安全在工作线程调用）。
    // aReporter 非空时用于 OCR 逐页进度与取消检查。
    bool extractFileText( const wxString& aPath, wxString* aOutText, wxString* aError,
                          PROGRESS_REPORTER* aReporter = nullptr );
    // 将原始文本切分为可检索的段落并追加到 m_chunks（主线程调用）。
    void addTextAsChunks( const wxString& aSource, const wxString& aText );
    // 将提取到的文本落盘到知识库目录，实现跨会话保留、避免重复 OCR。
    void writeCache( const wxString& aSourceName, const wxString& aText );

    // 查询评分（对中文友好：拉丁词 + CJK 2-gram）。
    std::vector<wxString> buildQueryTerms( const wxString& aQuery ) const;
    int   scoreText( const std::vector<wxString>& aTerms, const wxString& aText ) const;
    float cosineSimilarity(const std::vector<float>&,const std::vector<float>&) const;

    // 返回 true 表示成功，error 输出错误信息
    bool addFile( const wxString& aPath, wxString* aError );
};
