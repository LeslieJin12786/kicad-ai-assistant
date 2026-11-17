/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#include "ai_history_dialog.h"
#include <algorithm>
#include <dialog_shim.h>
#include <wx/button.h>
#include <wx/checklst.h>
#include <wx/choice.h>
#include <wx/display.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>

namespace
{
using nlohmann::json;

/** Keep learning and history dialogs usable with high DPI and restored geometry. */
class LIBRARY_DIALOG_BASE : public DIALOG_SHIM
{
public:
    using DIALOG_SHIM::DIALOG_SHIM;

    bool Show( bool aShow = true ) override
    {
        bool shown = DIALOG_SHIM::Show( aShow );

        if( !aShow )
            return shown;

        int display = wxDisplay::GetFromWindow( this );

        if( display == wxNOT_FOUND )
            return shown;

        wxRect area = wxDisplay( display ).GetClientArea();
        area.Deflate( FromDIP( 12 ) );
        wxSize size = GetSize();
        size.x = std::min( size.x, area.width );
        size.y = std::min( size.y, area.height );
        SetSize( size );
        wxPoint position = GetPosition();
        position.x = std::clamp( position.x, area.x, area.GetRight() - size.x + 1 );
        position.y = std::clamp( position.y, area.y, area.GetBottom() - size.y + 1 );
        SetPosition( position );
        return shown;
    }
};

wxString text( const json& aRecord, const char* aField )
{
    return wxString::FromUTF8( aRecord.value( aField, std::string() ) );
}

wxButton* button( wxWindow* aParent, wxSizer* aSizer, const wxString& aLabel,
                  const std::function<void()>& aAction )
{
    auto* b = new wxButton( aParent, wxID_ANY, aLabel );
    b->Bind( wxEVT_BUTTON, [aAction]( wxCommandEvent& ) { aAction(); } );
    aSizer->Add( b, 0, wxRIGHT, 8 );
    return b;
}

class HISTORY_DIALOG : public LIBRARY_DIALOG_BASE
{
public:
    HISTORY_DIALOG( wxWindow* aParent, AI_MEMORY_STORE& aStore,
                    const wxString& aProject, const wxString& aEditor ) :
            LIBRARY_DIALOG_BASE( aParent, wxID_ANY, _( "历史对话" ), wxDefaultPosition, wxSize( 760, 600 ),
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
            m_store( aStore ), m_project( aProject ), m_editor( aEditor )
    {
        auto* s = new wxBoxSizer( wxVERTICAL );
        auto* hint = new wxStaticText( this, wxID_ANY,
                _( "按主题或对话内容搜索。新对话会保留已有历史；双击主题继续聊天。" ) );
        hint->Wrap( 700 );
        s->Add( hint, 0, wxEXPAND | wxALL, 12 );
        m_search = new wxTextCtrl( this, wxID_ANY );
        m_search->SetHint( _( "搜索主题或内容" ) );
        s->Add( m_search, 0, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        m_list = new wxListBox( this, wxID_ANY );
        s->Add( m_list, 1, wxEXPAND | wxALL, 12 );
        m_preview = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                                    wxSize( -1, 200 ), wxTE_MULTILINE | wxTE_READONLY );
        s->Add( m_preview, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* row = new wxBoxSizer( wxHORIZONTAL );
        button( this, row, _( "新对话" ), [this] { selected = wxT( "new" ); EndModal( wxID_OK ); } );
        button( this, row, _( "继续对话" ), [this] { open(); } );
        button( this, row, _( "重命名" ), [this]
        {
            int i = m_list->GetSelection();
            if( i == wxNOT_FOUND ) return;
            wxTextEntryDialog dlg( this, _( "输入对话主题。手动命名后不会被自动主题覆盖。" ),
                                    _( "重命名主题" ), text( m_rows[i], "title" ) );
            if( dlg.ShowModal() == wxID_OK )
            {
                if( !m_store.RenameConversation( text( m_rows[i], "id" ), dlg.GetValue() ) )
                    wxMessageBox( m_store.Error(), _( "无法保存主题" ), wxOK | wxICON_ERROR, this );
                reload();
            }
        } );
        button( this, row, _( "删除" ), [this]
        {
            int i = m_list->GetSelection();
            if( i == wxNOT_FOUND ) return;
            if( wxMessageBox( _( "删除这段历史对话？已保存的学习知识点仍会保留。" ),
                              _( "删除对话" ), wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this ) != wxYES ) return;
            if( !m_store.DeleteConversation( text( m_rows[i], "id" ) ) )
                wxMessageBox( m_store.Error(), _( "无法删除对话" ), wxOK | wxICON_ERROR, this );
            reload();
        } );
        row->AddStretchSpacer();
        row->Add( new wxButton( this, wxID_CANCEL, _( "关闭" ) ) );
        s->Add( row, 0, wxEXPAND | wxALL, 12 );
        m_search->Bind( wxEVT_TEXT, [this]( wxCommandEvent& ) { reload(); } );
        m_list->Bind( wxEVT_LISTBOX, [this]( wxCommandEvent& ) { preview(); } );
        m_list->Bind( wxEVT_LISTBOX_DCLICK, [this]( wxCommandEvent& ) { open(); } );
        SetSizer( s );
        reload();
        OptOut( m_search );
        OptOut( m_preview );
        finishDialogSettings();
    }
    wxString selected;

private:
    void reload()
    {
        if( !m_store.Load() )
        {
            wxMessageBox( m_store.Error(), _( "无法读取历史" ), wxOK | wxICON_ERROR, this );
            return;
        }
        m_list->Clear();
        m_rows = json::array();
        wxString query = m_search->GetValue().Lower();
        for( const auto& c : m_store.Conversations( m_project, m_editor ) )
        {
            if( !query.IsEmpty() && !wxString::FromUTF8( c.dump() ).Lower().Contains( query ) ) continue;
            m_rows.push_back( c );
            wxString date = text( c, "updated" ).Left( 16 );
            date.Replace( wxT( "T" ), wxT( " " ) );
            m_list->Append( date + wxT( "   " ) + text( c, "title" ) );
        }
        if( !m_rows.empty() ) m_list->SetSelection( 0 );
        preview();
    }
    void preview()
    {
        int i = m_list->GetSelection();
        wxString out;
        if( i != wxNOT_FOUND )
            for( const auto& message : m_rows[i]["messages"] )
                out += ( message["role"] == "user" ? _( "我：" ) : _( "AI：" ) )
                        + text( message, "content" ) + wxT( "\n\n" );
        m_preview->ChangeValue( out );
    }
    void open()
    {
        int i = m_list->GetSelection();
        if( i == wxNOT_FOUND ) return;
        selected = text( m_rows[i], "id" );
        EndModal( wxID_OK );
    }
    AI_MEMORY_STORE& m_store;
    wxString m_project, m_editor;
    wxTextCtrl *m_search, *m_preview;
    wxListBox* m_list;
    json m_rows;
};

class LEARNING_EDIT_DIALOG : public LIBRARY_DIALOG_BASE
{
public:
    LEARNING_EDIT_DIALOG( wxWindow* aParent, AI_MEMORY_STORE& aStore, const json& aDraft ) :
            LIBRARY_DIALOG_BASE( aParent, wxID_ANY, _( "保存学习知识点" ), wxDefaultPosition, wxSize( 720, 600 ),
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ), m_store( aStore ), m_note( aDraft )
    {
        auto* s = new wxBoxSizer( wxVERTICAL );
        auto* hint = new wxStaticText( this, wxID_ANY,
                _( "确认知识总结，勾选实际用到它的电路位置。保存后可在学习库检索，并作为后续回答的参考。" ) );
        hint->Wrap( 650 );
        s->Add( hint, 0, wxEXPAND | wxALL, 12 );
        s->Add( new wxStaticText( this, wxID_ANY, _( "知识点标题" ) ), 0, wxLEFT, 12 );
        m_title = new wxTextCtrl( this, wxID_ANY, text( aDraft, "title" ) );
        s->Add( m_title, 0, wxEXPAND | wxALL, 12 );
        m_body = new wxTextCtrl( this, wxID_ANY, text( aDraft, "body" ), wxDefaultPosition,
                                 wxSize( -1, 240 ), wxTE_MULTILINE );
        s->Add( m_body, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        s->Add( new wxStaticText( this, wxID_ANY, _( "应用电路（原理图页 / 元件 / 网络）" ) ),
                0, wxLEFT | wxTOP, 12 );
        m_locations = new wxCheckListBox( this, wxID_ANY, wxDefaultPosition, wxSize( -1, 96 ) );
        for( const auto& location : m_note["locations"] )
        {
            unsigned int i = m_locations->Append( AI_MEMORY_STORE::LocationLabel( location ) );
            m_locations->Check( i );
        }
        s->Add( m_locations, 0, wxEXPAND | wxALL, 12 );
        if( m_note["locations"].empty() )
            s->Add( new wxStaticText( this, wxID_ANY,
                    _( "没有找到明确的电路位置。可以先保存知识，再围绕具体位号提问并重新总结。" ) ),
                    0, wxLEFT | wxRIGHT, 12 );
        auto* row = new wxBoxSizer( wxHORIZONTAL );
        row->AddStretchSpacer();
        button( this, row, _( "保存到学习库" ), [this]
        {
            json note = m_note;
            note["title"] = m_title->GetValue().Strip( wxString::both ).utf8_string();
            note["body"] = m_body->GetValue().Strip( wxString::both ).utf8_string();
            note["locations"] = json::array();
            for( unsigned int i = 0; i < m_locations->GetCount(); ++i )
                if( m_locations->IsChecked( i ) ) note["locations"].push_back( m_note["locations"][i] );
            savedId = m_store.PutLearningNote( note );
            if( savedId.IsEmpty() )
                wxMessageBox( m_store.Error(), _( "无法保存知识点" ), wxOK | wxICON_ERROR, this );
            else EndModal( wxID_OK );
        } );
        row->Add( new wxButton( this, wxID_CANCEL, _( "取消" ) ) );
        s->Add( row, 0, wxEXPAND | wxALL, 12 );
        SetSizer( s );
        OptOut( m_title );
        OptOut( m_body );
        OptOut( m_locations );
        finishDialogSettings();
    }
    wxString savedId;
private:
    AI_MEMORY_STORE& m_store;
    json m_note;
    wxTextCtrl *m_title, *m_body;
    wxCheckListBox* m_locations;
};

class LEARNING_LIBRARY_DIALOG : public LIBRARY_DIALOG_BASE
{
public:
    LEARNING_LIBRARY_DIALOG( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject,
                              const std::function<bool( const json& )>& aLocate ) :
            LIBRARY_DIALOG_BASE( aParent, wxID_ANY, _( "知识点学习库" ), wxDefaultPosition, wxSize( 820, 600 ),
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
            m_store( aStore ), m_project( aProject ), m_locate( aLocate )
    {
        auto* s = new wxBoxSizer( wxVERTICAL );
        auto* top = new wxBoxSizer( wxHORIZONTAL );
        m_search = new wxTextCtrl( this, wxID_ANY );
        m_search->SetHint( _( "搜索知识、元件位号或网络" ) );
        top->Add( m_search, 1, wxRIGHT, 8 );
        m_scope = new wxChoice( this, wxID_ANY );
        m_scope->Append( _( "当前项目" ) );
        m_scope->Append( _( "全部项目" ) );
        m_scope->SetSelection( aProject.IsEmpty() ? 1 : 0 );
        top->Add( m_scope );
        s->Add( top, 0, wxEXPAND | wxALL, 12 );
        m_list = new wxListBox( this, wxID_ANY );
        s->Add( m_list, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        m_body = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                                 wxSize( -1, 250 ), wxTE_MULTILINE | wxTE_READONLY );
        s->Add( m_body, 2, wxEXPAND | wxALL, 12 );
        m_locations = new wxChoice( this, wxID_ANY );
        s->Add( m_locations, 0, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* row = new wxBoxSizer( wxHORIZONTAL );
        m_locateBtn = button( this, row, _( "定位电路" ), [this]
        {
            int i = m_list->GetSelection(), j = m_locations->GetSelection();
            if( i == wxNOT_FOUND || j == wxNOT_FOUND || !m_locate ) return;
            if( m_locate( m_rows[i]["locations"][j] ) ) EndModal( wxID_OK );
        } );
        button( this, row, _( "回到原对话" ), [this]
        {
            int i = m_list->GetSelection();
            if( i == wxNOT_FOUND ) return;
            json c = m_store.FindConversation( text( m_rows[i], "conversation" ) );
            if( c.is_null() || c["project"] != m_project.utf8_string() )
            {
                wxMessageBox( _( "原对话已删除，或属于其他项目。知识总结和应用位置仍保留。" ),
                              _( "无法打开原对话" ), wxOK | wxICON_INFORMATION, this );
                return;
            }
            sourceConversation = text( c, "id" );
            EndModal( wxID_OK );
        } );
        button( this, row, _( "编辑" ), [this]
        {
            int i = m_list->GetSelection();
            if( i == wxNOT_FOUND ) return;
            ai_edit_learning_note( this, m_store, m_rows[i] );
            reload();
        } );
        button( this, row, _( "删除" ), [this]
        {
            int i = m_list->GetSelection();
            if( i == wxNOT_FOUND ) return;
            if( wxMessageBox( _( "删除这个学习知识点？原对话不会被删除。" ), _( "删除知识点" ),
                              wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this ) != wxYES ) return;
            if( !m_store.DeleteLearningNote( text( m_rows[i], "id" ) ) )
                wxMessageBox( m_store.Error(), _( "无法删除知识点" ), wxOK | wxICON_ERROR, this );
            reload();
        } );
        row->AddStretchSpacer();
        row->Add( new wxButton( this, wxID_CANCEL, _( "关闭" ) ) );
        s->Add( row, 0, wxEXPAND | wxALL, 12 );
        m_search->Bind( wxEVT_TEXT, [this]( wxCommandEvent& ) { reload(); } );
        m_scope->Bind( wxEVT_CHOICE, [this]( wxCommandEvent& ) { reload(); } );
        m_list->Bind( wxEVT_LISTBOX, [this]( wxCommandEvent& ) { preview(); } );
        SetSizer( s );
        reload();
        OptOut( m_search );
        OptOut( m_body );
        OptOut( m_scope );
        OptOut( m_locations );
        finishDialogSettings();
    }
    wxString sourceConversation;
private:
    void reload()
    {
        if( !m_store.Load() )
        {
            wxMessageBox( m_store.Error(), _( "无法读取学习库" ), wxOK | wxICON_ERROR, this );
            return;
        }
        m_list->Clear();
        m_rows = json::array();
        wxString query = m_search->GetValue().Lower();
        json notes = m_store.LearningNotes();
        for( auto it = notes.rbegin(); it != notes.rend(); ++it )
        {
            if( m_scope->GetSelection() == 0 && ( *it )["project"] != m_project.utf8_string() ) continue;
            if( !query.IsEmpty() && !wxString::FromUTF8( it->dump() ).Lower().Contains( query ) ) continue;
            m_rows.push_back( *it );
            m_list->Append( text( *it, "title" ) );
        }
        if( !m_rows.empty() ) m_list->SetSelection( 0 );
        preview();
    }
    void preview()
    {
        int i = m_list->GetSelection();
        m_locations->Clear();
        m_locateBtn->Enable( false );
        if( i == wxNOT_FOUND ) { m_body->Clear(); return; }
        const json& note = m_rows[i];
        wxString body = text( note, "title" ) + wxT( "\n\n" ) + text( note, "body" )
                        + _( "\n\n来源项目：" ) + text( note, "project" )
                        + _( "\n保存时间：" ) + text( note, "created" );
        for( const auto& location : note["locations"] )
            m_locations->Append( AI_MEMORY_STORE::LocationLabel( location ) );
        if( !note["locations"].empty() ) m_locations->SetSelection( 0 );
        if( !text( note, "source_excerpt" ).IsEmpty() )
            body += _( "\n\n来源对话摘录：\n" ) + text( note, "source_excerpt" );
        m_body->ChangeValue( body );
        m_locateBtn->Enable( m_locate && note["project"] == m_project.utf8_string()
                            && !note["locations"].empty() );
    }
    AI_MEMORY_STORE& m_store;
    wxString m_project;
    std::function<bool( const json& )> m_locate;
    json m_rows;
    wxTextCtrl *m_search, *m_body;
    wxChoice *m_scope, *m_locations;
    wxListBox* m_list;
    wxButton* m_locateBtn;
};
} // namespace

wxString ai_choose_conversation( wxWindow* aParent, AI_MEMORY_STORE& aStore,
                                  const wxString& aProject, const wxString& aEditor )
{
    HISTORY_DIALOG dlg( aParent, aStore, aProject, aEditor );
    return dlg.ShowModal() == wxID_OK ? dlg.selected : wxEmptyString;
}

wxString ai_edit_learning_note( wxWindow* aParent, AI_MEMORY_STORE& aStore, const nlohmann::json& aDraft )
{
    LEARNING_EDIT_DIALOG dlg( aParent, aStore, aDraft );
    return dlg.ShowModal() == wxID_OK ? dlg.savedId : wxEmptyString;
}

wxString ai_show_learning_library( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject,
                                  const std::function<bool( const nlohmann::json& )>& aLocate )
{
    LEARNING_LIBRARY_DIALOG dlg( aParent, aStore, aProject, aLocate );
    return dlg.ShowModal() == wxID_OK ? dlg.sourceConversation : wxEmptyString;
}
