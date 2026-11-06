/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#pragma once

#include "ai_memory.h"
#include <functional>

class wxWindow;

/** Choose, rename or delete a conversation; returns its ID, "new", or an empty string. */
wxString ai_choose_conversation( wxWindow* aParent, AI_MEMORY_STORE& aStore,
                                  const wxString& aProject, const wxString& aEditor );

/** Edit a learning draft and its selected circuit associations before saving. */
wxString ai_edit_learning_note( wxWindow* aParent, AI_MEMORY_STORE& aStore,
                               const nlohmann::json& aDraft );

/** Browse learning notes; returns a source conversation ID when requested. */
wxString ai_show_learning_library( wxWindow* aParent, AI_MEMORY_STORE& aStore,
                                  const wxString& aProject,
                                  const std::function<bool( const nlohmann::json& )>& aLocate );
