/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License, version 2 or any later version.
 */
#include <boost/test/unit_test.hpp>
#include <ai/ai_agent_protocol.h>
#include <ai/ai_memory.h>
#include <ai/ai_tool_executor.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

using nlohmann::json;

namespace
{
struct MEMORY_FIXTURE
{
    wxInitializer wx;
    wxString      path = wxFileName::CreateTempFileName( wxT( "kicad-ai-test-" ) );
    MEMORY_FIXTURE() { wxRemoveFile( path ); }
    ~MEMORY_FIXTURE()
    {
        if( wxFileName::FileExists( path ) )
            wxRemoveFile( path );
        if( wxFileName::FileExists( path + wxT( ".lock" ) ) )
            wxRemoveFile( path + wxT( ".lock" ) );
    }
};

json toolCall( const std::string& aId )
{
    return { { "id", aId },
             { "type", "function" },
             { "function", { { "name", "component" }, { "arguments", R"({"ref":"U1"})" } } } };
}
} // namespace

BOOST_FIXTURE_TEST_SUITE( AIMemory, MEMORY_FIXTURE )

BOOST_AUTO_TEST_CASE( ConfigurationOverrideIsolatedFromDefaultStorage )
{
    wxString original;
    bool     wasSet = wxGetEnv( wxT( "KICAD_CONFIG_HOME" ), &original );
    wxString configHome = wxFileName( path ).GetPath();
    BOOST_REQUIRE( wxSetEnv( wxT( "KICAD_CONFIG_HOME" ), configHome ) );
    wxString isolated = AI_MEMORY_STORE::DefaultPath();
    wxSetEnv( wxT( "KICAD_CONFIG_HOME" ), wxEmptyString );
    wxString fallback = AI_MEMORY_STORE::DefaultPath();
    if( wasSet )
        wxSetEnv( wxT( "KICAD_CONFIG_HOME" ), original );
    else
        wxUnsetEnv( wxT( "KICAD_CONFIG_HOME" ) );
    wxFileName expectedDefault( wxStandardPaths::Get().GetUserConfigDir(), wxT( "ai_memory.json" ) );
    expectedDefault.AppendDir( wxT( "kicad" ) );
    BOOST_CHECK( isolated == wxFileName( configHome, wxT( "ai_memory.json" ) ).GetFullPath() );
    BOOST_CHECK( fallback == expectedDefault.GetFullPath() );
}

BOOST_AUTO_TEST_CASE( PersistenceAndProjectIsolation )
{
    AI_MEMORY_STORE writer( path );
    BOOST_REQUIRE( writer.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "输入电压 24V" ), wxT( "user" ) ) );
    BOOST_REQUIRE( writer.PutMemory( wxT( "B" ), wxT( "decision" ), wxT( "采用隔离电源" ), wxT( "user" ) ) );
    BOOST_REQUIRE( writer.PutMemory( wxEmptyString, wxT( "preference" ), wxT( "回答使用中文" ), wxT( "user" ) ) );
    AI_MEMORY_STORE reader( path );
    BOOST_REQUIRE( reader.Load() );
    BOOST_CHECK_EQUAL( reader.Memories( wxT( "A" ) ).size(), 2 );
    BOOST_CHECK_EQUAL( reader.Memories( wxEmptyString ).size(), 1 );
    BOOST_CHECK( reader.Context( wxT( "A" ), wxT( "输入电压" ), 5000 ).Contains( wxT( "24V" ) ) );
    BOOST_CHECK( !reader.Context( wxT( "A" ), wxT( "隔离电源" ), 5000 ).Contains( wxT( "采用隔离电源" ) ) );
}

BOOST_AUTO_TEST_CASE( MergeEditDeleteAndDuplicate )
{
    AI_MEMORY_STORE a( path ), b( path );
    BOOST_REQUIRE( a.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "24V" ), wxT( "user" ) ) );
    BOOST_REQUIRE( b.Load() );
    BOOST_REQUIRE( a.PutMemory( wxT( "A" ), wxT( "decision" ), wxT( "隔离" ), wxT( "user" ) ) );
    BOOST_REQUIRE( b.PutMemory( wxT( "A" ), wxT( "preference" ), wxT( "中文" ), wxT( "user" ) ) );
    BOOST_REQUIRE( b.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "24V" ), wxT( "user" ) ) );
    BOOST_CHECK_EQUAL( b.Memories( wxT( "A" ) ).size(), 3 );
    wxString id = wxString::FromUTF8( b.Memories( wxT( "A" ) )[0]["id"].get<std::string>() );
    BOOST_REQUIRE( a.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "48V" ), wxT( "user" ), id ) );
    BOOST_REQUIRE( b.DeleteMemory( id ) );
    BOOST_CHECK( !a.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "96V" ), wxT( "user" ), id ) );
    BOOST_REQUIRE( a.Load() );
    BOOST_CHECK_EQUAL( a.Memories( wxT( "A" ) ).size(), 2 );
}

