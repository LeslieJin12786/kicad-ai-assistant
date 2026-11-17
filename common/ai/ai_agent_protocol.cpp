/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#include "ai_agent_protocol.h"
#include <stdexcept>
#include <set>

using nlohmann::json;

json ai_agent::BuildRequest( const std::string& aModel, bool aAnthropic, const json& aMessages,
                             const json& aTools, bool aAllowToolCalls )
{
    json req = { { "model", aModel }, { "max_tokens", 4096 }, { "stream", false } };
    if( !aAnthropic )
    {
        req["messages"] = aMessages;
        req["temperature"] = 0.3;
        if( !aTools.empty() )
        {
            req["tools"] = aTools;
            if( !aAllowToolCalls )
                req["tool_choice"] = "none";
        }
        return req;
    }

    req["messages"] = json::array();
    for( const auto& msg : aMessages )
    {
        const std::string role = msg.at( "role" );
        if( role == "system" )
        {
            req["system"] = msg.at( "content" );
            continue;
        }

        json        blocks = json::array();
        std::string antRole = role;
        if( role == "tool" )
        {
            antRole = "user";
            blocks.push_back( { { "type", "tool_result" },
                                { "tool_use_id", msg.at( "tool_call_id" ) },
                                { "content", msg.at( "content" ) } } );
        }
        else
        {
            if( msg.contains( "content" ) && msg["content"].is_string() && !msg["content"].get<std::string>().empty() )
                blocks.push_back( { { "type", "text" }, { "text", msg["content"] } } );
            for( const auto& call : msg.value( "tool_calls", json::array() ) )
                blocks.push_back(
                        { { "type", "tool_use" },
                          { "id", call.at( "id" ) },
                          { "name", call.at( "function" ).at( "name" ) },
                          { "input", json::parse( call.at( "function" ).at( "arguments" ).get<std::string>() ) } } );
        }
        if( blocks.empty() )
            continue;
        // Anthropic requires consecutive tool results to be in the same user message.
        auto& messages = req["messages"];
        if( !messages.empty() && messages.back()["role"] == antRole )
            for( const auto& block : blocks )
                messages.back()["content"].push_back( block );
        else
            messages.push_back( { { "role", antRole }, { "content", blocks } } );
    }
    if( !aTools.empty() )
    {
        req["tools"] = json::array();
        for( const auto& tool : aTools )
        {
            const auto& f = tool.at( "function" );
            req["tools"].push_back( { { "name", f.at( "name" ) },
                                      { "description", f.at( "description" ) },
                                      { "input_schema", f.at( "parameters" ) } } );
        }
        if( !aAllowToolCalls )
            req["tool_choice"] = { { "type", "none" } };
    }
    return req;
}

bool ai_agent::TOOL_EVIDENCE::Record( const json& aCall, const std::string& aResult )
{
    const auto& function = aCall.at( "function" );
    const std::string key = function.at( "name" ).get<std::string>() + "\n"
                            + json::parse( function.at( "arguments" ).get<std::string>() ).dump();
    auto [entry, inserted] = m_results.try_emplace( key, aResult );
    if( inserted )
        return true;
    if( entry->second == aResult )
        return false;
    entry->second = aResult;
    return true;
}

json ai_agent::ParseReply( const json& aResponse, bool aAnthropic )
{
    json message = { { "role", "assistant" }, { "content", "" } };
    json calls = json::array();
    if( aAnthropic )
    {
        if( aResponse.value( "stop_reason", "" ) == "max_tokens" )
            throw std::runtime_error( "Agent reply exceeded the output limit; no tools executed." );
        std::string text;
        for( const auto& block : aResponse.at( "content" ) )
        {
            if( block.at( "type" ) == "text" )
                text += block.at( "text" ).get<std::string>();
            else if( block.at( "type" ) == "tool_use" )
                calls.push_back(
                        { { "id", block.at( "id" ) },
                          { "type", "function" },
                          { "function",
                            { { "name", block.at( "name" ) }, { "arguments", block.at( "input" ).dump() } } } } );
        }
        message["content"] = text;
    }
    else
    {
        const auto& choice = aResponse.at( "choices" ).at( 0 );
        if( choice.value( "finish_reason", "" ) == "length" )
            throw std::runtime_error( "Agent reply exceeded the output limit; no tools executed." );
        const auto& m = choice.at( "message" );
        if( m.contains( "content" ) && m["content"].is_string() )
            message["content"] = m["content"];
        calls = m.value( "tool_calls", json::array() );
    }

    if( !calls.is_array() || calls.size() > 6 )
        throw std::runtime_error( "Invalid or excessive tool calls." );
    std::set<std::string> ids;
    for( const auto& c : calls )
    {
        const std::string id = c.at( "id" );
        const std::string name = c.at( "function" ).at( "name" );
        const json        args = json::parse( c.at( "function" ).at( "arguments" ).get<std::string>() );
        if( id.empty() || name.empty() || !args.is_object() || !ids.insert( id ).second )
            throw std::runtime_error( "Malformed tool call." );
    }
    if( !calls.empty() )
        message["tool_calls"] = calls;
    if( calls.empty() && message["content"].get<std::string>().empty() )
        throw std::runtime_error( "Empty agent response." );
    return message;
}

void ai_agent::TrimHistory( json& aMessages, size_t aMaxBytes )
{
    while( aMessages.dump().size() > aMaxBytes )
    {
        size_t nextTurn = 0;
        for( size_t i = 2; i < aMessages.size(); ++i )
        {
            if( aMessages[i].at( "role" ) == "user" )
            {
                nextTurn = i;
                break;
            }
        }
        if( !nextTurn )
            break; // Keep the current turn intact, even when a tool returned a large result.
        aMessages.erase( aMessages.begin() + 1, aMessages.begin() + nextTurn );
    }
}
