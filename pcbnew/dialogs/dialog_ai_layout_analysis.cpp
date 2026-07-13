/* KiCad AI PCB助手 - 中文界面 + 完整上下文 + 评审模板 + 知识库 */
#include "dialog_ai_layout_analysis.h"
#include <board.h>
#include <board_design_settings.h>
#include <footprint.h>
#include <kicad_curl/kicad_curl_easy.h>
#include <ai/pcb_geometry_analyzer.h>
#include <marker_base.h>
#include <pcb_edit_frame.h>
#include <pcb_marker.h>
#include <pcb_track.h>
#include <zone.h>
#include <nlohmann/json.hpp>
#include <wx/button.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>
wxDEFINE_EVENT(PCB_STREAM_DONE,wxThreadEvent);

DIALOG_AI_LAYOUT_ANALYSIS::DIALOG_AI_LAYOUT_ANALYSIS(PCB_EDIT_FRAME* aParent):
    DIALOG_SHIM(aParent,wxID_ANY,_("AI PCB助手"),wxDefaultPosition,wxSize(880,640),
                wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER|wxMAXIMIZE_BOX|wxMINIMIZE_BOX),
    m_worker(nullptr),m_busy(false),m_frame(aParent),m_board(nullptr),m_loaded(false)
{
    m_s=ai_settings_load();m_llm.setSettings(m_s);
    auto* ms=new wxBoxSizer(wxVERTICAL);
    m_display=new wxTextCtrl(this,wxID_ANY,wxEmptyString,wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_READONLY|wxTE_RICH2);
    m_display->SetFont(wxFont(10,wxFONTFAMILY_TELETYPE,wxFONTSTYLE_NORMAL,wxFONTWEIGHT_NORMAL));
    m_display->SetValue(_("点击「加载PCB」开始，然后输入问题或选择评审模板。\n命令: 找<位号> 网<网络名> 概览 帮助\n"));
    m_display->SetMinSize(wxSize(-1,300));ms->Add(m_display,1,wxEXPAND|wxALL,10);
    auto* is=new wxBoxSizer(wxHORIZONTAL);
    m_input=new wxTextCtrl(this,wxID_ANY,wxEmptyString,wxDefaultPosition,wxDefaultSize,wxTE_PROCESS_ENTER);
    m_input->SetHint(_("输入问题或命令..."));is->Add(m_input,1,wxEXPAND|wxRIGHT,5);
    m_sendBtn=new wxButton(this,wxID_ANY,_("发送"));is->Add(m_sendBtn,0,wxEXPAND);
    ms->Add(is,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,10);
    auto* bs=new wxBoxSizer(wxHORIZONTAL);
    m_loadBtn=new wxButton(this,wxID_ANY,_("加载PCB"));
    m_loadBtn->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onLoad,this);bs->Add(m_loadBtn,0,wxRIGHT,10);
    auto* tb=new wxButton(this,wxID_ANY,_("评审模板"));tb->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onTemplates,this);bs->Add(tb,0,wxRIGHT,10);
    auto* kb=new wxButton(this,wxID_ANY,_("知识库"));kb->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onKnowledge,this);bs->Add(kb,0,wxRIGHT,10);
    auto* sb=new wxButton(this,wxID_ANY,_("设置"));sb->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onSettings,this);bs->Add(sb,0,wxRIGHT,10);
    auto* cb=new wxButton(this,wxID_ANY,_("清空对话"));cb->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onClear,this);bs->Add(cb,0,wxRIGHT,10);
    auto* cl=new wxButton(this,wxID_ANY,_("关闭"));cl->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){doClose();});bs->Add(cl,0);
    ms->Add(bs,0,wxALIGN_CENTER_HORIZONTAL|wxBOTTOM,10);
    m_sendBtn->Bind(wxEVT_BUTTON,&DIALOG_AI_LAYOUT_ANALYSIS::onSend,this);
    m_input->Bind(wxEVT_TEXT_ENTER,&DIALOG_AI_LAYOUT_ANALYSIS::onEnter,this);
    m_timer.SetOwner(this);Bind(wxEVT_TIMER,&DIALOG_AI_LAYOUT_ANALYSIS::onStreamTimer,this);
    Bind(PCB_STREAM_DONE,&DIALOG_AI_LAYOUT_ANALYSIS::onStreamDone,this);
    wxString kd=wxStandardPaths::Get().GetUserConfigDir()+wxT("\\kicad\\knowledge");
    m_kb.loadFromDirectory(kd);

    // Replace DIALOG_SHIM's default close handler — both the X button and the
    // "关闭" button now go through doClose() which hides without destroying.
    disableCloseHandler();
    Bind( wxEVT_CLOSE_WINDOW, [this]( wxCloseEvent& evt )
    {
        evt.Veto();
        doClose();
    } );

    SetSizer(ms);Layout();m_input->SetFocus();finishDialogSettings();

    // Taskbar icon: set WS_EX_APPWINDOW NOW, before the first Show(true),
    // so Windows creates the taskbar button from the start.
    m_savedSize = wxSize( 880, 640 );
    m_preMinimizeSize = m_savedSize;
