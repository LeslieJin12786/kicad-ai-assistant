/*
 * KiCad AI - Multi-profile settings implementation
 */
#include "ai_settings.h"
#include <nlohmann/json.hpp>
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/choice.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>
#include <wx/utils.h>


static wxString getConfigPath()
{
    wxString configHome;
    if( wxGetEnv( wxT( "KICAD_CONFIG_HOME" ), &configHome ) && !configHome.IsEmpty() )
        return wxFileName( configHome, wxT( "kicad_ai_settings.json" ) ).GetFullPath();
    wxFileName cfgFile( wxStandardPaths::Get().GetUserConfigDir(),
                        wxT( "kicad_ai_settings.json" ) );
    cfgFile.AppendDir( wxT( "kicad" ) );
    return cfgFile.GetFullPath();
}


AI_SETTINGS ai_settings_load()
{
    AI_SETTINGS s;

    // Create 4 empty profile slots
    for( int i = 0; i < 4; i++ )
        s.profiles.push_back( AI_PROFILE() );

    s.defaultProfile = 0;
    s.visionProfile  = 1;

    // Load from file
    wxString path = getConfigPath();
    if( !wxFileName::FileExists( path ) )
    {
        // Sync legacy fields
        s.endpoint = s.profiles[0].endpoint;
        s.model    = s.profiles[0].model;
        s.apiKey   = s.profiles[0].apiKey;
        return s;
    }

    wxFile file( path );
    wxString content;
    if( !file.ReadAll( &content ) )
        return s;

    try
    {
        nlohmann::json j = nlohmann::json::parse( content.ToStdString() );

        s.kbPersistMemory = j.value( "kb_persist_memory", true );

        // New multi-profile format
        if( j.contains( "profiles" ) && j["profiles"].is_array() )
        {
            s.profiles.clear();
            for( auto& p : j["profiles"] )
            {
                AI_PROFILE prof;
                prof.name     = wxString::FromUTF8( p.value( "name", "" ) );
                prof.endpoint = wxString::FromUTF8( p.value( "endpoint", "" ) );
                prof.model    = wxString::FromUTF8( p.value( "model", "" ) );
                prof.apiKey   = wxString::FromUTF8( p.value( "api_key", "" ) );
                s.profiles.push_back( prof );
            }
            s.defaultProfile = j.value( "default_profile", 0 );
            s.visionProfile  = j.value( "vision_profile", 1 );
        }
        // Legacy single-model format
        else if( j.contains( "endpoint" ) )
        {
            s.profiles[0].endpoint = wxString::FromUTF8( j.value( "endpoint", "" ) );
            s.profiles[0].model    = wxString::FromUTF8( j.value( "model", "" ) );
            s.profiles[0].apiKey   = wxString::FromUTF8( j.value( "api_key", "" ) );
        }

        // Sync legacy fields
        if( !s.profiles.empty() )
        {
            s.endpoint = s.profiles[0].endpoint;
            s.model    = s.profiles[0].model;
            s.apiKey   = s.profiles[0].apiKey;
        }
    }
    catch( ... ) {}

    return s;
}


void ai_settings_save( const AI_SETTINGS& aSettings )
{
    nlohmann::json j;
    nlohmann::json profs = nlohmann::json::array();

    for( const auto& p : aSettings.profiles )
    {
        profs.push_back( {
            { "name",     p.name.ToStdString() },
            { "endpoint", p.endpoint.ToStdString() },
            { "model",    p.model.ToStdString() },
            { "api_key",  p.apiKey.ToStdString() }
        } );
    }

    j["profiles"]         = profs;
    j["default_profile"]  = aSettings.defaultProfile;
    j["vision_profile"]   = aSettings.visionProfile;
    j["kb_persist_memory"] = aSettings.kbPersistMemory;

    // Also save legacy fields for backward compatibility
    if( !aSettings.profiles.empty() )
    {
        j["endpoint"] = aSettings.profiles[0].endpoint.ToStdString();
        j["model"]    = aSettings.profiles[0].model.ToStdString();
        j["api_key"]  = aSettings.profiles[0].apiKey.ToStdString();
    }

    wxString path = getConfigPath();
    wxFileName fn( path );
    fn.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    wxFile file( path, wxFile::write );
    file.Write( wxString::FromUTF8( j.dump( 2 ) ) );
}


int ai_resolve_profile( const AI_SETTINGS& aSettings, bool aHasImages )
{
    if( aHasImages )
    {
        int idx = aSettings.visionProfile;
        if( idx >= 0 && idx < (int) aSettings.profiles.size() )
            return idx;
        // Fallback: find first profile with non-empty key
        for( int i = 0; i < (int) aSettings.profiles.size(); i++ )
            if( !aSettings.profiles[i].apiKey.IsEmpty() )
                return i;
        return 0;
    }

    int idx = aSettings.defaultProfile;
    if( idx >= 0 && idx < (int) aSettings.profiles.size() )
        return idx;
    return 0;
}


