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
#include "ai_agent_protocol.h"

#include <kicad_curl/kicad_curl_easy.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <thread>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/tokenzr.h>


/// Append a line to %APPDATA%/kicad/ai_debug.log
void aiLog( const wxString& aMsg )
{
    static wxString s_logPath;

    if( s_logPath.IsEmpty() )
    {
        s_logPath = wxStandardPaths::Get().GetUserDataDir()
                    + wxFileName::GetPathSeparator() + wxT( "ai_debug.log" );
    }

    // Ensure directory exists
    wxFileName fn( s_logPath );
    fn.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL );

    std::ofstream ofs( s_logPath.utf8_string(), std::ios::app );
    if( ofs.is_open() )
    {
        // Timestamp
        wxDateTime now = wxDateTime::Now();
        ofs << now.Format( wxT( "%Y-%m-%d %H:%M:%S" ) ).utf8_string() << " " << aMsg.utf8_string() << std::endl;
    }
}


AI_API_CLIENT::AI_API_CLIENT()
{
}

nlohmann::json AI_API_CLIENT::callAgent( const nlohmann::json& aMessages, const nlohmann::json& aTools,
                                        bool aAllowToolCalls )
{
    m_lastError.Clear();
    try
    {
        bool anthropic = apiFormat() == AI_API_FORMAT::ANTHROPIC;
        auto request = ai_agent::BuildRequest( m_settings.model.utf8_string(), anthropic, aMessages,
                                               aTools, aAllowToolCalls );
        KICAD_CURL_EASY curl;
        curl.SetURL( m_settings.endpoint.utf8_string() );
        curl.SetHeader( "Content-Type", "application/json" );
        if( anthropic )
        {
            curl.SetHeader( "x-api-key", m_settings.apiKey.utf8_string() );
            curl.SetHeader( "anthropic-version", "2023-06-01" );
        }
        else
            curl.SetHeader( "Authorization", "Bearer " + m_settings.apiKey.utf8_string() );
        curl.SetPostFields( request.dump() );
        curl.SetTimeout( 120 );
        if( curl.Perform() != 0 )
            throw std::runtime_error( "Agent network request failed." );
        if( curl.GetResponseStatusCode() != 200 )
        {
            m_lastError = wxString::Format( _( "智能体请求失败，HTTP %d。请检查模型是否支持工具调用。" ),
                                            curl.GetResponseStatusCode() );
            return nullptr;
        }
        return ai_agent::ParseReply( nlohmann::json::parse( curl.GetBuffer() ), anthropic );
    }
    catch( const std::exception& e )
    {
        m_lastError = wxString::FromUTF8( e.what() );
        return nullptr;
    }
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


AI_API_FORMAT AI_API_CLIENT::apiFormat() const
{
    wxString url = m_settings.endpoint.Lower();

    if( url.Contains( wxT( "anthropic" ) ) || url.EndsWith( wxT( "/messages" ) ) )
        return AI_API_FORMAT::ANTHROPIC;

    return AI_API_FORMAT::OPENAI;
}


wxString AI_API_CLIENT::buildRequestBody( const wxString& aUserMessage, bool aStream ) const
{
    nlohmann::json request;

    if( apiFormat() == AI_API_FORMAT::ANTHROPIC )
    {
        request["model"] = m_settings.model.utf8_string();
        request["max_tokens"] = 4096;

        if( aStream )
            request["stream"] = true;

        wxString systemPrompt;
        if( !m_history.empty() && m_history[0].role == wxT( "system" ) )
            systemPrompt = m_history[0].content;

        if( !systemPrompt.IsEmpty() )
            request["system"] = systemPrompt.utf8_string();

        request["messages"] = nlohmann::json::array();

        for( size_t i = 0; i < m_history.size(); i++ )
        {
            if( m_history[i].role == wxT( "system" ) )
                continue;

            request["messages"].push_back( { { "role", m_history[i].role.utf8_string() },
                                             { "content", m_history[i].content.utf8_string() } } );
        }

        request["messages"].push_back( { { "role", "user" }, { "content", aUserMessage.utf8_string() } } );
    }
    else
    {
        request["model"] = m_settings.model.utf8_string();
        request["temperature"] = 0.3;
        request["max_tokens"]  = 4096;

        if( aStream )
            request["stream"] = true;

        request["messages"] = nlohmann::json::array();

        for( const AI_MESSAGE& msg : m_history )
        {
            request["messages"].push_back(
                    { { "role", msg.role.utf8_string() }, { "content", msg.content.utf8_string() } } );
        }

        request["messages"].push_back( { { "role", "user" }, { "content", aUserMessage.utf8_string() } } );
    }

    return wxString::FromUTF8( request.dump() );
}


wxString AI_API_CLIENT::parseAnthropicResponse( const std::string& aRawJson ) const
{
    nlohmann::json response = nlohmann::json::parse( aRawJson );

    if( response.contains( "content" ) && response["content"].is_array()
        && !response["content"].empty() )
    {
        for( const auto& block : response["content"] )
        {
            if( block.contains( "type" ) && block["type"] == "text"
                && block.contains( "text" ) )
            {
                return wxString::FromUTF8( block["text"].get<std::string>() );
            }
        }
    }

    return wxEmptyString;
}


wxString AI_API_CLIENT::parseOpenAIResponse( const std::string& aRawJson ) const
{
    nlohmann::json response = nlohmann::json::parse( aRawJson );

    if( response.contains( "choices" ) && !response["choices"].empty() )
    {
        const auto& msg = response["choices"][0]["message"];
        if( msg.contains( "content" ) && msg["content"].is_string() )
            return wxString::FromUTF8( msg["content"].get<std::string>() );
    }

    return wxEmptyString;
}


wxString AI_API_CLIENT::callBlocking( const wxString& aUserMessage )
{
    m_lastError.Clear();

    if( m_settings.apiKey.IsEmpty() )
    {
        m_lastError = _( "API key not configured." );
        return wxEmptyString;
    }

    bool isAnthropic = ( apiFormat() == AI_API_FORMAT::ANTHROPIC );

    aiLog( wxString::Format( wxT( "[BLOCKING] endpoint=%s model=%s format=%s" ),
                             m_settings.endpoint, m_settings.model,
                             isAnthropic ? wxT( "Anthropic" ) : wxT( "OpenAI" ) ) );

    KICAD_CURL_EASY curl;
    curl.SetURL( m_settings.endpoint.utf8_string() );
    curl.SetHeader( "Content-Type", "application/json" );

    if( isAnthropic )
    {
        curl.SetHeader( "x-api-key", m_settings.apiKey.utf8_string() );
        curl.SetHeader( "anthropic-version", "2023-06-01" );
    }
    else
    {
        curl.SetHeader( "Authorization", "Bearer " + m_settings.apiKey.utf8_string() );
    }

    wxString body = buildRequestBody( aUserMessage, false );
    aiLog( wxT( "Request body (len=" ) + wxString::Format(wxT("%zu"), body.length()) + wxT( "): " ) + body.Left( 3000 ) );

    curl.SetPostFields( body.utf8_string() );
    curl.SetTimeout( 120 );

    int result = curl.Perform();
    if( result != 0 )
    {
        m_lastError = wxString::Format( _( "CURL error %d: %s" ),
                                        result, curl.GetErrorText( result ) );
        aiLog( wxT( "ERROR: " ) + m_lastError );
        return wxEmptyString;
    }

    int httpCode = curl.GetResponseStatusCode();
    wxString responseBody = wxString::FromUTF8( curl.GetBuffer() );

    aiLog( wxString::Format( wxT( "HTTP %d, body: %s" ), httpCode,
                             responseBody.Left( 500 ) ) );

    if( httpCode != 200 )
    {
        m_lastError = wxString::Format( _( "HTTP %d: %s" ), httpCode,
                                        responseBody.Left( 300 ) );
        return wxEmptyString;
    }

    try
    {
        wxString content;

        if( isAnthropic )
            content = parseAnthropicResponse( curl.GetBuffer() );
        else
            content = parseOpenAIResponse( curl.GetBuffer() );

        if( content.IsEmpty() )
        {
            m_lastError = wxString::Format( _( "Cannot parse response. Raw: %s" ),
                                            responseBody.Left( 300 ) );
            aiLog( wxT( "PARSE FAIL: " ) + m_lastError );
            return wxEmptyString;
        }

        addUserMessage( aUserMessage );
        addAssistantMessage( content );
        return content;
    }
    catch( const std::exception& e )
    {
        m_lastError = wxString::Format( _( "JSON parse error: %s" ), e.what() );
        aiLog( wxT( "EXCEPTION: " ) + m_lastError );
        return wxEmptyString;
    }
}


/// Process a single SSE data line (JSON). Updates fullResponse and calls chunk callback.
/// aFormatDetected: 0=auto, 1=Anthropic, 2=OpenAI. Returns detected format.
static int processSSEDataLine( const wxString& aJsonStr, wxString& aFullResponse,
                               const std::function<void( const wxString& )>& aChunkCallback,
                               int aFormatDetected )
{
    if( aJsonStr == wxT( "[DONE]" ) )
        return aFormatDetected;

    try
    {
        nlohmann::json chunkJson = nlohmann::json::parse( aJsonStr.utf8_string() );

        // Auto-detect format from first data chunk
        if( aFormatDetected == 0 )
        {
            if( chunkJson.contains( "type" )
                && ( chunkJson["type"] == "message_start"
                     || chunkJson["type"] == "content_block_delta" ) )
            {
                aFormatDetected = 1; // Anthropic
            }
            else if( chunkJson.contains( "choices" ) )
            {
                aFormatDetected = 2; // OpenAI
            }
        }

        if( aFormatDetected == 1 )
        {
            // Anthropic: content_block_delta with text_delta or thinking_delta
            if( chunkJson.contains( "type" )
                && chunkJson["type"] == "content_block_delta"
                && chunkJson.contains( "delta" ) )
            {
                const auto& delta = chunkJson["delta"];

                // Handle both text_delta and thinking_delta
                if( delta.contains( "text" ) )
                {
                    wxString text = wxString::FromUTF8(
                            delta["text"].get<std::string>() );
                    aFullResponse += text;

                    if( aChunkCallback )
                        aChunkCallback( text );
                }
                else if( delta.contains( "thinking" ) )
                {
                    wxString text = wxString::FromUTF8(
                            delta["thinking"].get<std::string>() );
                    aFullResponse += text;

                    if( aChunkCallback )
                        aChunkCallback( text );
                }
            }
        }
        else
        {
            // OpenAI: choices[0].delta.content
            // content may be null in first chunk (role announcement), skip it
            if( chunkJson.contains( "choices" )
                && !chunkJson["choices"].empty()
                && chunkJson["choices"][0].contains( "delta" )
                && chunkJson["choices"][0]["delta"].contains( "content" )
                && chunkJson["choices"][0]["delta"]["content"].is_string() )
            {
                wxString text = wxString::FromUTF8(
                        chunkJson["choices"][0]["delta"]["content"]
                                .get<std::string>() );
                aFullResponse += text;

                if( aChunkCallback )
                    aChunkCallback( text );
            }
        }
    }
    catch( const std::exception& e )
    {
        aiLog( wxString::Format( wxT( "SSE parse err: %s json: %s" ),
                                 wxString( e.what() ), aJsonStr.Left( 200 ) ) );
    }

    return aFormatDetected;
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

    bool isAnthropic = ( apiFormat() == AI_API_FORMAT::ANTHROPIC );

    aiLog( wxString::Format( wxT( "[STREAMING] endpoint=%s model=%s format=%s" ),
                             m_settings.endpoint, m_settings.model,
                             isAnthropic ? wxT( "Anthropic" ) : wxT( "OpenAI" ) ) );

    // Callers already run callStreaming() on their own worker thread, so this
    // runs synchronously on the caller's thread rather than spawning another.
    wxString endpoint = m_settings.endpoint;
    wxString apiKey   = m_settings.apiKey;

    {
        KICAD_CURL_EASY curl;
        curl.SetURL( endpoint.utf8_string() );
        curl.SetHeader( "Content-Type", "application/json" );

        if( isAnthropic )
        {
            curl.SetHeader( "x-api-key", apiKey.utf8_string() );
            curl.SetHeader( "anthropic-version", "2023-06-01" );
        }
        else
        {
            curl.SetHeader( "Authorization", "Bearer " + apiKey.utf8_string() );
        }

        wxString body = buildRequestBody( aUserMessage, true );
        aiLog( wxT( "Request body (len=" ) + wxString::Format(wxT("%zu"), body.length()) + wxT( "): " ) + body.Left( 3000 ) );

        curl.SetPostFields( body.utf8_string() );
        curl.SetTimeout( 180 );
        curl.SetStallTimeout( 10, 30 );
        curl.SetHeader( "Accept", "text/event-stream" );

        wxString fullResponse;
        int formatDetected = 0; // 0=auto, 1=Anthropic, 2=OpenAI
        std::string lineBuf;    // raw bytes; split on '\n' before UTF-8 decoding so a
                                 // multi-byte character split across chunks is never corrupted
        bool sawSSELine = false;

        // Incrementally parse SSE "data: " lines as bytes arrive, instead of waiting
        // for Perform() to return -- this is what actually makes streaming visible to
        // the user during long responses, rather than everything appearing at once
        // right before "done" fires.
        curl.SetChunkCallback( [&]( const std::string& chunk )
        {
            // Mirrors the previous post-hoc "result==0 && httpCode==200" gate: don't
            // interpret an error response body as streamed assistant text. Headers
            // (and therefore the status code) are available before any body bytes are.
            if( curl.GetResponseStatusCode() != 200 )
                return;

            lineBuf.append( chunk );

            size_t pos;
            while( ( pos = lineBuf.find( '\n' ) ) != std::string::npos )
            {
                wxString line = wxString::FromUTF8( lineBuf.substr( 0, pos ) );
                lineBuf.erase( 0, pos + 1 );

                wxString trimmed = line.Strip( wxString::trailing );

                if( trimmed.IsEmpty() || trimmed.StartsWith( wxT( "event: " ) ) )
                    continue;

                if( trimmed.StartsWith( wxT( "data: " ) ) )
                {
                    sawSSELine = true;
                    wxString jsonStr = trimmed.Mid( 6 );
                    formatDetected = processSSEDataLine(
                            jsonStr, fullResponse, aChunkCallback, formatDetected );
                }
            }
        } );

        aiLog( wxT( "Performing CURL..." ) );
        int result = curl.Perform();

        int httpCode = curl.GetResponseStatusCode();
        const std::string& rawBuffer = curl.GetBuffer();

        aiLog( wxString::Format( wxT( "CURL done: result=%d http=%d bufSize=%zu" ),
                                 result, httpCode, rawBuffer.size() ) );

        // Flush a trailing line that never got a terminating '\n' -- otherwise the
        // last chunk of a response is silently dropped.
        if( result == 0 && httpCode == 200 && !lineBuf.empty() )
        {
            wxString trimmed = wxString::FromUTF8( lineBuf ).Strip( wxString::trailing );

            if( !trimmed.IsEmpty() && trimmed.StartsWith( wxT( "data: " ) ) )
            {
                sawSSELine = true;
                formatDetected = processSSEDataLine(
                        trimmed.Mid( 6 ), fullResponse, aChunkCallback, formatDetected );
            }
        }

        if( result == 0 && httpCode == 200 && !rawBuffer.empty() && !sawSSELine )
        {
            // Server ignored "stream": true and returned a single JSON blob instead
            // of SSE -- fall back to parsing the complete buffer.
            aiLog( wxT( "Parsing as plain JSON" ) );

            try
            {
                nlohmann::json response = nlohmann::json::parse( rawBuffer );

                // Try Anthropic format
                if( response.contains( "content" )
                    && response["content"].is_array() )
                {
                    formatDetected = 1;
                    for( const auto& block : response["content"] )
                    {
                        if( block.contains( "text" ) )
                        {
                            fullResponse = wxString::FromUTF8(
                                    block["text"].get<std::string>() );
                            break;
                        }
                    }
                }
                // Try OpenAI format
                else if( response.contains( "choices" )
                         && !response["choices"].empty() )
                {
                    formatDetected = 2;
                    fullResponse = wxString::FromUTF8(
                            response["choices"][0]["message"]["content"]
                                    .get<std::string>() );
                }
            }
            catch( const std::exception& e )
            {
                aiLog( wxString::Format( wxT( "JSON parse err: %s" ),
                                         wxString( e.what() ) ) );
            }
        }
        else if( result != 0 )
        {
            m_lastError = wxString::Format( _( "CURL error %d: %s" ),
                                            result, curl.GetErrorText( result ) );
            aiLog( wxT( "ERROR: " ) + m_lastError );
        }
        else if( httpCode != 200 )
        {
            m_lastError = wxString::Format( _( "HTTP %d: %s" ), httpCode,
                                            wxString::FromUTF8( rawBuffer ).Left( 300 ) );
            aiLog( wxT( "ERROR: " ) + m_lastError );
        }

        aiLog( wxString::Format( wxT( "Response: length=%zu format=%d" ),
                                 fullResponse.length(), formatDetected ) );

        if( fullResponse.IsEmpty() && m_lastError.IsEmpty() )
        {
            m_lastError = wxString::Format(
                    _( "Empty response. HTTP %d, bufSize=%zu" ),
                    httpCode, rawBuffer.size() );
            aiLog( wxT( "EMPTY: " ) + m_lastError );
            aiLog( wxT( "Raw buffer: " ) + wxString::FromUTF8( rawBuffer ).Left( 500 ) );
        }

        if( aDoneCallback )
            aDoneCallback( fullResponse );
    }

    return true;
}
