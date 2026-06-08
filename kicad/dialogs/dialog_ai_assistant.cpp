#include "dialog_ai_assistant.h"
#include <wx/sizer.h>
#include <wx/button.h>

DIALOG_AI_ASSISTANT::DIALOG_AI_ASSISTANT( wxWindow* parent, const wxString& aProjectInfo )
        : wxDialog( parent, wxID_ANY, _( "AI Assistant" ), wxDefaultPosition, wxSize( 500, 400 ) )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    wxString initialText = _( "Hello from KiCad AI Assistant.\nThis is the first built-in AI assistant window.\n\n" );
    initialText += aProjectInfo + "\n";

    m_chatDisplay = new wxTextCtrl( this, wxID_ANY, initialText,
            wxDefaultPosition, wxDefaultSize,
            wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );
    m_chatDisplay->SetMinSize( wxSize( -1, 250 ) );
    mainSizer->Add( m_chatDisplay, 1, wxEXPAND | wxALL, 10 );

    wxBoxSizer* inputSizer = new wxBoxSizer( wxHORIZONTAL );

    m_inputBox = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
            wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER );
    inputSizer->Add( m_inputBox, 1, wxEXPAND | wxRIGHT, 5 );

    wxButton* sendBtn = new wxButton( this, wxID_ANY, _( "Send" ) );
    inputSizer->Add( sendBtn, 0, wxEXPAND );

    mainSizer->Add( inputSizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10 );

    SetSizer( mainSizer );
    Layout();

    sendBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_ASSISTANT::OnSend, this );
    m_inputBox->Bind( wxEVT_TEXT_ENTER, &DIALOG_AI_ASSISTANT::OnInputEnter, this );
}

void DIALOG_AI_ASSISTANT::OnSend( wxCommandEvent& event )
{
    wxString input = m_inputBox->GetValue().Trim();
    
    if( input.IsEmpty() )
        return;

    m_chatDisplay->AppendText( wxString::Format( _( "User: %s\n" ), input ) );
    m_chatDisplay->AppendText( _( "AI: 当前是 KiCad 内置 AI Assistant 验证版本，后续将接入 PCB 上下文和大模型 API。\n" ) );
    
    m_inputBox->Clear();
}

void DIALOG_AI_ASSISTANT::OnInputEnter( wxCommandEvent& event )
{
    OnSend( event );
}