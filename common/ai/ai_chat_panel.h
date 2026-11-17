/* KiCad AI - 现代化聊天面板 (侧边栏风格) */
#pragma once
#include "ai_api_client.h"
#include "ai_settings.h"
#include "ai_tool_executor.h"
#include "ai_input_composer.h"
#include "ai_memory.h"
#include "ai_agent_protocol.h"
#include <memory>
#include <set>
#include <mutex>
#include <thread>
#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class wxButton;
class wxChoice;
class wxTextCtrl;
class wxRichTextCtrl;
class wxStaticText;
class wxSimplebook;
struct AI_AGENT_MAILBOX;

wxDECLARE_EVENT( AI_CHAT_DONE, wxThreadEvent );

// ===== 现代聊天面板 =====
class AI_CHAT_PANEL : public wxPanel
{
public:
    AI_CHAT_PANEL( wxWindow* aParent, AI_TOOL_EXECUTOR* aTools=nullptr );
    ~AI_CHAT_PANEL();

    void setSettings( const AI_SETTINGS& s );
    const AI_SETTINGS& getSettings() const { return m_settings; }

    /// Call when the owning dialog has its own AI_KNOWLEDGE_BASE, so the
    /// Settings dialog shows the knowledge-base persistence checkbox.
    void setHasKnowledgeBase( bool aHas ) { m_hasKnowledgeBase = aHas; }
    void setContextFn( std::function<wxString(const wxString&)> aFn ) { m_getCtx=aFn; }
    /** Resolve project identity before every turn; prevents cross-project conversation leakage. */
    void setProjectFn( std::function<wxString()> aFn, const wxString& aEditor,
                       std::function<wxString()> aDesignIdentity = {} );
    void setTitle( const wxString& t );
    /** Resolve learning-note associations from actual design objects on the UI thread. */
    void setLearningLocationFns( std::function<nlohmann::json( const wxString& )> aResolve,
                                std::function<bool( const nlohmann::json& )> aLocate )
    { m_getLearningLocations = std::move( aResolve ); m_locateLearning = std::move( aLocate ); }
    void appendMsg( const wxString& aRole, const wxString& aMsg );
    void showWelcome();

    /// Clear all: display, LLM history, context, images, streaming buffer
    void clearAll();

    /// Must be called before the panel is destroyed (e.g. from the owning
    /// dialog's close handler) to stop any in-flight streaming worker.
    void onBeforeDestroy();

    /// Hide the built-in header bar (when parent provides its own toolbar)
    void hideHeader();

    /// Update the status label text (e.g. "128 元件 | 45 网络")
    void showStatus( const wxString& aText );

    /// Preprocess user input before sending to LLM.
    /// Return true if handled locally (message already appended via appendMsg).
    std::function<bool(const wxString&)> onPreProcess;

    // Actions
    std::function<void()> onSettings, onClear, onUpload;

private:
    void onSend();
    void onInterrupt();
    void onModelChange( int aIndex, const wxString& aName );
    void onTimer(wxTimerEvent&), onDone(wxThreadEvent&);
    void onSettingsBtn(wxCommandEvent&);
    void onClearBtn(wxCommandEvent&);
    void onTemplateBtn(wxCommandEvent&);

    /// Discard the active mailbox, stop the timer, and detach the network worker safely.
    /// Shared by the destructor, clearAll(), and onInterrupt().
    void stopStreaming();

    void sendToLlm( const wxString& aInput, const std::vector<wxString>& aImages={} );
    wxString buildPrompt( const wxString& aInput ) const;
    void setThinking( bool b );
    void addBubble( const wxString& aRole, const wxString& aMsg,
                    const std::vector<wxBitmap>& aImages={} );
    void initUI();
    void     syncProject();
    bool     isCurrentDesign() const;
    bool     handleMemoryInput( const wxString& aInput );
    void     saveTurn( const wxString& aAnswer );
    void     startAgent();
    void     requestAgentStep( bool aSummarize = false );
    void     processAgentReply();
    void     finishAgent( const wxString& aAnswer );
    void     restoreConversation( const wxString& aId );
    void     showHistory();
    void     showLearningLibrary();
    void     summarizeLearning( const wxString& aTopic = wxEmptyString );
    void     updateConversationTitle();
    void     startMetadataRequest( const wxString& aSystem, const wxString& aInput, bool aLearning );
    void     processMetadata();
    void     stopMetadata();
    bool     ensureConversation();

    // Props
    wxString m_title, m_sysCtx;
    AI_SETTINGS m_settings; AI_API_CLIENT m_llm;
    AI_TOOL_EXECUTOR* m_tools;
    std::function<wxString(const wxString&)> m_getCtx;
    bool m_busy;
    bool m_hasKnowledgeBase = false;
    AI_MEMORY_STORE                          m_memory;
    std::function<wxString()>                m_getProject;
    std::function<wxString()>                m_getDesignIdentity;
    wxString                                 m_designIdentity;
    wxString                                 m_project, m_editor, m_session;
    nlohmann::json                           m_conversation = nlohmann::json::array();
    nlohmann::json                           m_agentHistory = nlohmann::json::array();
    nlohmann::json                           m_trace = nlohmann::json::array();
    std::shared_ptr<AI_AGENT_MAILBOX>        m_agentMailbox;
    std::shared_ptr<AI_AGENT_MAILBOX>        m_chatMailbox;
    bool                                     m_agentRunning = false;
    bool                                     m_summarizing = false;
    ai_agent::TOOL_EVIDENCE                  m_toolEvidence;
    bool                                     m_processingLocalCommand = false;
    wxString                                 m_localReply;
    bool                                     m_allowChanges = false;
    std::set<wxString>                       m_declinedTools;
    int                                      m_agentSteps = 0;
    wxChoice*                                m_modeChoice = nullptr;
    wxString                                 m_conversationId;
    wxStaticText*                            m_topicLabel = nullptr;
    std::function<nlohmann::json( const wxString& )> m_getLearningLocations;
    std::function<bool( const nlohmann::json& )> m_locateLearning;
    wxTimer                                  m_metadataTimer;
    std::shared_ptr<AI_AGENT_MAILBOX>          m_metadataMailbox;
    bool                                     m_metadataLearning = false;
    wxString                                 m_metadataConversation, m_metadataProject, m_metadataIdentity;
    nlohmann::json                           m_learningDraft;

    // Streaming & Interrupt
    wxTimer m_timer; std::thread* m_worker;
    wxString m_partial, m_pending; std::mutex m_mutex;
    std::atomic<bool> m_interrupted{ false };

    // UI elements
    wxPanel* m_header;
    wxStaticText* m_titleLabel, *m_statusLabel;
    wxScrolledWindow* m_chatView;
    wxBoxSizer* m_chatSizer;
    AI_INPUT_COMPOSER* m_composer;  // 新输入组合区
    wxButton *m_settingsBtn, *m_clearBtn, *m_templateBtn;
};