bool ai_settings_show_dialog( wxWindow* aParent, AI_SETTINGS& aSettings,
                              bool aShowKnowledgeBaseOption )
{
    wxDialog dlg( aParent, wxID_ANY, _( "AI API 设置" ), wxDefaultPosition,
                  wxSize( 580, 680 ), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER );
    wxBoxSizer* sz = new wxBoxSizer( wxVERTICAL );

    // Title
    auto* title = new wxStaticText( &dlg, wxID_ANY, _( "配置 AI 大模型接口（支持多模型自动切换）" ) );
    title->SetFont( title->GetFont().Bold().Scaled( 1.05 ) );
    sz->Add( title, 0, wxALL, 12 );

    auto* hint = new wxStaticText( &dlg, wxID_ANY,
        _( "Auto 模式：纯文本 → 模型1，图片 → 模型2。可在聊天面板手动切换。" ) );
    hint->SetForegroundColour( wxColour( 120, 120, 120 ) );
    hint->Wrap( 540 );
    sz->Add( hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12 );

    // Scrollable area for profiles
    auto* scrolled = new wxScrolledWindow( &dlg, wxID_ANY );
    scrolled->SetScrollRate( 0, 10 );

    const int MAX_PROFILES = 4;
    wxTextCtrl* epCtrls[4]  = {};
    wxTextCtrl* mdCtrls[4]  = {};
    wxTextCtrl* keyCtrls[4] = {};

    wxString profileLabels[] = { _( "模型 1（默认文本模型）" ),
                                 _( "模型 2（视觉模型）" ),
                                 _( "模型 3（备用模型）" ),
                                 _( "模型 4（其他模型）" ) };

    wxString epHints[] = {
        wxT( "https://api.deepseek.com/v1/chat/completions" ),
        wxT( "https://api.openai.com/v1/chat/completions" ),
        wxT( "https://api.openai.com/v1/chat/completions" ),
        wxT( "https://api.openai.com/v1/chat/completions" )
    };

    auto* profileSizer = new wxBoxSizer( wxVERTICAL );

    for( int i = 0; i < MAX_PROFILES; i++ )
    {
        auto* box = new wxStaticBox( scrolled, wxID_ANY, profileLabels[i] );
        auto* boxSz = new wxStaticBoxSizer( box, wxVERTICAL );

        auto* grid = new wxFlexGridSizer( 2, 6, 10 );
        grid->AddGrowableCol( 1 );

        wxString existing_ep, existing_md, existing_key;
        if( i < (int) aSettings.profiles.size() )
        {
            existing_ep  = aSettings.profiles[i].endpoint;
            existing_md  = aSettings.profiles[i].model;
            existing_key = aSettings.profiles[i].apiKey;
        }

        grid->Add( new wxStaticText( box, wxID_ANY, _( "Endpoint:" ) ), 0, wxALIGN_CENTER_VERTICAL );
        epCtrls[i] = new wxTextCtrl( box, wxID_ANY, existing_ep );
        epCtrls[i]->SetHint( epHints[i] );
        grid->Add( epCtrls[i], 1, wxEXPAND );

        grid->Add( new wxStaticText( box, wxID_ANY, _( "Model:" ) ), 0, wxALIGN_CENTER_VERTICAL );
        mdCtrls[i] = new wxTextCtrl( box, wxID_ANY, existing_md );
        mdCtrls[i]->SetHint( wxT( "deepseek-chat / mimo-v2.5 / gpt-4o" ) );
        grid->Add( mdCtrls[i], 1, wxEXPAND );

        grid->Add( new wxStaticText( box, wxID_ANY, _( "API Key:" ) ), 0, wxALIGN_CENTER_VERTICAL );
        keyCtrls[i] = new wxTextCtrl( box, wxID_ANY, existing_key,
                                      wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD );
        keyCtrls[i]->SetHint( wxT( "sk-..." ) );
        grid->Add( keyCtrls[i], 1, wxEXPAND );

        boxSz->Add( grid, 1, wxEXPAND | wxALL, 10 );
        profileSizer->Add( boxSz, 0, wxEXPAND | wxBOTTOM, 8 );
    }

    scrolled->SetSizer( profileSizer );
    scrolled->FitInside();
    sz->Add( scrolled, 1, wxEXPAND | wxLEFT | wxRIGHT, 12 );

    wxCheckBox* kbPersistCb = nullptr;
    if( aShowKnowledgeBaseOption )
    {
        kbPersistCb = new wxCheckBox( &dlg, wxID_ANY,
                _( "长期保留知识库内容（关闭对话框后仍保留，否则自动清除）" ) );
        kbPersistCb->SetValue( aSettings.kbPersistMemory );
        sz->Add( kbPersistCb, 0, wxLEFT | wxRIGHT | wxTOP, 12 );
    }

    // Buttons
    wxBoxSizer* btnSz = new wxBoxSizer( wxHORIZONTAL );
    btnSz->AddStretchSpacer();
    btnSz->Add( new wxButton( &dlg, wxID_CANCEL, _( "取消" ) ), 0, wxRIGHT, 8 );
    btnSz->Add( new wxButton( &dlg, wxID_OK, _( "保存" ) ), 0 );
    sz->Add( btnSz, 0, wxEXPAND | wxALL, 12 );

    dlg.SetSizer( sz );
    dlg.Layout();

    if( dlg.ShowModal() == wxID_OK )
    {
        aSettings.profiles.clear();
        for( int i = 0; i < MAX_PROFILES; i++ )
        {
            AI_PROFILE p;
            p.endpoint = epCtrls[i]->GetValue().Strip();
            p.model    = mdCtrls[i]->GetValue().Strip();
            p.apiKey   = keyCtrls[i]->GetValue().Strip();
            aSettings.profiles.push_back( p );
        }

        // Sync legacy fields (use first profile with a key)
        for( const auto& p : aSettings.profiles )
        {
            if( !p.apiKey.IsEmpty() )
            {
                aSettings.endpoint = p.endpoint;
                aSettings.model    = p.model;
                aSettings.apiKey   = p.apiKey;
                break;
            }
        }

        if( kbPersistCb )
            aSettings.kbPersistMemory = kbPersistCb->GetValue();

        ai_settings_save( aSettings );
        return true;
    }
    return false;
}
