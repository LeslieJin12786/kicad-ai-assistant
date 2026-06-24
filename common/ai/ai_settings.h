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

#ifndef AI_SETTINGS_H
#define AI_SETTINGS_H

#include <wx/string.h>

class wxWindow;

/// Shared AI API settings (endpoint, model, key)
struct AI_SETTINGS
{
    wxString endpoint;
    wxString model;
    wxString apiKey;
};

/// Load settings from %APPDATA%/kicad/kicad_ai_settings.json
AI_SETTINGS ai_settings_load();

/// Save settings to %APPDATA%/kicad/kicad_ai_settings.json
void ai_settings_save( const AI_SETTINGS& aSettings );

/// Show a modal settings dialog, returns true if user saved
bool ai_settings_show_dialog( wxWindow* aParent, AI_SETTINGS& aSettings );

#endif // AI_SETTINGS_H