BOOST_AUTO_TEST_CASE( RepeatedQueryTermsDoNotDominateRetrieval )
{
    AI_MEMORY_STORE store( path );
    BOOST_REQUIRE( store.PutMemory( wxT( "A" ), wxT( "experience" ), wxT( "电源" ), wxT( "user" ) ) );
    BOOST_REQUIRE( store.PutMemory( wxT( "A" ), wxT( "experience" ), wxT( "隔离供电" ), wxT( "user" ) ) );
    wxString query;
    for( int i = 0; i < 2000; ++i )
        query += wxT( "电源 " );
    query += wxT( "隔离供电" );
    wxString context = store.Context( wxT( "A" ), query, 5000 );
    BOOST_REQUIRE( context.Contains( wxT( "隔离供电" ) ) );
    BOOST_REQUIRE( context.Contains( wxT( "电源" ) ) );
    BOOST_CHECK( context.Find( wxT( "隔离供电" ) ) < context.Find( wxT( "电源" ) ) );
}

BOOST_AUTO_TEST_CASE( CorruptionDoesNotOverwriteData )
{
    wxFile f( path, wxFile::write );
    BOOST_REQUIRE( f.Write( wxT( "{broken" ) ) );
    f.Close();
    AI_MEMORY_STORE store( path );
    BOOST_CHECK( !store.Load() );
    BOOST_CHECK( !store.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "24V" ), wxT( "user" ) ) );
    wxFile   original( path );
    wxString text;
    BOOST_REQUIRE( original.ReadAll( &text ) );
    BOOST_CHECK( text == wxT( "{broken" ) );
}

BOOST_AUTO_TEST_CASE( ExclusiveWriterAndInvalidUpdate )
{
    AI_MEMORY_STORE store( path );
    BOOST_REQUIRE( store.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "24V" ), wxT( "user" ) ) );
    wxFile lock( path + wxT( ".lock" ), wxFile::write_excl );
    BOOST_REQUIRE( lock.IsOpened() );
    BOOST_CHECK(
            !store.DeleteMemory( wxString::FromUTF8( store.Memories( wxT( "A" ) )[0]["id"].get<std::string>() ) ) );
    lock.Close();
    wxRemoveFile( path + wxT( ".lock" ) );
    BOOST_CHECK( !store.PutMemory( wxT( "A" ), wxT( "invalid" ), wxT( "abc" ), wxT( "user" ) ) );
    BOOST_REQUIRE( store.Load() );
    BOOST_CHECK_EQUAL( store.Memories( wxT( "A" ) ).size(), 1 );
}

BOOST_AUTO_TEST_CASE( ConversationRetentionAndToolSanitization )
{
    AI_MEMORY_STORE store( path );
    json            messages = json::array();
    for( int i = 0; i < 50; ++i )
    {
        messages.push_back( { { "role", "user" }, { "content", std::to_string( i ) } } );
        messages.push_back( { { "role", "assistant" }, { "content", "answer" } } );
    }
    messages.push_back( { { "role", "tool" }, { "content", "private trace" } } );
    BOOST_REQUIRE( store.SaveConversation( wxT( "sch:A" ), messages ) );
    AI_MEMORY_STORE reader( path );
    BOOST_REQUIRE( reader.Load() );
    auto saved = reader.Conversation( wxT( "sch:A" ) );
    BOOST_CHECK_EQUAL( saved.size(), 80 );
    BOOST_CHECK( saved.front()["role"] == "user" );
    BOOST_CHECK( reader.Conversation( wxT( "pcb:A" ) ).empty() );
    BOOST_REQUIRE( store.SaveConversation( wxT( "sch:A" ), json::array() ) );
    BOOST_CHECK( store.Conversation( wxT( "sch:A" ) ).empty() );
}

