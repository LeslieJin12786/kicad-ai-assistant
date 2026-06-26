/*
 * KiCad AI - Multi-profile settings
 * Supports multiple API profiles with auto-routing
 */
#ifndef AI_SETTINGS_H
#define AI_SETTINGS_H

#include <wx/string.h>
#include <vector>

class wxWindow;

/// Single API profile (endpoint + model + key)
struct AI_PROFILE
{
    wxString name;      // Display name: "deepseek", "mimo", "gpt-4o"
    wxString endpoint;
    wxString model;
    wxString apiKey;
};

/// All AI settings: multiple profiles + routing config
struct AI_SETTINGS
{
    std::vector<AI_PROFILE> profiles;
    int defaultProfile = 0;   // Index for text-only requests
    int visionProfile = 1;    // Index for image requests

    // Legacy single-model access (uses profiles[0])
    wxString endpoint;
    wxString model;
    wxString apiKey;
};

/// Load settings from %APPDATA%/kicad/kicad_ai_settings.json
AI_SETTINGS ai_settings_load();

/// Save settings
void ai_settings_save( const AI_SETTINGS& aSettings );

/// Show settings dialog, returns true if user saved
bool ai_settings_show_dialog( wxWindow* aParent, AI_SETTINGS& aSettings );

/// Get the profile index for a request (0=text default, 1=vision, -1=auto)
int ai_resolve_profile( const AI_SETTINGS& aSettings, bool aHasImages );

#endif // AI_SETTINGS_H
