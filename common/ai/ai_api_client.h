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

#ifndef AI_API_CLIENT_H
#define AI_API_CLIENT_H

#include "ai_settings.h"

#include <functional>
#include <vector>
#include <wx/string.h>


/// A single chat message
struct AI_MESSAGE
{
    wxString role;    // "system", "user", "assistant"
    wxString content;
};


/// OpenAI-compatible Chat Completions API client with history and streaming
class AI_API_CLIENT
{
public:
    AI_API_CLIENT();

    void setSettings( const AI_SETTINGS& aSettings ) { m_settings = aSettings; }
    const AI_SETTINGS& settings() const { return m_settings; }
    bool isConfigured() const { return !m_settings.apiKey.IsEmpty(); }

    /// Set system prompt
    void setSystemPrompt( const wxString& aPrompt );

    /// Add a message to history
    void addMessage( const wxString& aRole, const wxString& aContent );
    void addUserMessage( const wxString& aContent )   { addMessage( wxT( "user" ), aContent ); }
    void addAssistantMessage( const wxString& aContent ) { addMessage( wxT( "assistant" ), aContent ); }

    /// Clear all history (keeps system prompt if set)
    void clearHistory();
    int  historySize() const { return static_cast<int>( m_history.size() ); }

    /// Estimate tokens from text (rough: ~4 chars per token)
    static int estimateTokens( const wxString& aText );

    /// Manage context window: drop oldest messages until total tokens <= maxTokens
    void trimHistory( int aMaxTokens, int aSystemTokens );

    /// Blocking API call, returns response text (empty on error, m_lastError set)
    wxString callBlocking( const wxString& aUserMessage );

    /// Streaming API call with chunk callback (called from a worker thread)
    /// aChunkCallback receives incremental text chunks
    /// aDoneCallback receives the full final text
    bool callStreaming( const wxString&                              aUserMessage,
                        std::function<void( const wxString& chunk )> aChunkCallback,
                        std::function<void( const wxString& full )>  aDoneCallback );

    /// Last error message
    const wxString& lastError() const { return m_lastError; }

private:
    wxString buildRequestBody( const wxString& aUserMessage, bool aStream ) const;

    AI_SETTINGS           m_settings;
    std::vector<AI_MESSAGE> m_history;   // includes system prompt as first msg if set
    wxString              m_lastError;
};

#endif // AI_API_CLIENT_H