BOOST_AUTO_TEST_CASE( FeedbackRequiresAnExplicitLesson )
{
    AI_MEMORY_STORE store( path );
    wxString        id = store.RecordTask( wxT( "A" ), wxT( "检查电源" ), wxT( "模型可能错误的回答" ), json::array() );
    BOOST_REQUIRE( !id.IsEmpty() );
    BOOST_REQUIRE( store.Feedback( id, wxT( "useful" ), wxEmptyString, false ) );
    BOOST_CHECK( store.Memories( wxT( "A" ) ).empty() );
    BOOST_CHECK( !store.Feedback( id, wxT( "useful" ), wxEmptyString, true ) );
    BOOST_REQUIRE( store.Feedback( id, wxT( "incorrect" ), wxT( "实际输入为 48V，需要重算耐压" ), true ) );
    BOOST_CHECK_EQUAL( store.Memories( wxT( "A" ) ).size(), 1 );
    BOOST_CHECK( store.Memories( wxT( "A" ) )[0]["source"] == "user_feedback:incorrect" );
    BOOST_CHECK( store.Tasks( wxT( "B" ) ).empty() );
}

BOOST_AUTO_TEST_CASE( OversizedChineseConversationKeepsValidUTF8 )
{
    AI_MEMORY_STORE store( path );
    wxString        text;
    for( int i = 0; i < 25000; ++i )
        text += wxT( "中文" );
    json messages = { { { "role", "user" }, { "content", text.utf8_string() } },
                      { { "role", "assistant" }, { "content", text.utf8_string() } } };
    BOOST_REQUIRE( store.SaveConversation( wxT( "sch:A" ), messages ) );
    AI_MEMORY_STORE reader( path );
    BOOST_REQUIRE( reader.Load() );
    BOOST_CHECK_EQUAL( reader.Conversation( wxT( "sch:A" ) ).size(), 2 );
    BOOST_CHECK( reader.Conversation( wxT( "sch:A" ) ).dump().size() <= 128000 );
}

BOOST_AUTO_TEST_CASE( UnsavedProjectFeedbackCannotCreatePersonalExperience )
{
    AI_MEMORY_STORE store( path );
    wxString        id = store.RecordTask( wxEmptyString, wxT( "检查电源" ), wxT( "回答" ), json::array() );
    BOOST_REQUIRE( !id.IsEmpty() );
    BOOST_REQUIRE( store.Feedback( id, wxT( "useful" ), wxT( "本次反馈" ), false ) );
    BOOST_CHECK( !store.Feedback( id, wxT( "incorrect" ), wxT( "仅适用于本项目的经验" ), true ) );
    BOOST_REQUIRE( store.Load() );
    BOOST_CHECK( store.Memories( wxEmptyString ).empty() );
    BOOST_CHECK( store.Tasks( wxEmptyString )[0]["outcome"] == "useful" );
    BOOST_CHECK( store.Tasks( wxEmptyString )[0]["lesson"] == wxString( wxT( "本次反馈" ) ).utf8_string() );
}

BOOST_AUTO_TEST_CASE( TaskByteBudgetEvictsOldestAndAllowsFurtherWrites )
{
    json data = {
        { "version", 1 }, { "memories", json::array() }, { "sessions", json::object() }, { "tasks", json::array() }
    };
    for( int i = 0; i < 80; ++i )
        data["tasks"].push_back( { { "id", std::to_string( i ) },
                                   { "project", "A" },
                                   { "question", "query" },
                                   { "answer", std::string( 100000, 'x' ) },
                                   { "trace", json::array() },
                                   { "outcome", "unverified" },
                                   { "lesson", "" } } );
    wxFile      file( path, wxFile::write );
    std::string serialized = data.dump( 2 );
    BOOST_REQUIRE( file.Write( serialized.data(), serialized.size() ) );
    file.Close();

    AI_MEMORY_STORE store( path );
    wxString        id = store.RecordTask( wxT( "A" ), wxT( "最新任务" ), wxT( "回答" ), json::array() );
    BOOST_REQUIRE( !id.IsEmpty() );
    BOOST_REQUIRE( store.Load() );
    auto tasks = store.Tasks( wxT( "A" ) );
    BOOST_REQUIRE( !tasks.empty() );
    BOOST_CHECK( tasks.size() < 81 );
    BOOST_CHECK( tasks.dump( 2 ).size() <= 6 * 1024 * 1024 );
    BOOST_CHECK( tasks.front()["id"] != "0" );
    BOOST_CHECK( tasks.back()["id"] == id.utf8_string() );
    BOOST_REQUIRE( !store.RecordTask( wxT( "A" ), wxT( "后续任务" ), wxT( "回答" ), json::array() ).IsEmpty() );
    BOOST_REQUIRE( store.PutMemory( wxT( "A" ), wxT( "constraint" ), wxT( "24V" ), wxT( "user" ) ) );
    BOOST_REQUIRE( store.Load() );
    BOOST_CHECK_EQUAL( store.Memories( wxT( "A" ) ).size(), 1 );
}
BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE( AIConversationLearning, MEMORY_FIXTURE )