#ifdef __WXMSW__
    {
        HWND hwnd = GetHandle();
        if( hwnd )
            SetWindowLongPtr( hwnd, GWL_EXSTYLE,
                              GetWindowLongPtr( hwnd, GWL_EXSTYLE ) | WS_EX_APPWINDOW );
    }
#endif

    // Save & restore size across minimize/restore.  Use native SetWindowPos
    // so wxWidgets' sizer Layout() cannot override the restored dimension.
    Bind( wxEVT_ICONIZE, [this]( wxIconizeEvent& evt )
    {
        if( evt.IsIconized() )
            m_preMinimizeSize = m_savedSize;
        else if( m_preMinimizeSize != wxDefaultSize )
        {
            CallAfter( [this]()
            {
#ifdef __WXMSW__
                HWND hwnd = GetHandle();
                if( hwnd )
                    SetWindowPos( hwnd, nullptr, 0, 0,
                                  m_preMinimizeSize.x, m_preMinimizeSize.y,
                                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE );
#else
                SetSize( m_preMinimizeSize );
#endif
            } );
        }
    } );
    Bind( wxEVT_SIZE, [this]( wxSizeEvent& evt )
    {
        if( !IsIconized() )
            m_savedSize = evt.GetSize();
        evt.Skip();
    } );
}

void DIALOG_AI_LAYOUT_ANALYSIS::doClose()
{
    SaveControlState();
    m_cancelled = true;
    m_timer.Stop();
    if( !m_s.kbPersistMemory ) { m_kb.clear(); AI_KNOWLEDGE_BASE::clearDiskCache(); }

    // Use wxDialog::Show(false) directly — bypass DIALOG_SHIM::Show which has
    // extra side-effects that can interfere with hiding during event processing.
    wxDialog::Show( false );
}

DIALOG_AI_LAYOUT_ANALYSIS::~DIALOG_AI_LAYOUT_ANALYSIS()
{
    m_cancelled = true;
    m_timer.Stop();
    if( m_worker && m_worker->joinable() )
    {
        m_worker->detach();
        delete m_worker;
        m_worker = nullptr;
    }
}
void DIALOG_AI_LAYOUT_ANALYSIS::append(const wxString& r,const wxString& m)
{ m_display->AppendText(wxString::Format(wxT("%s> %s\n\n"),r,m)); }
void DIALOG_AI_LAYOUT_ANALYSIS::onSettings(wxCommandEvent&)
{ if(ai_settings_show_dialog(this,m_s,true)){m_llm.setSettings(m_s);m_llm.clearHistory();append(_("AI"),_("设置已更新。"));} }
void DIALOG_AI_LAYOUT_ANALYSIS::onClear(wxCommandEvent&)
{ m_llm.clearHistory();m_kb.clear();m_display->Clear();append(_("AI"),_("对话已清空。")); }
void DIALOG_AI_LAYOUT_ANALYSIS::onLoad(wxCommandEvent&)
{ if(!m_frame||!m_frame->GetBoard()){append(_("AI"),_("请先打开PCB文件。"));return;}
    m_board=m_frame->GetBoard(); m_display->AppendText(wxString::Format(
    _("AI> 已加载PCB：%d个元件 %u个网络 %d条走线 %d个过孔 %d个覆铜区域\n知识库：%d篇\n\n"),
    (int)m_board->Footprints().size(),m_board->GetNetCount(),(int)m_board->Tracks().size(),
    [&](){int v=0;for(PCB_TRACK*t:m_board->Tracks())if(t->Type()==PCB_VIA_T)v++;return v;}(),
    (int)m_board->Zones().size(),m_kb.chunkCount())); m_loaded=true; }

