/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#pragma once
#include "ai_memory.h"
class wxWindow;

/** Edit personal and current-project memories without invoking an LLM. */
void ai_show_memory_dialog( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject );
/** Review completed tasks, their tool results, and record explicitly supplied lessons. */
void ai_show_feedback_dialog( wxWindow* aParent, AI_MEMORY_STORE& aStore, const wxString& aProject );
