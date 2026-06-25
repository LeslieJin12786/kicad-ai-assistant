/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "ai_settings.h"

#include <nlohmann/json.hpp>

#include <wx/dialog.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>


AI_SETTINGS ai_settings_load()
{
    AI_SETTINGS s;
    s.endpoint = wxT( "https://api.openai.com/v1/chat/completions" );
    s.model    = wxT( "gpt-4o" );

    wxFileName cfgFile( wxStandardPaths::Get().GetUserConfigDir(), wxT( "kicad_ai_settings.json" ) );
    cfgFile.AppendDir( wxT( "kicad" ) );

    if( !cfgFile.FileExists() )
        return s;

    wxFile file( cfgFile.GetFullPath() );
    wxString content;
    if( file.ReadAll( &content ) )
    {
        try
        {
            nlohmann::json j = nlohmann::json::parse( content.ToStdString() );
            s.endpoint = wxString::FromUTF8( j.value( "endpoint",
                    "https://api.openai.com/v1/chat/completions" ) );
            s.model = wxString::FromUTF8( j.value( "model", "gpt-4o" ) );
            s.apiKey = wxString::FromUTF8( j.value( "api_key", "" ) );
        }
        catch( ... ) {}
    }

    return s;
}


void ai_settings_save( const AI_SETTINGS& aSettings )
{
    nlohmann::json j;
    j["endpoint"] = aSettings.endpoint.ToStdString();
    j["model"]    = aSettings.model.ToStdString();
    j["api_key"]  = aSettings.apiKey.ToStdString();

    wxFileName cfgFile( wxStandardPaths::Get().GetUserConfigDir(), wxT( "kicad_ai_settings.json" ) );
    cfgFile.AppendDir( wxT( "kicad" ) );
    cfgFile.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    wxFile file( cfgFile.GetFullPath(), wxFile::write );
    file.Write( wxString::FromUTF8( j.dump( 2 ) ) );
}


bool ai_settings_show_dialog( wxWindow* aParent, AI_SETTINGS& aSettings )
{
    wxDialog dlg( aParent, wxID_ANY, _( "AI API 设置" ), wxDefaultPosition, wxSize( 520, 380 ) );
    wxBoxSizer* sz = new wxBoxSizer( wxVERTICAL );

    // Title
    auto* title = new wxStaticText( &dlg, wxID_ANY, _( "配置 AI 大模型接口" ) );
    title->SetFont( title->GetFont().Bold().Scaled(1.1) );
    sz->Add( title, 0, wxALL, 12 );

    // Endpoint
    sz->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Endpoint（接口地址）:" ) ), 0, wxLEFT|wxRIGHT, 12 );
    wxTextCtrl* epCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.endpoint );
    epCtrl->SetHint( wxT("https://api.openai.com/v1/chat/completions") );
    sz->Add( epCtrl, 0, wxEXPAND|wxLEFT|wxRIGHT|wxTOP, 12 );

    auto* epHint = new wxStaticText( &dlg, wxID_ANY,
        _( "常见格式：\n"
           "  OpenAI:    https://api.openai.com/v1/chat/completions\n"
           "  DeepSeek:  https://api.deepseek.com/v1/chat/completions\n"
           "  通义千问:   https://dashscope.aliyuncs.com/compatible-mode/v1/chat/completions\n"
           "  本地部署:   http://localhost:8080/v1/chat/completions" ) );
    epHint->SetForegroundColour( wxColour( 100, 100, 100 ) );
    epHint->SetFont( wxFont( 8, wxFONTFAMILY_MODERN, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL ) );
    sz->Add( epHint, 0, wxLEFT|wxRIGHT|wxTOP, 12 );

    // Model
    sz->Add( new wxStaticText( &dlg, wxID_ANY, _( "Model（模型名称）:" ) ), 0, wxLEFT|wxRIGHT|wxTOP, 12 );
    wxTextCtrl* mdCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.model );
    mdCtrl->SetHint( wxT("gpt-4o / deepseek-chat / qwen-plus") );
    sz->Add( mdCtrl, 0, wxEXPAND|wxLEFT|wxRIGHT|wxTOP, 6 );

    // API Key
    sz->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Key（密钥）:" ) ), 0, wxLEFT|wxRIGHT|wxTOP, 12 );
    wxTextCtrl* keyCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.apiKey,
                                          wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD );
    keyCtrl->SetHint( wxT("sk-...") );
    sz->Add( keyCtrl, 0, wxEXPAND|wxLEFT|wxRIGHT|wxTOP, 6 );

    // Buttons
    wxBoxSizer* btnSz = new wxBoxSizer( wxHORIZONTAL );
    btnSz->AddStretchSpacer();
    btnSz->Add( new wxButton( &dlg, wxID_CANCEL, _( "取消" ) ), 0, wxRIGHT, 8 );
    btnSz->Add( new wxButton( &dlg, wxID_OK, _( "保存" ) ), 0 );
    sz->Add( btnSz, 0, wxEXPAND|wxALL, 12 );

    dlg.SetSizer( sz );
    dlg.Layout();

    if( dlg.ShowModal() == wxID_OK )
    {
        aSettings.endpoint = epCtrl->GetValue().Strip();
        aSettings.model    = mdCtrl->GetValue().Strip();
        aSettings.apiKey   = keyCtrl->GetValue().Strip();
        ai_settings_save( aSettings );
        return true;
    }
    return false;
}