void DIALOG_AI_LAYOUT_ANALYSIS::onTemplates(wxCommandEvent&)
{
    auto groups=get_review_templates(); wxArrayString items; std::vector<wxString> names;
    for(auto& g:groups) for(auto& t:g.templates) { if(g.label.Contains(wxT("PCB"))||g.label.Contains(wxT("布局")))
    { items.Add(g.label+wxT(" / ")+t.name+wxT(" - ")+t.description); names.push_back(t.name); } }
    wxMultiChoiceDialog dlg(this,_("选择评审模板（可多选）"),_("评审模板"),items);
    if(dlg.ShowModal()!=wxID_OK) return;
    m_templates.Clear(); for(int idx:dlg.GetSelections()) m_templates.Add(names[idx]);
    if(m_templates.IsEmpty()){append(_("AI"),_("未选择模板。"));return;}
    wxString msg=_("已选择评审模板：\n"); for(const auto& n:m_templates) msg+=wxT("  - ")+n+wxT("\n");
    append(_("AI"),msg);
}
void DIALOG_AI_LAYOUT_ANALYSIS::onKnowledge(wxCommandEvent&)
{ auto res=m_kb.uploadFile(this); if(!res.log.IsEmpty())append(_("知识库"),res.log); }

wxString DIALOG_AI_LAYOUT_ANALYSIS::fullContext() const
{
    if(!m_board) return _("无PCB数据。");
    // D4: 智能上下文构建（DRC详情 + 网络间距 + 层叠 + 基础信息）
    wxString ctx = PcbGeom::buildSmartContext( m_board, 4000 );

    // 补充基础信息
    wxString base;
    base.Printf(wxT("PCB:%s 层数:%d 元件:%d 网络:%u 走线:%d 过孔:%d 覆铜:%d\n"),
            m_board->GetFileName(),m_board->GetCopperLayerCount(),
            (int)m_board->Footprints().size(),m_board->GetNetCount(),
            (int)m_board->Tracks().size(),
            [&](){int v=0;for(PCB_TRACK*t:m_board->Tracks())if(t->Type()==PCB_VIA_T)v++;return v;}(),
            (int)m_board->Zones().size());

    BOX2I bb=m_board->ComputeBoundingBox(false,false);
    base+=wxString::Format(_("尺寸:%.1fx%.1fmm 规则:线宽>=%.3f 间距>=%.3f 过孔>=%.3f 钻孔>=%.3fmm\n"),
            pcbIUScale.IUTomm(bb.GetWidth()),pcbIUScale.IUTomm(bb.GetHeight()),
            pcbIUScale.IUTomm(m_board->GetDesignSettings().m_TrackMinWidth),
            pcbIUScale.IUTomm(m_board->GetDesignSettings().m_MinClearance),
            pcbIUScale.IUTomm(m_board->GetDesignSettings().m_ViasMinSize),
            pcbIUScale.IUTomm(m_board->GetDesignSettings().m_MinThroughDrill));

    // D2: 元件简要列表（每个一行）
    base+=wxString::Format(_("\n元件(%d):\n"),(int)m_board->Footprints().size());
    for(FOOTPRINT* fp:m_board->Footprints()){
        VECTOR2I p=fp->GetPosition(); const char* at=(fp->GetAttributes()&FP_SMD)?"SMD":(fp->GetAttributes()&FP_THROUGH_HOLE)?"插件":"其他";
        base+=wxString::Format(wxT("%s:%s[%s]%s %.1f,%.1f %d焊盘\n"),fp->GetReference(),fp->GetValue(),at,
                m_board->GetLayerName(fp->GetLayer()),p.x/1e6,p.y/1e6,(int)fp->Pads().size()); }

    return base + wxT("\n") + ctx;
}
wxString DIALOG_AI_LAYOUT_ANALYSIS::systemPrompt() const
{
    wxString p;
    if(!m_templates.IsEmpty()){ p+=_("你是一位资深PCB工程师，请按以下标准评审：\n\n"); for(const auto& tn:m_templates){auto pr=find_template_prompt(tn);if(!pr.IsEmpty())p+=pr+wxT("\n\n---\n\n");} }
    else p+=_("你是一位资深PCB工程师，请基于以下PCB数据回答用户问题。回答要专业、准确、简洁。\n\n");
    if(!m_kb.isEmpty()){
        p+=wxT("## 知识库文档\n"); wxString ls;
        for(const auto& c:m_kb.chunks()){ if(c.source!=ls){ls=c.source;p+=wxT("- ")+c.source+wxT("\n");} } }
    p+=wxT("## PCB完整数据\n")+fullContext(); return p;
}

