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

#include "ai_api_client.h"

#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>

#include <thread>
#include <wx/log.h>


AI_API_CLIENT::AI_API_CLIENT()
{
}


void AI_API_CLIENT::setSystemPrompt( const wxString& aPrompt )
{
    // Remove existing system message if any
    if( !m_history.empty() && m_history[0].role == wxT( "system" ) )
        m_history.erase( m_history.begin() );

    m_history.insert( m_history.begin(), { wxT( "system" ), aPrompt } );
}


void AI_API_CLIENT::addMessage( const wxString& aRole, const wxString& aContent )
{
    m_history.push_back( { aRole, aContent } );
}


void AI_API_CLIENT::clearHistory()
{
    // Keep system prompt if present
    if( !m_history.empty() && m_history[0].role == wxT( "system" ) )
        m_history.erase( m_history.begin() + 1, m_history.end() );
    else
        m_history.clear();
}


int AI_API_CLIENT::estimateTokens( const wxString& aText )
{
    // Rough estimate: ~4 characters per token for mixed CN/EN text
    int len = static_cast<int>( aText.Length() );
    return std::max( 1, ( len + 3 ) / 4 );
}


void AI_API_CLIENT::trimHistory( int aMaxTokens, int aSystemTokens )
{
    int used = aSystemTokens;

    for( int i = static_cast<int>( m_history.size() ) - 1; i >= 0; i-- )
    {
        // Skip system message (index 0)
        if( i == 0 && m_history[i].role == wxT( "system" ) )
            continue;

        int msgTokens = estimateTokens( m_history[i].content );
        if( used + msgTokens > aMaxTokens )
        {
            m_history.erase( m_history.begin() + 1, m_history.begin() + i + 1 );
            break;
        }
        used += msgTokens;
    }
}


wxString AI_API_CLIENT::buildRequestBody( const wxString& aUserMessage, bool aStream ) const
{
    nlohmann::json request;
    request["model"]       = m_settings.model.ToStdString();
    request["temperature"] = 0.3;
    request["max_tokens"]  = 2000;

    if( aStream )
        request["stream"] = true;

    request["messages"] = nlohmann::json::array();

    for( const AI_MESSAGE& msg : m_history )
    {
        request["messages"].push_back( {
                { "role", msg.role.ToStdString() },
                { "content", msg.content.ToStdString() }
        } );
    }

    request["messages"].push_back( {
            { "role", "user" },
            { "content", aUserMessage.ToStdString() }
    } );

    return wxString::FromUTF8( request.dump() );
}


wxString AI_API_CLIENT::callBlocking( const wxString& aUserMessage )
{
    m_lastError.Clear();

    if( m_settings.apiKey.IsEmpty() )
    {
        m_lastError = _( "API key not configured." );
        return wxEmptyString;
    }

    KICAD_CURL_EASY curl;
    curl.SetURL( m_settings.endpoint.ToStdString() );
    curl.SetHeader( "Content-Type", "application/json" );
    curl.SetHeader( "Authorization", "Bearer " + m_settings.apiKey.ToStdString() );
    curl.SetPostFields( buildRequestBody( aUserMessage, false ).ToStdString() );
    curl.SetTimeout( 120 );

    int result = curl.Perform();
    if( result != 0 )
    {
        m_lastError = wxString::Format( _( "API request failed: %s" ),
                                        curl.GetErrorText( result ) );
        return wxEmptyString;
    }

    int httpCode = curl.GetResponseStatusCode();
    if( httpCode != 200 )
    {
        m_lastError = wxString::Format( _( "API error (HTTP %d):\n%s" ),
                                        httpCode,
                                        wxString::FromUTF8( curl.GetBuffer() ) );
        return wxEmptyString;
    }

    try
    {
        nlohmann::json response = nlohmann::json::parse( curl.GetBuffer() );
        wxString content = wxString::FromUTF8(
                response["choices"][0]["message"]["content"].get<std::string>() );

        // Add to history
        addUserMessage( aUserMessage );
        addAssistantMessage( content );

        return content;
    }
    catch( const std::exception& e )
    {
        m_lastError = wxString::Format( _( "Failed to parse API response: %s" ), e.what() );
        return wxEmptyString;
    }
}


