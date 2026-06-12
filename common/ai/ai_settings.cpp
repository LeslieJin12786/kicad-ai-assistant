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
    wxDialog dlg( aParent, wxID_ANY, _( "AI API Settings" ), wxDefaultPosition, wxSize( 480, 230 ) );
    wxBoxSizer* sz = new wxBoxSizer( wxVERTICAL );

    wxFlexGridSizer* grid = new wxFlexGridSizer( 2, 5, 10 );
    grid->AddGrowableCol( 1 );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Endpoint:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* epCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.endpoint );
    grid->Add( epCtrl, 1, wxEXPAND );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "Model:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* mdCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.model );
    grid->Add( mdCtrl, 1, wxEXPAND );

    grid->Add( new wxStaticText( &dlg, wxID_ANY, _( "API Key:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    wxTextCtrl* keyCtrl = new wxTextCtrl( &dlg, wxID_ANY, aSettings.apiKey,
                                          wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD );
    grid->Add( keyCtrl, 1, wxEXPAND );

    sz->Add( grid, 0, wxEXPAND | wxALL, 10 );

    wxBoxSizer* btnSz = new wxBoxSizer( wxHORIZONTAL );
    btnSz->Add( new wxButton( &dlg, wxID_OK, _( "Save" ) ), 0, wxRIGHT, 10 );
    btnSz->Add( new wxButton( &dlg, wxID_CANCEL, _( "Cancel" ) ), 0 );
    sz->Add( btnSz, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    dlg.SetSizer( sz );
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