void DIALOG_AI_LAYOUT_ANALYSIS::onStreamTimer(wxTimerEvent&)
{ wxString n;{std::lock_guard<std::mutex> lk(m_mutex);if(m_partial.IsEmpty())return;n=m_partial;m_partial.Clear();}m_display->AppendText(n); }
void DIALOG_AI_LAYOUT_ANALYSIS::onStreamDone(wxThreadEvent& e)
{ m_timer.Stop();m_busy=false;wxString f=e.GetString();
    {std::lock_guard<std::mutex> lk(m_mutex);if(!m_partial.IsEmpty()){m_display->AppendText(m_partial);f+=m_partial;m_partial.Clear();}}
    m_display->AppendText(wxT("\n\n")); if(f.IsEmpty()) m_display->AppendText(_("错误：未收到回复。请检查API设置。\n\n")); else m_llm.addAssistantMessage(f);
    m_sendBtn->Enable();m_input->Enable();m_input->SetFocus();
    if(m_worker){if(m_worker->joinable())m_worker->join();delete m_worker;m_worker=nullptr;} }
void DIALOG_AI_LAYOUT_ANALYSIS::sendToLlm(const wxString& aInput)
{
    m_busy=true;m_pending=aInput;m_partial.Clear(); wxString sp=systemPrompt();
    if(!m_kb.isEmpty()){
        wxString kb=m_kb.retrieveContext(aInput,8000);
        if(!kb.IsEmpty()) sp+=wxT("\n## 知识库参考资料\n")+kb+wxT("\n"); }
    nlohmann::json req;req["model"]=m_s.model.ToStdString();req["temperature"]=0.3;req["max_tokens"]=3000;req["stream"]=true;
    req["messages"]={{{"role","system"},{"content",sp.ToStdString()}},{{"role","user"},{"content",aInput.ToStdString()}}};
    wxString body=wxString::FromUTF8(req.dump()),ep=m_s.endpoint,ak=m_s.apiKey;
    std::mutex& mx=m_mutex;wxString& pr=m_partial;std::atomic<bool>& cancelled=m_cancelled;
    wxWeakRef<DIALOG_AI_LAYOUT_ANALYSIS> selfRef(this);
    m_display->AppendText(wxT("AI> "));m_sendBtn->Enable(false);m_input->Enable(false);m_timer.Start(60);
    m_worker=new std::thread([ep,ak,body,&mx,&pr,&cancelled,selfRef](){
        KICAD_CURL_EASY curl;curl.SetURL(ep.ToStdString());curl.SetHeader("Content-Type","application/json");
        curl.SetHeader("Authorization","Bearer "+ak.ToStdString());curl.SetPostFields(body.ToStdString());
        curl.SetTimeout(180);curl.SetStallTimeout(10,30);
        wxString r; std::string lineBuf;
        auto processLine=[&](const wxString& t){
            if(t.StartsWith(wxT("data: "))&&t!=wxT("data: [DONE]"))try{
                auto c=nlohmann::json::parse(t.Mid(6).ToStdString());
                if(c.contains("choices")&&!c["choices"].empty()&&c["choices"][0].contains("delta")&&c["choices"][0]["delta"].contains("content"))
                {wxString txt=wxString::FromUTF8(c["choices"][0]["delta"]["content"].get<std::string>());r+=txt;{std::lock_guard<std::mutex> lk(mx);pr+=txt;}}
            }catch(...){} };
        curl.SetChunkCallback([&](const std::string& chunk){
            if(cancelled||curl.GetResponseStatusCode()!=200)return;
            lineBuf.append(chunk);
            size_t pos;
            while((pos=lineBuf.find('\n'))!=std::string::npos){
                wxString t=wxString::FromUTF8(lineBuf.substr(0,pos)).Strip(wxString::both);
                lineBuf.erase(0,pos+1);processLine(t);} });
        int cr=curl.Perform();
        if(cr==0&&curl.GetResponseStatusCode()==200){
            if(!cancelled&&!lineBuf.empty())processLine(wxString::FromUTF8(lineBuf).Strip(wxString::both));
        } else if(cr!=0){ r=_("CURL错误: ")+wxString::FromUTF8(curl.GetErrorText(cr)); {std::lock_guard<std::mutex> lk(mx);pr=r;}
        } else { long hc=curl.GetResponseStatusCode(); r=hc>0?wxString::Format(_("API错误 HTTP %ld"),hc):_("网络超时。"); {std::lock_guard<std::mutex> lk(mx);pr=r;} }
        if(DIALOG_AI_LAYOUT_ANALYSIS* self=selfRef.get()){auto* ev=new wxThreadEvent(PCB_STREAM_DONE);ev->SetString(r);wxQueueEvent(self,ev);}});
}
void DIALOG_AI_LAYOUT_ANALYSIS::onSend(wxCommandEvent&)
{
    if(m_busy)return; wxString input=m_input->GetValue().Strip(wxString::both);if(input.IsEmpty())return;
    m_display->AppendText(wxString::Format(wxT("You> %s\n\n"),input));m_input->Clear();
    if(!m_loaded){m_display->AppendText(_("AI> 请先点击「加载PCB」。\n\n"));return;}
    wxString cmd=input.BeforeFirst(' '),args=input.AfterFirst(' ');args.Trim(false);cmd.MakeLower();
    if(cmd==wxT("帮助")||cmd==wxT("help")) m_display->AppendText(wxString::Format(wxT("AI> %s\n\n"),cmdHelp()));
    else if(cmd==wxT("概览")||cmd==wxT("summary")) m_display->AppendText(wxString::Format(wxT("AI> %s\n\n"),cmdSummary()));
    else if(cmd==wxT("找")||cmd==wxT("find")) m_display->AppendText(wxString::Format(wxT("AI> %s\n\n"),args.IsEmpty()?_("用法: 找 <位号>"):cmdFind(args)));
    else if(cmd==wxT("网")||cmd==wxT("net")) m_display->AppendText(wxString::Format(wxT("AI> %s\n\n"),args.IsEmpty()?_("用法: 网 <网络名>"):cmdNet(args)));
    else if(cmd==wxT("清空")||cmd==wxT("clear")) m_display->Clear();
    else if(!m_llm.isConfigured()){ if(!input.Contains(wxT(" "))) m_display->AppendText(wxString::Format(wxT("AI> %s\n\n"),cmdFind(input)));
        else m_display->AppendText(_("AI> 未配置API。请点击「设置」。\n\n")); }
    else sendToLlm(input);
}
void DIALOG_AI_LAYOUT_ANALYSIS::onEnter(wxCommandEvent& aEvent){onSend(aEvent);}
wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdHelp() const { return _("命令：找 <位号> | 网 <网络名> | 概览 | 帮助 | 清空\n其他输入 → 发送给大模型。"); }
wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdSummary() const
{ if(!m_board)return _("无PCB。");int fp=(int)m_board->Footprints().size(),tr=0,vi=0;
    for(PCB_TRACK*t:m_board->Tracks())(t->Type()==PCB_VIA_T)?vi++:tr++;
    return wxString::Format(_("%s 层:%d 元件:%d 线:%d 孔:%d 网:%u 铜:%d"),m_board->GetFileName(),m_board->GetCopperLayerCount(),fp,tr,vi,m_board->GetNetCount(),(int)m_board->Zones().size()); }
wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdFind(const wxString& ref) const
{ if(!m_board)return _("无PCB。");FOOTPRINT* fp=m_board->FindFootprintByReference(ref);
    if(!fp)return wxString::Format(_("找不到 '%s'。"),ref);
    const char* at=(fp->GetAttributes()&FP_SMD)?"SMD":(fp->GetAttributes()&FP_THROUGH_HOLE)?"插件":"其他";
    return wxString::Format(wxT("%s:%s[%s]%s %d焊盘 库=%s"),fp->GetReference(),fp->GetValue(),at,m_board->GetLayerName(fp->GetLayer()),(int)fp->Pads().size(),fp->GetFPIDAsString()); }
wxString DIALOG_AI_LAYOUT_ANALYSIS::cmdNet(const wxString& n) const
{ if(!m_board)return _("无PCB。");NETINFO_ITEM* ni=m_board->FindNet(n);
    if(!ni)return wxString::Format(_("找不到网络 '%s'。"),n);
    wxString nc=ni->GetNetClass()?ni->GetNetClass()->GetName():_("默认");
    return wxString::Format(_("网络 %s: %s, %d个节点"),ni->GetNetname(),nc,(int)m_board->GetNodesCount(ni->GetNetCode())); }
