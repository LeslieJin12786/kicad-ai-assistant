/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#include "ai_memory_dialog.h"
#include <dialog_shim.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace
{
const char* kinds[] = { "constraint", "preference", "decision", "experience" };
const char* outcomes[] = { "unverified", "useful", "incorrect" };

wxString field( const nlohmann::json& aEntry, const char* aKey )
{
    return wxString::FromUTF8( aEntry.at( aKey ).get<std::string>() );
}

class MEMORY_DIALOG : public DIALOG_SHIM
{
public:
    MEMORY_DIALOG( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject ) :
            DIALOG_SHIM( aParent, wxID_ANY, _( "记忆与经验" ), wxDefaultPosition, wxSize( 650, 580 ),
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
            m_store( aStore ),
            m_project( aProject )
    {
        auto* s = new wxBoxSizer( wxVERTICAL );
        auto* hint = new wxStaticText(
                this, wxID_ANY, _( "个人记忆用于所有项目；项目记忆只用于当前项目。保存后会作为后续回答的参考。" ) );
        hint->Wrap( 590 );
        s->Add( hint, 0, wxEXPAND | wxALL, 12 );
        m_list = new wxListBox( this, wxID_ANY );
        s->Add( m_list, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* row = new wxBoxSizer( wxHORIZONTAL );
        m_scope = new wxChoice( this, wxID_ANY );
        m_scope->Append( _( "当前项目" ) );
        m_scope->Append( _( "个人" ) );
        m_scope->SetSelection( m_project.IsEmpty() ? 1 : 0 );
        m_kind = new wxChoice( this, wxID_ANY );
        for( const auto& label : { _( "项目约束" ), _( "个人偏好" ), _( "设计决策" ), _( "经验" ) } )
            m_kind->Append( label );
        m_kind->SetSelection( 0 );
        row->Add( m_scope, 1, wxRIGHT, 8 );
        row->Add( m_kind, 1 );
        s->Add( row, 0, wxEXPAND | wxALL, 12 );
        m_text = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( -1, 140 ), wxTE_MULTILINE );
        s->Add( m_text, 0, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* buttons = new wxBoxSizer( wxHORIZONTAL );
        auto  add = [&]( const wxString& label, const std::function<void()>& action )
        {
            auto* b = new wxButton( this, wxID_ANY, label );
            b->Bind( wxEVT_BUTTON,
                     [action]( wxCommandEvent& )
                     {
                         action();
                     } );
            buttons->Add( b, 0, wxRIGHT, 8 );
        };
        add( _( "新建" ),
             [this]()
             {
                 m_id.Clear();
                 m_list->SetSelection( wxNOT_FOUND );
                 m_text->Clear();
             } );
        add( _( "保存" ),
             [this]()
             {
                 if( m_scope->GetSelection() == 0 && m_project.IsEmpty() )
                 {
                     wxMessageBox( _( "请先打开并保存项目，或选择个人记忆。" ), _( "记忆" ), wxOK, this );
                     return;
                 }
                 if( m_store.PutMemory( m_scope->GetSelection() == 1 ? wxEmptyString : m_project,
                                        wxString::FromUTF8( kinds[m_kind->GetSelection()] ), m_text->GetValue(),
                                        wxT( "user_confirmed" ), m_id ) )
                 {
                     m_id.Clear();
                     m_text->Clear();
                     refresh();
                 }
                 else
                     error();
             } );
        add( _( "删除" ),
             [this]()
             {
                 if( m_id.IsEmpty() )
                     return;
                 if( wxMessageBox( _( "删除选中的记忆？" ), _( "记忆" ), wxYES_NO | wxNO_DEFAULT, this ) != wxYES )
                     return;
                 if( !m_store.DeleteMemory( m_id ) )
                     error();
                 m_id.Clear();
                 m_text->Clear();
                 refresh();
             } );
        add( _( "刷新" ),
             [this]()
             {
                 refresh();
             } );
        buttons->AddStretchSpacer();
        buttons->Add( new wxButton( this, wxID_CANCEL, _( "关闭" ) ) );
        s->Add( buttons, 0, wxEXPAND | wxALL, 12 );
        m_list->Bind( wxEVT_LISTBOX,
                      [this]( wxCommandEvent& )
                      {
                          int i = m_list->GetSelection();
                          if( i == wxNOT_FOUND )
                              return;
                          const auto& m = m_entries.at( i );
                          m_id = field( m, "id" );
                          m_text->SetValue( field( m, "text" ) );
                          m_scope->SetSelection( field( m, "project" ).IsEmpty() ? 1 : 0 );
                          for( int k = 0; k < 4; ++k )
                              if( m["kind"] == kinds[k] )
                                  m_kind->SetSelection( k );
                      } );
        SetSizer( s );
        refresh();
        finishDialogSettings();
    }

private:
    void error() { wxMessageBox( m_store.Error(), _( "无法保存记忆" ), wxOK | wxICON_ERROR, this ); }
    void refresh()
    {
        if( !m_store.Load() )
            error();
        m_id.Clear();
        m_list->Clear();
        m_entries = m_store.Memories( m_project );
        for( const auto& m : m_entries )
            m_list->Append( ( field( m, "project" ).IsEmpty() ? _( "[个人] " ) : _( "[项目] " ) )
                            + field( m, "text" ).Left( 90 ) );
    }
    AI_MEMORY_STORE& m_store;
    wxString         m_project, m_id;
    nlohmann::json   m_entries;
    wxListBox*       m_list;
    wxChoice*        m_scope;
    wxChoice*        m_kind;
    wxTextCtrl*      m_text;
};

class FEEDBACK_DIALOG : public DIALOG_SHIM
{
public:
    FEEDBACK_DIALOG( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject ) :
            DIALOG_SHIM( aParent, wxID_ANY, _( "任务反馈" ), wxDefaultPosition, wxSize( 680, 640 ),
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
            m_store( aStore )
    {
        auto* s = new wxBoxSizer( wxVERTICAL );
        m_tasks = m_store.Tasks( aProject );
        auto* choice = new wxChoice( this, wxID_ANY );
        for( const auto& t : m_tasks )
            choice->Append( field( t, "question" ).Left( 100 ) );
        s->Add( choice, 0, wxEXPAND | wxALL, 12 );
        auto* answer = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( -1, 260 ),
                                       wxTE_MULTILINE | wxTE_READONLY );
        s->Add( answer, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* outcome = new wxChoice( this, wxID_ANY );
        for( const auto& label : { _( "尚未验证" ), _( "有用" ), _( "需要纠正" ) } )
            outcome->Append( label );
        outcome->SetSelection( 0 );
        s->Add( outcome, 0, wxEXPAND | wxALL, 12 );
        auto* hint = new wxStaticText( this, wxID_ANY, _( "补充有效经验或纠正内容（不会自动把 AI 回答当成事实）：" ) );
        hint->Wrap( 610 );
        s->Add( hint, 0, wxEXPAND | wxLEFT | wxRIGHT, 12 );
        auto* lesson =
                new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( -1, 100 ), wxTE_MULTILINE );
        s->Add( lesson, 0, wxEXPAND | wxALL, 12 );
        auto* remember = new wxCheckBox( this, wxID_ANY, _( "将我补充的内容保存为项目经验" ) );
        s->Add( remember, 0, wxLEFT | wxRIGHT, 12 );
        auto* buttons = new wxBoxSizer( wxHORIZONTAL );
        auto* save = new wxButton( this, wxID_ANY, _( "保存反馈" ) );
        buttons->Add( save );
        buttons->AddStretchSpacer();
        buttons->Add( new wxButton( this, wxID_CANCEL, _( "关闭" ) ) );
        s->Add( buttons, 0, wxEXPAND | wxALL, 12 );
        auto select = [this, choice, answer, outcome, lesson]()
        {
            int i = choice->GetSelection();
            if( i == wxNOT_FOUND )
                return;
            const auto& task = m_tasks.at( i );
            answer->SetValue( field( task, "answer" ) + _( "\n\n工具执行记录：\n" )
                              + wxString::FromUTF8( task.value( "trace", nlohmann::json::array() ).dump( 2 ) ) );
            lesson->SetValue( field( task, "lesson" ) );
            for( int k = 0; k < 3; ++k )
                if( task["outcome"] == outcomes[k] )
                    outcome->SetSelection( k );
        };
        choice->Bind( wxEVT_CHOICE,
                      [select]( wxCommandEvent& )
                      {
                          select();
                      } );
        save->Bind( wxEVT_BUTTON,
                    [this, choice, outcome, lesson, remember]( wxCommandEvent& )
                    {
                        int i = choice->GetSelection();
                        if( i == wxNOT_FOUND )
                            return;
                        if( !m_store.Feedback( field( m_tasks.at( i ), "id" ),
                                               wxString::FromUTF8( outcomes[outcome->GetSelection()] ),
                                               lesson->GetValue(), remember->GetValue() ) )
                            wxMessageBox( m_store.Error(), _( "无法保存反馈" ), wxOK | wxICON_ERROR, this );
                        else
                            EndModal( wxID_OK );
                    } );
        if( !m_tasks.empty() )
        {
            choice->SetSelection( static_cast<int>( m_tasks.size() - 1 ) );
            select();
        }
        SetSizer( s );
        finishDialogSettings();
    }

private:
    AI_MEMORY_STORE& m_store;
    nlohmann::json m_tasks;
};
} // namespace

void ai_show_memory_dialog( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject )
{
    MEMORY_DIALOG dlg( aParent, aStore, aProject );
    dlg.ShowModal();
}

void ai_show_feedback_dialog( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject )
{
    if( !aStore.Load() )
    {
        wxMessageBox( aStore.Error(), _( "无法读取反馈" ), wxOK | wxICON_ERROR, aParent );
        return;
    }
    FEEDBACK_DIALOG dlg( aParent, aStore, aProject );
    dlg.ShowModal();
}
