/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#pragma once

#include <functional>
#include <nlohmann/json.hpp>
#include <wx/string.h>

/** Persistent, project-scoped facts, conversations, task traces and user feedback. */
class AI_MEMORY_STORE
{
public:
    explicit AI_MEMORY_STORE( const wxString& aPath = DefaultPath() );
    static wxString DefaultPath();
    static wxString ProjectKey( const wxString& aPath );

    bool            Load();
    const wxString& Error() const { return m_error; }
    nlohmann::json  Memories( const wxString& aProject ) const;
    wxString        Context( const wxString& aProject, const wxString& aQuery, int aMaxChars ) const;
    bool PutMemory( const wxString& aProject, const wxString& aKind, const wxString& aText, const wxString& aSource,
                    const wxString& aId = wxEmptyString );
    bool DeleteMemory( const wxString& aId );
    nlohmann::json Conversation( const wxString& aSession ) const;
    bool           SaveConversation( const wxString& aSession, const nlohmann::json& aMessages );
    wxString       RecordTask( const wxString& aProject, const wxString& aQuestion, const wxString& aAnswer,
                               const nlohmann::json& aTrace );
    bool Feedback( const wxString& aTaskId, const wxString& aOutcome, const wxString& aLesson, bool aRemember );
    nlohmann::json Tasks( const wxString& aProject ) const;

    /** Named conversations retain complete text history independently of the model context window. */
    nlohmann::json Conversations( const wxString& aProject, const wxString& aEditor ) const;
    nlohmann::json FindConversation( const wxString& aId ) const;
    wxString ActiveConversation( const wxString& aChannel ) const;
    wxString NewConversation( const wxString& aProject, const wxString& aEditor, const wxString& aChannel );
    bool ActivateConversation( const wxString& aChannel, const wxString& aId );
    bool AppendTurn( const wxString& aId, const wxString& aQuestion, const wxString& aAnswer );
    bool RenameConversation( const wxString& aId, const wxString& aTitle, bool aAutomatic = false );
    bool DeleteConversation( const wxString& aId );

    /** User-reviewed learning notes preserve their source conversation and verified design locations. */
    nlohmann::json LearningNotes() const;
    wxString PutLearningNote( const nlohmann::json& aNote );
    bool DeleteLearningNote( const wxString& aId );
    wxString LearningContext( const wxString& aProject, const wxString& aQuery, int aMaxChars ) const;
    static wxString LocationLabel( const nlohmann::json& aLocation );
    /** Parse model text and bind only indexes into UI-resolved circuit locations. */
    static nlohmann::json ApplyLearningSummary( const wxString& aResponse, const nlohmann::json& aDraft );

private:
    bool           Update( const std::function<void( nlohmann::json& )>& aUpdate );
    wxString       m_path;
    wxString       m_error;
    nlohmann::json m_data;
};