bool AI_API_CLIENT::callStreaming(
        const wxString&                              aUserMessage,
        std::function<void( const wxString& chunk )> aChunkCallback,
        std::function<void( const wxString& full )>  aDoneCallback )
{
    if( m_settings.apiKey.IsEmpty() )
    {
        m_lastError = _( "API key not configured." );
        return false;
    }

    // Launch in a worker thread to avoid blocking the UI
    std::thread worker( [this, aUserMessage, aChunkCallback, aDoneCallback]()
    {
        KICAD_CURL_EASY curl;
        curl.SetURL( m_settings.endpoint.ToStdString() );
        curl.SetHeader( "Content-Type", "application/json" );
        curl.SetHeader( "Authorization", "Bearer " + m_settings.apiKey.ToStdString() );
        curl.SetPostFields( buildRequestBody( aUserMessage, true ).ToStdString() );
        curl.SetTimeout( 120 );

        // Streaming: use a write callback that parses SSE chunks
        wxString fullResponse;
        wxString buffer;

        auto writeCallback = [&]( char* data, size_t size, size_t nmemb ) -> size_t
        {
            size_t total = size * nmemb;
            buffer += wxString::FromUTF8( std::string( data, total ) );

            // Parse SSE lines: "data: {...}\n\n"
            while( true )
            {
                int pos = buffer.Find( wxT( "\n\n" ) );
                if( pos == wxNOT_FOUND )
                    break;

                wxString line = buffer.Left( pos );
                buffer = buffer.Mid( pos + 2 );

                if( !line.StartsWith( wxT( "data: " ) ) )
                    continue;

                wxString jsonStr = line.Mid( 6 );
                if( jsonStr == wxT( "[DONE]" ) )
                    continue;

                try
                {
                    nlohmann::json chunk = nlohmann::json::parse( jsonStr.ToStdString() );
                    if( chunk.contains( "choices" ) && !chunk["choices"].empty()
                        && chunk["choices"][0].contains( "delta" )
                        && chunk["choices"][0]["delta"].contains( "content" ) )
                    {
                        wxString text = wxString::FromUTF8(
                                chunk["choices"][0]["delta"]["content"].get<std::string>() );
                        fullResponse += text;

                        if( aChunkCallback )
                            aChunkCallback( text );
                    }
                }
                catch( ... ) {}
            }
            return total;
        };

        curl.SetTransferCallback(
                [&writeCallback]( size_t aDlTotal, size_t aDlNow, size_t aUlTotal, size_t aUlNow )
                {
                    wxUnusedVar( aDlTotal ); wxUnusedVar( aDlNow );
                    wxUnusedVar( aUlTotal ); wxUnusedVar( aUlNow );
                    return 0;
                }, 0 );

        // Actually use the response buffer with custom processing
        curl.SetHeader( "Accept", "text/event-stream" );
        int result = curl.Perform();

        if( result == 0 )
        {
            // Also process any remaining buffer
            const std::string& rawBuffer = curl.GetBuffer();
            if( !rawBuffer.empty() )
            {
                // Try parsing as non-streaming response
                try
                {
                    nlohmann::json response = nlohmann::json::parse( rawBuffer );
                    if( response.contains( "choices" ) )
                    {
                        wxString content = wxString::FromUTF8(
                                response["choices"][0]["message"]["content"].get<std::string>() );
                        fullResponse = content;
                        if( aChunkCallback )
                            aChunkCallback( content );
                    }
                }
                catch( ... ) {}
            }

            addUserMessage( aUserMessage );
            addAssistantMessage( fullResponse );

            if( aDoneCallback )
                aDoneCallback( fullResponse );
        }
        else
        {
            m_lastError = wxString::Format( _( "API stream error: %s" ),
                                            curl.GetErrorText( result ) );
            if( aDoneCallback )
                aDoneCallback( wxEmptyString );
        }
    } );

    worker.detach();
    return true;
}