BOOST_AUTO_TEST_CASE( EmptyDraftIsReusedAcrossClicksAndReloads )
{
    AI_MEMORY_STORE a( path ), b( path );
    wxString id = a.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) );
    BOOST_REQUIRE( !id.IsEmpty() );
    for( int i = 0; i < 20; ++i )
        BOOST_CHECK( b.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) ) == id );
    BOOST_REQUIRE( a.Load() );
    BOOST_CHECK( a.Conversations( wxT( "A" ), wxT( "schematic" ) ).empty() );
    BOOST_CHECK( a.ActiveConversation( wxT( "sch:A" ) ) == id );
    BOOST_REQUIRE( a.AppendTurn( id, wxT( "新对话" ), wxT( "有内容的回答" ) ) );
    wxString fresh = b.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) );
    BOOST_REQUIRE( !fresh.IsEmpty() );
    BOOST_CHECK( fresh != id );
    BOOST_REQUIRE( a.Load() );
    BOOST_CHECK_EQUAL( a.Conversations( wxT( "A" ), wxT( "schematic" ) ).size(), 1 );
    BOOST_CHECK_EQUAL( a.FindConversation( id )["messages"].size(), 2 );
    BOOST_CHECK( a.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) ) == fresh );
    BOOST_CHECK( a.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:other" ) ) != fresh );
    BOOST_CHECK( a.NewConversation( wxT( "B" ), wxT( "schematic" ), wxT( "sch:B" ) ) != fresh );
    BOOST_CHECK( a.NewConversation( wxT( "A" ), wxT( "pcb" ), wxT( "pcb:A" ) ) != fresh );
}

BOOST_AUTO_TEST_CASE( OlderEmptyDuplicatesArePrunedWithoutLosingSourcesOrOtherDesigns )
{
    AI_MEMORY_STORE store( path );
    wxString current = store.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) );
    wxString other = store.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:other" ) );
    json data;
    {
        wxFile file( path );
        wxString text;
        BOOST_REQUIRE( file.ReadAll( &text, wxConvUTF8 ) );
        data = json::parse( text.utf8_string() );
    }
    for( auto& c : data["conversations"] )
        c.erase( "draft_channel" ); // Simulate records written by the older version.
    json empty = data["conversations"][0];
    for( const char* id : { "duplicate-1", "duplicate-2", "learning-source", "named-empty" } )
    {
        empty["id"] = id;
        empty["manual_title"] = std::string( id ) == "named-empty";
        data["conversations"].push_back( empty );
    }
    data["learning_notes"].push_back( { { "id", "note" }, { "title", "知识" }, { "body", "来源" },
            { "project", "A" }, { "editor", "schematic" }, { "conversation", "learning-source" },
            { "created", "now" }, { "updated", "now" }, { "locations", json::array() } } );
    {
        wxFile file( path, wxFile::write );
        std::string text = data.dump();
        BOOST_REQUIRE( file.Write( text.data(), text.size() ) );
    }
    BOOST_CHECK( store.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) ) == current );
    BOOST_CHECK( store.FindConversation( wxT( "duplicate-1" ) ).is_null() );
    BOOST_CHECK( store.FindConversation( wxT( "duplicate-2" ) ).is_null() );
    BOOST_CHECK( !store.FindConversation( other ).is_null() );
    BOOST_CHECK( !store.FindConversation( wxT( "learning-source" ) ).is_null() );
    BOOST_CHECK( !store.FindConversation( wxT( "named-empty" ) ).is_null() );
    BOOST_CHECK_EQUAL( store.LearningNotes().size(), 1 );
    BOOST_CHECK( store.Conversations( wxT( "A" ), wxT( "schematic" ) ).empty() );
}

