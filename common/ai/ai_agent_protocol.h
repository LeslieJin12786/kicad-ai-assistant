/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#pragma once

#include <nlohmann/json.hpp>
#include <map>
#include <string>

namespace ai_agent
{
/** Build a native tool request from canonical OpenAI-style messages and tool definitions. */
nlohmann::json BuildRequest( const std::string& aModel, bool aAnthropic, const nlohmann::json& aMessages,
                             const nlohmann::json& aTools, bool aAllowToolCalls = true );

/** Detect repeated queries with unchanged results, ignoring call IDs and JSON formatting. */
class TOOL_EVIDENCE
{
public:
    /** Record a freshly executed query. Returns true when it provides new evidence. */
    bool Record( const nlohmann::json& aCall, const std::string& aResult );
    void Clear() { m_results.clear(); }

private:
    std::map<std::string, std::string> m_results;
};

/** Parse text and tool calls, preserving call IDs for the next request. Throws on malformed data. */
nlohmann::json ParseReply( const nlohmann::json& aResponse, bool aAnthropic );

/** Drop complete oldest turns. Never separate a tool call from its results. */
void TrimHistory( nlohmann::json& aMessages, size_t aMaxBytes );
} // namespace ai_agent
