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
#include <nlohmann/json.hpp>

#include <functional>
#include <vector>
#include <wx/string.h>

/// Append a diagnostic line to %APPDATA%/kicad/ai_debug.log
void aiLog( const wxString& aMsg );

/// A single chat message
struct AI_MESSAGE
{
    wxString role;    // "system", "user", "assistant"
    wxString content;
};


/// API format: auto-detected from endpoint URL
enum class AI_API_FORMAT
{
    OPENAI,     // OpenAI Chat Completions: /v1/chat/completions
    ANTHROPIC   // Anthropic Messages: /v1/messages
};


/// Chat Completions API client supporting both OpenAI and Anthropic formats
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

    /// Streaming API call with chunk callback. Blocks the calling thread until the
    /// request completes; callers are expected to invoke this from their own worker
    /// thread. Does not modify history -- callers add the user/assistant messages.
    /// aChunkCallback receives incremental text chunks
    /// aDoneCallback receives the full final text
    bool callStreaming( const wxString&                              aUserMessage,
                        std::function<void( const wxString& chunk )> aChunkCallback,
                        std::function<void( const wxString& full )>  aDoneCallback );

    /// Last error message
    const wxString& lastError() const { return m_lastError; }

    /// Detected API format based on endpoint URL
    AI_API_FORMAT apiFormat() const;

    /** Blocking native tool call. History is owned by the UI; no editor access on this thread. */
    nlohmann::json callAgent( const nlohmann::json& aMessages, const nlohmann::json& aTools,
                              bool aAllowToolCalls = true );

    const std::vector<AI_MESSAGE>& messages() const { return m_history; }

private:
    wxString buildRequestBody( const wxString& aUserMessage, bool aStream ) const;

    /// Parse an Anthropic JSON response, extract assistant text
    wxString parseAnthropicResponse( const std::string& aRawJson ) const;

    /// Parse an OpenAI JSON response, extract assistant text
    wxString parseOpenAIResponse( const std::string& aRawJson ) const;

    AI_SETTINGS             m_settings;
    std::vector<AI_MESSAGE> m_history;   // includes system prompt as first msg if set
    wxString                m_lastError;
};

#endif // AI_API_CLIENT_H
