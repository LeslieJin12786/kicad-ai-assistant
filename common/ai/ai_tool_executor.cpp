/* KiCad AI - 工具执行器 (数据驱动，不依赖编辑器) */
#include "ai_tool_executor.h"
#include <nlohmann/json.hpp>
#include <nlohmann/json-schema.hpp>
#include <wx/msgdlg.h>
#include <wx/thread.h>

wxString AI_TOOL_EXECUTOR::toolListForPrompt() const
{
    wxString s;
    for( auto& t : m_tools )
        s += wxString::Format( wxT("## %s\n  %s\n  Params: %s\n\n"), t.name, t.description, t.paramsSchema );
    return s;
}

wxString AI_TOOL_EXECUTOR::execute( const wxString& aName, const wxString& aArgs ) const
{
    for( auto& t : m_tools )
        if( t.name == aName )
        {
            // Legacy entry points must not bypass approval.
            return executeApproved( aName, aArgs, nullptr, false );
        }
    return wxT("{\"error\":\"tool not found\"}");
}

nlohmann::json AI_TOOL_EXECUTOR::definitions( bool aAllowChanges ) const
{
    nlohmann::json result = nlohmann::json::array();
    for( const auto& t : m_tools )
        if( !t.requiresApproval || aAllowChanges )
            result.push_back( { { "type", "function" },
                                { "function",
                                  { { "name", t.name.utf8_string() },
                                    { "description", t.description.utf8_string() },
                                    { "parameters", nlohmann::json::parse( t.paramsSchema.utf8_string() ) } } } } );
    return result;
}

wxString AI_TOOL_EXECUTOR::executeApproved( const wxString& aName, const wxString& aArgs, wxWindow* aParent,
                                            bool aAllowChanges, const std::function<bool()>& aGuard ) const
{
    auto error = []( const std::string& text )
    {
        return wxString::FromUTF8( nlohmann::json( { { "error", text } } ).dump() );
    };
    if( !wxIsMainThread() )
        return error( "Editor tools must run on the main thread." );
    for( const auto& t : m_tools )
    {
        if( t.name != aName )
            continue;
        if( t.requiresApproval && ( !aAllowChanges || !aParent || !t.preview ) )
            return error( "This change is not allowed in read-only mode." );
        try
        {
            nlohmann::json                        args = nlohmann::json::parse( aArgs.utf8_string() );
            nlohmann::json_schema::json_validator validator;
            validator.set_root_schema( nlohmann::json::parse( t.paramsSchema.utf8_string() ) );
            validator.validate( args );
            if( aGuard && !aGuard() )
                return error( "Project changed or task cancelled." );
            if( t.requiresApproval )
            {
                wxString preview = t.preview( aArgs );
                if( preview.IsEmpty() )
                    return error( "No change preview available." );
                wxMessageDialog dlg( aParent, preview, _( "确认 AI 提议的修改" ),
                                     wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION );
                dlg.SetYesNoLabels( _( "应用修改" ), _( "取消" ) );
                if( dlg.ShowModal() != wxID_YES )
                    return error( "User declined the proposed change. Do not retry it." );
            }
            // Modal approval can dispatch editor events. Recheck project identity afterward.
            if( aGuard && !aGuard() )
                return error( "Project changed or task cancelled." );
            return t.execute( aArgs );
        }
        catch( const std::exception& e )
        {
            return error( e.what() );
        }
    }
    return error( "Unknown tool." );
}

void AI_TOOL_EXECUTOR::registerBuiltinTools( SCH_EDIT_FRAME* aSch, PCB_EDIT_FRAME* aPcb )
{
    // Stub: tools are registered by the sidebar panels which have access to editor APIs.
    // This method exists for the AI_CHAT_PANEL constructor to initialize correctly.
    (void)aSch; (void)aPcb;
}