BOOST_AUTO_TEST_CASE( LegacyChatsMigrateOnceAndRemainSeparateFromNewChats )
{
    json old = { { "version", 1 }, { "memories", json::array() }, { "tasks", json::array() },
                 { "sessions", { { "schematic:A", { { { "role", "user" }, { "content", "解释 R1" } },
                                                    { { "role", "assistant" }, { "content", "偏置电阻" } } } },
                                 { "pcb:A", json::array() } } } };
    wxFile file( path, wxFile::write );
    std::string raw = old.dump();
    BOOST_REQUIRE( file.Write( raw.data(), raw.size() ) );
    file.Close();
    AI_MEMORY_STORE store( path );
    BOOST_REQUIRE( store.Load() );
    wxString legacy = store.ActiveConversation( wxT( "schematic:A" ) );
    BOOST_CHECK_EQUAL( store.Conversations( wxT( "A" ), wxT( "schematic" ) ).size(), 1 );
    BOOST_CHECK( store.Conversations( wxT( "A" ), wxT( "pcb" ) ).empty() );
    wxString fresh = store.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "schematic:A" ) );
    BOOST_REQUIRE( !fresh.IsEmpty() );
    BOOST_CHECK( fresh != legacy );
    BOOST_REQUIRE( store.AppendTurn( fresh, wxT( "MOS 驱动" ), wxT( "栅极电荷" ) ) );
    BOOST_REQUIRE( store.Load() );
    BOOST_CHECK_EQUAL( store.FindConversation( legacy )["messages"].size(), 2 );
    BOOST_CHECK_EQUAL( store.FindConversation( fresh )["messages"].size(), 2 );
    BOOST_CHECK( store.ActiveConversation( wxT( "schematic:A" ) ) == fresh );
    BOOST_REQUIRE( store.DeleteConversation( legacy ) );
    BOOST_REQUIRE( store.Load() );
    BOOST_CHECK( store.FindConversation( legacy ).is_null() );
    BOOST_CHECK_EQUAL( store.Conversations( wxT( "A" ), wxT( "schematic" ) ).size(), 1 );
}

BOOST_AUTO_TEST_CASE( FullHistorySurvivesConcurrentAppendsAndManualTitlesWin )
{
    AI_MEMORY_STORE a( path ), b( path );
    wxString id = a.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) );
    BOOST_REQUIRE( b.Load() );
    for( int i = 0; i < 45; ++i )
        BOOST_REQUIRE( a.AppendTurn( id, wxString::Format( wxT( "问题%d" ), i ), wxT( "回答" ) ) );
    BOOST_REQUIRE( b.AppendTurn( id, wxT( "另一个窗口" ), wxT( "补充" ) ) );
    BOOST_REQUIRE( a.Load() );
    BOOST_CHECK_EQUAL( a.FindConversation( id )["messages"].size(), 92 );
    BOOST_CHECK( a.FindConversation( id )["messages"].front()["content"]
                 == wxString( wxT( "问题0" ) ).utf8_string() );
    BOOST_REQUIRE( a.RenameConversation( id, wxT( "自动电路主题" ), true ) );
    BOOST_REQUIRE( b.RenameConversation( id, wxT( "我命名的主题" ) ) );
    BOOST_REQUIRE( a.RenameConversation( id, wxT( "迟到的自动主题" ), true ) );
    BOOST_CHECK( a.FindConversation( id )["title"] == wxString( wxT( "我命名的主题" ) ).utf8_string() );
    BOOST_CHECK( a.Conversations( wxT( "B" ), wxT( "schematic" ) ).empty() );
    BOOST_REQUIRE( b.DeleteConversation( id ) );
    BOOST_CHECK( !a.AppendTurn( id, wxT( "不应复活" ), wxT( "回答" ) ) );
    BOOST_CHECK( !a.ActivateConversation( wxT( "sch:A" ), id ) );
}

