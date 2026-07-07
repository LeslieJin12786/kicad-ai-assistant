/* KiCad AI - WebView 聊天面板 (最小可用版) */
#include "ai_chat_webview.h"
#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>
#include <wx/file.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/log.h>

wxDEFINE_EVENT( AIWV_DONE, wxThreadEvent );

// ---- HTML 模板 ----
static const char* HTML = R"RAW(
<!DOCTYPE html><html lang="zh-CN"><head><meta charset="UTF-8">
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font:14px/1.5 "Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;color:#1a1a1a;background:#f0f2f5;height:100vh;display:flex;flex-direction:column;overflow:hidden}
.hdr{background:#fff;height:48px;line-height:48px;padding:0 16px;border-bottom:1px solid #e8e8e8;display:flex;align-items:center}
.hdr .t{font-size:16px;font-weight:700;color:#1a1a1a;flex:1}
.bar{background:#f8f9fa;height:40px;padding:0 16px;display:flex;align-items:center;gap:16px;border-bottom:1px solid #eee}
.bar button{background:none;border:none;color:#666;font-size:13px;cursor:pointer;padding:4px 8px;border-radius:4px;font-family:inherit;transition:all .15s}
.bar button:hover{color:#1a1a1a;background:rgba(0,0,0,.05)}
#msgs{flex:1;overflow-y:auto;padding:16px;display:flex;flex-direction:column;gap:10px}
.msg{max-width:75%;padding:12px 16px;border-radius:14px;font-size:14px;line-height:1.6;white-space:pre-wrap;word-break:break-word;animation:fade .25s}
.msg.u{align-self:flex-end;background:#0088ff;color:#fff;border-bottom-right-radius:4px;box-shadow:0 2px 4px rgba(0,136,255,.25)}
.msg.a{align-self:flex-start;background:#fff;color:#1a1a1a;border-bottom-left-radius:4px;border:1px solid #eaeaea;box-shadow:0 1px 3px rgba(0,0,0,.06)}
@keyframes fade{from{opacity:0;transform:translateY(8px)}to{opacity:1;transform:translateY(0)}}
.think{display:flex;align-items:center;gap:4px;padding:8px 14px;color:#999;font-size:13px}
.think .d{width:6px;height:6px;border-radius:3px;background:#0088ff;animation:b 1.4s infinite}
.think .d:nth-child(2){animation-delay:.16s}.think .d:nth-child(3){animation-delay:.32s}
@keyframes b{0%,80%,100%{opacity:.3;transform:scale(.7)}40%{opacity:1;transform:scale(1)}}
.inp{background:#fff;min-height:56px;padding:8px 16px;display:flex;align-items:flex-end;gap:10px;border-top:1px solid #e8e8e8}
.inp textarea{flex:1;border:none;outline:none;padding:10px 14px;font:14px/1.5 inherit;resize:none;max-height:100px;min-height:36px;border-radius:8px;background:#f5f6f7;transition:background .2s}
.inp textarea:focus{background:#fff;box-shadow:0 0 0 2px rgba(0,136,255,.15)}
.inp .send{background:#0088ff;color:#fff;border:none;padding:10px 24px;border-radius:8px;font:14px inherit;font-weight:500;cursor:pointer;white-space:nowrap;transition:background .2s}
.inp .send:hover{background:#0073e6}
.inp .send:disabled{opacity:.4;cursor:default}
</style></head><body>
<div class="hdr"><div class="t">AI 助手</div></div>
<div class="bar">
<button onclick="engine('templates')">评审模板</button>
<button onclick="engine('settings')">设置</button>
<button onclick="engine('clear')">清空对话</button>
</div>
<div id="msgs"></div>
<div class="inp">
<textarea id="tx" rows="1" placeholder="输入问题，Enter 发送..." onkeydown="if(event.key==='Enter'&&!event.shiftKey){event.preventDefault();send()}"></textarea>
<button class="send" id="sb" onclick="send()">发送</button>
</div>
<script>
function add(r,t){
 var d=document.getElementById('msgs'),m=document.createElement('div');m.className='msg '+r;m.textContent=t;d.appendChild(m);d.scrollTop=d.scrollHeight
}
function thinking(b){
 var s=document.getElementById('msgs'),e=s.querySelector('.think');
 if(b&&!e){e=document.createElement('div');e.className='think';e.innerHTML='<div class="d"></div><div class="d"></div><div class="d"></div>思考中...';s.appendChild(e);s.scrollTop=s.scrollHeight}
 if(!b&&e) e.remove()
}
function enable(b){document.getElementById('sb').disabled=!b;document.getElementById('tx').disabled=!b}
function send(){
 var t=document.getElementById('tx').value.trim();if(!t||!window.kicad)return;
 add('u',t);document.getElementById('tx').value='';enable(false);thinking(true);
 window.kicad.postMessage(JSON.stringify({type:'chat',text:t}))
}
function engine(cmd){ if(window.kicad) window.kicad.postMessage(JSON.stringify({type:cmd})) }
// Called from C++
function onMsg(role,text){ thinking(false); add(role,text); enable(true) }
function onStream(text){ var ms=document.querySelectorAll('.msg.a'),m=ms[ms.length-1];
 if(!m||m.dataset.done){m=document.createElement('div');m.className='msg a';document.getElementById('msgs').appendChild(m)}
 m.textContent+=text;document.getElementById('msgs').scrollTop=document.getElementById('msgs').scrollHeight
}
function onStreamEnd(text){
 var ms=document.querySelectorAll('.msg.a'),m=ms[ms.length-1];
 if(m){m.dataset.done='1';m.textContent=text}
 thinking(false);enable(true);
}
</script></body></html>
)RAW";

// ---- C++ 实现 ----
AI_CHAT_WEBVIEW::AI_CHAT_WEBVIEW( wxWindow* parent )
    : WEBVIEW_PANEL( parent, wxID_ANY, wxDefaultPosition, wxSize(400,550) ),
      m_busy(false), m_ok(false), m_cancelled(false), m_w(nullptr)
{
    m_cfg = ai_settings_load();
    m_llm.setSettings( m_cfg );

    Bind( wxEVT_WEBVIEW_LOADED, &AI_CHAT_WEBVIEW::onLoaded, this );
    Bind( AIWV_DONE, &AI_CHAT_WEBVIEW::onDone, this );
    m_timer.SetOwner( this );
    Bind( wxEVT_TIMER, &AI_CHAT_WEBVIEW::onTimer, this );

    // Register handler then load page
    AddMessageHandler( wxT("kicad"), [this](const wxString& j){ onJsMsg(j); } );

    // Write HTML to temp file
    wxFileName fn = wxFileName::CreateTempFileName( wxT("ka") );
    fn.SetExt( wxT("html") );
    {
        wxFile f( fn.GetFullPath(), wxFile::write );
        f.Write( wxString::FromUTF8( HTML ) );
    }
    LoadURL( wxT("file:///") + fn.GetFullPath() );
}

AI_CHAT_WEBVIEW::~AI_CHAT_WEBVIEW()
{
    m_cancelled = true;
    if( m_w )
    {
        if( m_w->joinable() )
            m_w->detach();
        delete m_w;
    }
}

void AI_CHAT_WEBVIEW::onLoaded(wxWebViewEvent&)
{
    if(m_ok) return;
    m_ok = true;
    // Manually register script handler (belt-and-suspenders)
    wxWebView* wv = GetWebView();
    if( wv ) wv->AddScriptMessageHandler( wxT("kicad") );
}

void AI_CHAT_WEBVIEW::onJsMsg( const wxString& json )
{
    wxLogDebug( wxT("AI JS: %s"), json );
    nlohmann::json j;
    try { j = nlohmann::json::parse( json.ToStdString() ); } catch(...) { return; }
    wxString t = wxString::FromUTF8( j.value("type","") );

    if( t == wxT("chat") )
    {
        wxString text = wxString::FromUTF8( j.value("text","") );
        if( text.IsEmpty() ) return;
        if( !m_llm.isConfigured() )
        {
            RunScriptAsync( wxT("onMsg('a','请先在设置中配置API。')") );
            return;
        }
        sendToLlm( text );
    }
    else if( t == wxT("clear") )
    {
        RunScriptAsync( wxT("document.getElementById('msgs').innerHTML='';onMsg('a','对话已清空。')") );
    }
    else if( t == wxT("settings") )
    {
        if( ai_settings_show_dialog( this, m_cfg ) )
        {
            m_llm.setSettings( m_cfg );
            RunScriptAsync( wxT("onMsg('a','设置已保存。')") );
        }
    }
    else if( t == wxT("templates") )
    {
        RunScriptAsync( wxT("onMsg('a','评审模板功能开发中。')") );
    }
}

void AI_CHAT_WEBVIEW::onTimer(wxTimerEvent&)
{
    wxString s;
    { std::lock_guard<std::mutex> lk(m_mx); if(m_buf.IsEmpty()) return; s = m_buf; m_buf.Clear(); }
    wxString escaped = s; escaped.Replace(wxT("\\"),wxT("\\\\")); escaped.Replace(wxT("'"),wxT("\\'"));
    escaped.Replace(wxT("\n"),wxT("\\n")); escaped.Replace(wxT("\r"),wxT(""));
    RunScriptAsync( wxT("onStream('") + escaped + wxT("')") );
}

void AI_CHAT_WEBVIEW::onDone(wxThreadEvent& e)
{
    m_timer.Stop();
    wxString f = e.GetString();
    { std::lock_guard<std::mutex> lk(m_mx); if(!m_buf.IsEmpty()){ f+=m_buf; m_buf.Clear(); } }
    wxString escaped = f; escaped.Replace(wxT("\\"),wxT("\\\\")); escaped.Replace(wxT("'"),wxT("\\'"));
    escaped.Replace(wxT("\n"),wxT("\\n"));
    RunScriptAsync( wxT("onStreamEnd('") + escaped + wxT("')") );
    if( !f.IsEmpty() && !f.StartsWith(wxT("HTTP")) && !f.StartsWith(wxT("CURL")) )
        m_llm.addAssistantMessage( f );
    if(m_w){ if(m_w->joinable()) m_w->join(); delete m_w; m_w=nullptr; }
    m_busy = false;
}

void AI_CHAT_WEBVIEW::sendToLlm( const wxString& text )
{
    if(m_busy) return;
    m_busy = true;
    m_buf.Clear();

    wxString sp = m_ctx;
    bool isAnt = m_cfg.endpoint.Lower().Contains(wxT("anthropic"));
    nlohmann::json req;
    req["model"] = m_cfg.model.ToStdString();
    req["max_tokens"] = 3000;
    if( isAnt )
    {
        // Anthropic format: system is top-level, not in messages
        req["system"] = sp.ToStdString();
        req["messages"] = { {{"role","user"},{"content",text.ToStdString()}} };
        req["stream"] = true;
    }
    else
    {
        req["stream"] = true;
        req["temperature"] = 0.3;
        req["messages"] = { {{"role","system"},{"content",sp.ToStdString()}}, {{"role","user"},{"content",text.ToStdString()}} };
    }

    wxString body = wxString::FromUTF8( req.dump() );
    wxString ep = m_cfg.endpoint;
    // Anthropic endpoint: ensure /v1/messages suffix
    if( isAnt && !ep.Contains(wxT("/v1/messages")) )
        ep += wxT("/v1/messages");
    wxString ak = m_cfg.apiKey;
    std::mutex& mx = m_mx;
    wxString& buf = m_buf;
    std::atomic<bool>& cancelled = m_cancelled;
    wxWeakRef<AI_CHAT_WEBVIEW> selfRef( this );

    m_timer.Start( 60 );
    m_w = new std::thread( [ep,ak,body,isAnt,&mx,&buf,&cancelled,selfRef]()
    {
        KICAD_CURL_EASY c;
        c.SetURL( ep.ToStdString() );
        c.SetHeader( "Content-Type", "application/json" );
        c.SetHeader( "Authorization", "Bearer " + ak.ToStdString() );
        // Anthropic needs x-api-key header, not Bearer
        if( isAnt ) {
            c.SetHeader( "x-api-key", ak.ToStdString() );
            c.SetHeader( "anthropic-version", "2023-06-01" );
        }
        c.SetPostFields( body.ToStdString() );
        c.SetTimeout( 180 );
        c.SetStallTimeout( 10, 30 );

        wxString r;
        std::string lineBuf;  // raw bytes; split on '\n' before UTF-8 decoding so a
                               // multi-byte character split across chunks isn't corrupted

        auto processLine = [&]( const wxString& t )
        {
            if( isAnt )
            {
                // Anthropic SSE: data: {"type":"content_block_delta","delta":{"type":"text_delta","text":"..."}}
                if( t.StartsWith( wxT("data: ") ) )
                {
                    try {
                        auto j = nlohmann::json::parse( t.Mid(6).ToStdString() );
                        if( j.value("type","") == "content_block_delta" &&
                            j.contains("delta") && j["delta"].value("type","") == "text_delta" )
                        {
                            wxString txt = wxString::FromUTF8( j["delta"]["text"].get<std::string>() );
                            r += txt;
                            { std::lock_guard<std::mutex> lk(mx); buf += txt; }
                        }
                    } catch(...) {}
                }
            }
            else
            {
                // OpenAI SSE: data: {"choices":[{"delta":{"content":"..."}}]}
                if( t.StartsWith( wxT("data: ") ) && t != wxT("data: [DONE]") )
                {
                    try {
                        auto j = nlohmann::json::parse( t.Mid(6).ToStdString() );
                        if( j.contains("choices") && !j["choices"].empty() &&
                            j["choices"][0].contains("delta") &&
                            j["choices"][0]["delta"].contains("content") )
                        {
                            wxString txt = wxString::FromUTF8( j["choices"][0]["delta"]["content"].get<std::string>() );
                            r += txt;
                            { std::lock_guard<std::mutex> lk(mx); buf += txt; }
                        }
                    } catch(...) {}
                }
            }
        };

        c.SetChunkCallback( [&]( const std::string& chunk )
        {
            if( cancelled || c.GetResponseStatusCode() != 200 )
                return;

            lineBuf.append( chunk );

            size_t pos;
            while( ( pos = lineBuf.find( '\n' ) ) != std::string::npos )
            {
                wxString t = wxString::FromUTF8( lineBuf.substr( 0, pos ) ).Strip( wxString::both );
                lineBuf.erase( 0, pos + 1 );
                processLine( t );
            }
        } );

        int cr = c.Perform();

        if( cr == 0 && c.GetResponseStatusCode() == 200 )
        {
            // Flush a trailing line that never got a terminating '\n'.
            if( !cancelled && !lineBuf.empty() )
                processLine( wxString::FromUTF8( lineBuf ).Strip( wxString::both ) );
        }
        else
        {
            r = wxString::Format( wxT("API错误 HTTP %ld"), c.GetResponseStatusCode() );
        }

        // Only queue event if the dialog is still alive
        if( AI_CHAT_WEBVIEW* self = selfRef.get() )
        {
            auto* ev = new wxThreadEvent( AIWV_DONE );
            ev->SetString( r );
            wxQueueEvent( self, ev );
        }
    } );
}
