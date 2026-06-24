/* KiCad AI - 知识库管理（PDF/txt/md 上传 + 错误日志） */
#pragma once
#include "ai_settings.h"
#include <map>
#include <vector>
#include <wx/string.h>
class wxWindow;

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

    wxString keywordSearch( const wxString& aQuery, int aMaxChunks=3 ) const;
    int      buildEmbeddings( const AI_SETTINGS& aSettings,
                              std::function<void(int,int)> aProgress=nullptr );
    wxString semanticSearch( const wxString& aQuery, int aMaxChunks=3 ) const;
    void     clear() { m_chunks.clear(); }

    static wxString getDefaultDir();
    static wxString extractPdfText( const wxString& aPath );

private:
    std::vector<KB_CHUNK> m_chunks;
    wxString m_knowledgeDir;

    int  keywordScore(const wxString&,const wxString&) const;
    float cosineSimilarity(const std::vector<float>&,const std::vector<float>&) const;

    // 返回 true 表示成功，error 输出错误信息
    bool addFile( const wxString& aPath, wxString* aError );
};