BOOST_AUTO_TEST_CASE( LearningSummaryCannotInventCircuitAssociations )
{
    json draft = { { "title", "old" }, { "body", "old" },
                   { "locations", { { { "uuid", "real-uuid" }, { "reference", "R1" } } } },
                   { "project", "A" }, { "conversation", "source" } };
    auto summarized = AI_MEMORY_STORE::ApplyLearningSummary(
            wxT( "```json\n{\"title\":\"偏置原理\",\"body\":\"条件与计算\",\"locations\":[0,0]}\n```" ), draft );
    BOOST_CHECK_EQUAL( summarized["locations"].size(), 1 );
    BOOST_CHECK( summarized["locations"][0]["uuid"] == "real-uuid" );
    BOOST_CHECK( summarized["conversation"] == "source" );
    for( const auto& invalid : { wxT( "[1]" ), wxT( "[-1]" ), wxT( "[\"R99\"]" ), wxT( "[0.5]" ) } )
        BOOST_CHECK_THROW( AI_MEMORY_STORE::ApplyLearningSummary(
                wxString( wxT( "{\"title\":\"t\",\"body\":\"b\",\"locations\":" ) )
                        + invalid + wxT( "}" ), draft ), std::exception );
    BOOST_CHECK_THROW( AI_MEMORY_STORE::ApplyLearningSummary( wxT( "not JSON" ), draft ), std::exception );
    BOOST_CHECK_EQUAL( AI_MEMORY_STORE::ApplyLearningSummary(
            wxT( "{\"title\":\"t\",\"body\":\"b\",\"locations\":[]}" ), draft )["locations"].size(), 0 );
}

BOOST_AUTO_TEST_CASE( LearningNotesKeepSourceAndCircuitAfterChatDeletion )
{
    AI_MEMORY_STORE a( path ), b( path );
    wxString chat = a.NewConversation( wxT( "A" ), wxT( "schematic" ), wxT( "sch:A" ) );
    json location = { { "project", "A" }, { "file", "power.kicad_sch" }, { "sheet", "功率页" },
                      { "sheet_path", "/sheet-uuid/" }, { "uuid", "symbol-uuid" },
                      { "reference", "R1" }, { "net", "GATE" } };
    json note = { { "title", "栅极电阻" }, { "body", "栅极电阻影响开关速度" }, { "project", "A" },
                  { "editor", "schematic" }, { "conversation", chat.utf8_string() },
                  { "source_excerpt", "R1 用在本次驱动电路" }, { "locations", { location } } };
    wxString id = a.PutLearningNote( note );
    BOOST_REQUIRE( !id.IsEmpty() );
    BOOST_REQUIRE( b.Load() );
    BOOST_CHECK( b.LearningContext( wxT( "A" ), wxT( "R1 栅极电阻" ), 4000 ).Contains( wxT( "GATE" ) ) );
    BOOST_CHECK( b.LearningContext( wxT( "B" ), wxT( "栅极电阻" ), 4000 )
                 .Contains( _( "（其他项目，仅供知识参考）" ) ) );
    BOOST_CHECK( b.LearningContext( wxT( "A" ), wxT( "差分阻抗" ), 4000 ).IsEmpty() );
    BOOST_REQUIRE( a.DeleteConversation( chat ) );
    BOOST_REQUIRE( b.Load() );
    BOOST_CHECK( b.LearningNotes()[0]["source_excerpt"] == note["source_excerpt"] );
    BOOST_CHECK( b.LearningNotes()[0]["locations"][0]["uuid"] == "symbol-uuid" );
    note["id"] = id.utf8_string();
    note["body"] = "updated";
    BOOST_REQUIRE( b.PutLearningNote( note ) == id );
    BOOST_REQUIRE( a.DeleteLearningNote( id ) );
    BOOST_CHECK( b.PutLearningNote( note ).IsEmpty() );
    note.erase( "id" );
    note["locations"][0]["project"] = "B";
    BOOST_CHECK( a.PutLearningNote( note ).IsEmpty() );
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE( AIAgentProtocol )

BOOST_AUTO_TEST_CASE( OpenAIAndAnthropicToolRoundTrip )
{
    json calls = { toolCall( "a" ), toolCall( "b" ) };
    json response = { { "choices",
                        { { { "finish_reason", "tool_calls" },
                            { "message", { { "content", nullptr }, { "tool_calls", calls } } } } } } };
    json reply = ai_agent::ParseReply( response, false );
    BOOST_CHECK_EQUAL( reply["tool_calls"].size(), 2 );
    json history = { { { "role", "system" }, { "content", "system" } },
                     { { "role", "user" }, { "content", "question" } },
                     reply,
                     { { "role", "tool" }, { "tool_call_id", "a" }, { "content", "one" } },
                     { { "role", "tool" }, { "tool_call_id", "b" }, { "content", "two" } } };
    json tools = {
        { { "type", "function" },
          { "function",
            { { "name", "component" }, { "description", "query" }, { "parameters", { { "type", "object" } } } } } }
    };
    auto openai = ai_agent::BuildRequest( "model", false, history, tools );
    BOOST_CHECK( openai["messages"] == history );
    auto ant = ai_agent::BuildRequest( "model", true, history, tools );
    BOOST_CHECK( ant["system"] == "system" );
    BOOST_CHECK_EQUAL( ant["messages"].size(), 3 );
    BOOST_CHECK_EQUAL( ant["messages"].back()["content"].size(), 2 );
    BOOST_CHECK( ant["messages"].back()["content"][0]["tool_use_id"] == "a" );
    BOOST_CHECK( ant["tools"][0]["input_schema"]["type"] == "object" );
    json antReply = {
        { "stop_reason", "tool_use" },
        { "content",
          { { { "type", "text" }, { "text", "querying" } },
            { { "type", "tool_use" }, { "id", "a" }, { "name", "component" }, { "input", { { "ref", "U1" } } } } } }
    };
    BOOST_CHECK( ai_agent::ParseReply( antReply, true )["tool_calls"][0] == toolCall( "a" ) );
}

BOOST_AUTO_TEST_CASE( TruncatedMalformedAndDuplicateCallsAreRejected )
{
    json response = { { "choices",
                        { { { "finish_reason", "length" },
                            { "message", { { "content", "partial" }, { "tool_calls", { toolCall( "a" ) } } } } } } } };
    BOOST_CHECK_THROW( ai_agent::ParseReply( response, false ), std::exception );
    response["choices"][0]["finish_reason"] = "tool_calls";
    response["choices"][0]["message"]["tool_calls"].push_back( toolCall( "a" ) );
    BOOST_CHECK_THROW( ai_agent::ParseReply( response, false ), std::exception );
    response["choices"][0]["message"]["tool_calls"] = { toolCall( "a" ) };
    response["choices"][0]["message"]["tool_calls"][0]["function"]["arguments"] = "[]";
    BOOST_CHECK_THROW( ai_agent::ParseReply( response, false ), std::exception );
}

BOOST_AUTO_TEST_CASE( AnswerRequestDisablesToolsAndPreservesCollectedEvidence )
{
    json history = { { { "role", "system" }, { "content", "Answer using the evidence." } },
                     { { "role", "user" }, { "content", "Check U1." } },
                     { { "role", "assistant" }, { "content", "" },
                       { "tool_calls", { toolCall( "a" ) } } },
                     { { "role", "tool" }, { "tool_call_id", "a" },
                       { "content", "U1 supply is VCC_5V." } } };
    json tools = { { { "type", "function" },
                     { "function", { { "name", "component" }, { "description", "query" },
                                     { "parameters", { { "type", "object" } } } } } } };
    auto openai = ai_agent::BuildRequest( "model", false, history, tools, false );
    BOOST_CHECK( openai["tool_choice"] == "none" );
    BOOST_CHECK( openai["messages"] == history );
    BOOST_CHECK( openai["tools"] == tools );
    auto anthropic = ai_agent::BuildRequest( "model", true, history, tools, false );
    BOOST_CHECK( anthropic["tool_choice"]["type"] == "none" );
    BOOST_CHECK( anthropic["messages"].back()["content"][0]["tool_use_id"] == "a" );
    BOOST_CHECK( anthropic["messages"].back()["content"][0]["content"] == "U1 supply is VCC_5V." );
    BOOST_CHECK( !ai_agent::BuildRequest( "model", false, history, tools ).contains( "tool_choice" ) );
    BOOST_CHECK( !ai_agent::BuildRequest( "model", true, history, tools ).contains( "tool_choice" ) );
}

BOOST_AUTO_TEST_CASE( RepeatedQueriesStopOnlyWhenTheirFreshResultsAreUnchanged )
{
    ai_agent::TOOL_EVIDENCE evidence;
    json first = toolCall( "a" );
    first["function"]["arguments"] = R"({"ref":"U1","pin":3})";
    BOOST_CHECK( evidence.Record( first, "VCC_5V" ) );
    json repeated = toolCall( "different-call-id" );
    repeated["function"]["arguments"] = R"({ "pin": 3, "ref": "U1" })";
    BOOST_CHECK( !evidence.Record( repeated, "VCC_5V" ) );
    BOOST_CHECK( evidence.Record( repeated, "VCC_3V3" ) );
    repeated["function"]["arguments"] = R"({"pin":4,"ref":"U1"})";
    BOOST_CHECK( evidence.Record( repeated, "VCC_3V3" ) );
    evidence.Clear();
    BOOST_CHECK( evidence.Record( first, "VCC_5V" ) );
}

BOOST_AUTO_TEST_CASE( ExcessiveCallsAndEmptyRepliesAreRejected )
{
    json calls = json::array();
    for( int i = 0; i < 7; ++i )
        calls.push_back( toolCall( std::to_string( i ) ) );
    json response = {
        { "choices",
          { { { "finish_reason", "tool_calls" }, { "message", { { "content", "" }, { "tool_calls", calls } } } } } }
    };
    BOOST_CHECK_THROW( ai_agent::ParseReply( response, false ), std::exception );
    response["choices"][0]["message"]["tool_calls"] = json::array();
    BOOST_CHECK_THROW( ai_agent::ParseReply( response, false ), std::exception );
}

BOOST_AUTO_TEST_CASE( TrimKeepsCurrentToolSequenceTogether )
{
    json history = { { { "role", "system" }, { "content", "system" } },
                     { { "role", "user" }, { "content", std::string( 2000, 'x' ) } },
                     { { "role", "assistant" }, { "content", "old answer" } },
                     { { "role", "user" }, { "content", "new task" } },
                     { { "role", "assistant" }, { "content", "" }, { "tool_calls", { toolCall( "a" ) } } },
                     { { "role", "tool" }, { "tool_call_id", "a" }, { "content", "result" } } };
    ai_agent::TrimHistory( history, 10 );
    BOOST_CHECK_EQUAL( history.size(), 4 );
    BOOST_CHECK( history[1]["content"] == "new task" );
    BOOST_CHECK( history[2]["tool_calls"][0]["id"] == history[3]["tool_call_id"] );
}
BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE( AIToolExecution, MEMORY_FIXTURE )
BOOST_AUTO_TEST_CASE( ReadOnlyAndSchemaValidationCannotInvokeAMutation )
{
    AI_TOOL_EXECUTOR executor;
    int              changes = 0;
    int              reads = 0;
    wxString         schema = wxT(
            R"({"type":"object","properties":{"ref":{"type":"string"}},"required":["ref"],"additionalProperties":false})" );
    executor.addTool( { wxT( "read" ), wxT( "read" ), schema, [&]( const wxString& )
                        {
                            ++reads;
                            return wxT( "ok" );
                        } } );
    executor.addTool( { wxT( "write" ), wxT( "write" ), schema,
                        [&]( const wxString& )
                        {
                            ++changes;
                            return wxT( "ok" );
                        },
                        true,
                        []( const wxString& )
                        {
                            return wxT( "preview" );
                        } } );
    BOOST_CHECK_EQUAL( executor.definitions( false ).size(), 1 );
    BOOST_CHECK_EQUAL( executor.definitions( true ).size(), 2 );
    BOOST_CHECK( executor.execute( wxT( "write" ), wxT( "{\"ref\":\"U1\"}" ) ).Contains( wxT( "error" ) ) );
    BOOST_CHECK( executor.execute( wxT( "read" ), wxT( "{}" ) ).Contains( wxT( "error" ) ) );
    BOOST_CHECK( executor.execute( wxT( "read" ), wxT( "{\"ref\":3}" ) ).Contains( wxT( "error" ) ) );
    BOOST_CHECK( executor.execute( wxT( "read" ), wxT( "{\"ref\":\"U1\",\"extra\":1}" ) ).Contains( wxT( "error" ) ) );
    BOOST_CHECK( executor.execute( wxT( "read" ), wxT( "{\"ref\":\"U1\"}" ) ) == wxT( "ok" ) );
    BOOST_CHECK( executor.executeApproved( wxT( "read" ), wxT( "{\"ref\":\"U1\"}" ), nullptr, false,
                                           []()
                                           {
                                               return false;
                                           } )
                         .Contains( wxT( "error" ) ) );
    BOOST_CHECK_EQUAL( changes, 0 );
    BOOST_CHECK_EQUAL( reads, 1 );
}
BOOST_AUTO_TEST_SUITE_END()
