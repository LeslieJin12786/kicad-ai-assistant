/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <dialogs/dialog_schematic_history.h>

#include <bitmaps.h>
#include <eeschema_settings.h>
#include <kiway.h>
#include <gal/graphics_abstraction_layer.h>
#include <math/vector2wx.h>
#include <pgm_base.h>
#include <richio.h>
#include <sch_edit_frame.h>
#include <sch_io/kicad_sexpr/sch_io_kicad_sexpr_parser.h>
#include <sch_painter.h>
#include <sch_preview_panel.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_view.h>
#include <schematic.h>
#include <settings/settings_manager.h>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/listctrl.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/statbmp.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include <algorithm>
#include <stdexcept>

namespace
{
wxString versionLabel( const LOCAL_HISTORY_SNAPSHOT_INFO& aSnapshot )
{
    if( aSnapshot.summary.StartsWith( wxS( "SCH Restore" ) ) ) return _( "Restored version" );
    if( aSnapshot.summary == wxS( "Autosave" ) ) return _( "Automatic save" );
    if( aSnapshot.summary.StartsWith( wxS( "SCH Save before" ) ) ) return _( "Before restore" );
    if( aSnapshot.summary.StartsWith( wxS( "SCH Save" ) ) ) return _( "Saved version" );
    return _( "Schematic snapshot" );
}

wxString changeLabel( SCH_HISTORY_CHANGE_KIND aKind )
{
    switch( aKind )
    {
    case SCH_HISTORY_CHANGE_KIND::ADDED: return _( "Added" );
    case SCH_HISTORY_CHANGE_KIND::REMOVED: return _( "Removed" );
    case SCH_HISTORY_CHANGE_KIND::MODIFIED: return _( "Modified" );
    }
    return wxEmptyString;
}

wxColour mutedText()
{
    wxColour fg = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOWTEXT );
    wxColour bg = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOW );
    return wxColour( ( fg.Red() * 2 + bg.Red() ) / 3,
                     ( fg.Green() * 2 + bg.Green() ) / 3,
                     ( fg.Blue() * 2 + bg.Blue() ) / 3 );
}
}


DIALOG_SCHEMATIC_HISTORY::DIALOG_SCHEMATIC_HISTORY( SCH_EDIT_FRAME* aFrame ) :
        DIALOG_SHIM( aFrame, wxID_ANY, _( "Schematic Version History" ), wxDefaultPosition,
                     wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aFrame ),
        m_projectPath( aFrame->Prj().GetProjectPath() )
{
    for( SCH_SHEET* sheet : m_frame->Schematic().GetTopLevelSheets() )
    {
        wxFileName file( sheet->GetScreen()->GetFileName() );
        file.MakeRelativeTo( m_projectPath );
        wxString path = file.GetFullPath( wxPATH_UNIX );
        m_rootFiles.push_back( path );
    }

    std::vector<HISTORY_FILE_DATA> current;
    m_frame->Schematic().SaveToHistory( m_projectPath, current, true );

    for( const HISTORY_FILE_DATA& file : current )
    {
        wxString path = file.relativePath;
        path.Replace( wxS( "\\" ), wxS( "/" ) );
        m_currentFiles[path] = file.content;
    }

    m_snapshots = m_frame->Kiway().LocalHistory().GetSchematicSnapshots( m_projectPath );
    buildUi();

    for( size_t i = 0; i < m_snapshots.size(); ++i )
    {
        const auto& snapshot = m_snapshots[i];
        long row = m_versions->InsertItem( i, snapshot.date.Format( wxS( "%Y-%m-%d  %H:%M:%S" ) ) );
        m_versions->SetItem( row, 1, wxString::Format( wxS( "v%zu  " ), m_snapshots.size() - i )
                                     + versionLabel( snapshot ) );
    }

    if( !m_snapshots.empty() )
        m_versions->SetItemState( 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                                  wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED );
    else
    {
        m_versionTitle->SetLabel( _( "No saved versions yet" ) );
        m_summary->SetLabel( _( "Save your schematic to create its first version." ) );
    }

    finishDialogSettings();
}


DIALOG_SCHEMATIC_HISTORY::~DIALOG_SCHEMATIC_HISTORY()
{
    if( m_preview )
    {
        auto view = static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() );
        view->DetachTextVarTracker();
        view->Cleanup();
        static_cast<KIGFX::SCH_PAINTER*>( view->GetPainter() )->SetSchematic( nullptr );
    }

    if( m_previewSchematic ) m_previewSchematic->SetProject( nullptr );
}


void DIALOG_SCHEMATIC_HISTORY::buildUi()
{
    const int margin = FromDIP( 18 );
    const int gap = FromDIP( 10 );
    wxBoxSizer* outer = new wxBoxSizer( wxVERTICAL );
    wxBoxSizer* header = new wxBoxSizer( wxHORIZONTAL );
    header->Add( new wxStaticBitmap( this, wxID_ANY, KiBitmapBundle( BITMAPS::recent ) ),
                 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap );
    wxBoxSizer* heading = new wxBoxSizer( wxVERTICAL );
    auto title = new wxStaticText( this, wxID_ANY, _( "Schematic Version History" ) );
    title->SetFont( title->GetFont().Larger().Larger().Bold() );
    auto subtitle = new wxStaticText( this, wxID_ANY,
            _( "Saved versions, component changes, and read-only previews." ) );
    subtitle->SetForegroundColour( mutedText() );
    heading->Add( title, 0, wxBOTTOM, FromDIP( 5 ) );
    heading->Add( subtitle );
    header->Add( heading, 1 );
    outer->Add( header, 0, wxEXPAND | wxALL, margin );
    outer->Add( new wxStaticLine( this ), 0, wxEXPAND | wxLEFT | wxRIGHT, margin );

    auto split = new wxSplitterWindow( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxSP_LIVE_UPDATE | wxSP_3DSASH );
    split->SetMinimumPaneSize( FromDIP( 250 ) );
    split->SetSashGravity( 0.0 );
    auto left = new wxPanel( split );
    auto right = new wxPanel( split );
    wxBoxSizer* leftSizer = new wxBoxSizer( wxVERTICAL );
    auto versionsLabel = new wxStaticText( left, wxID_ANY, _( "Versions" ) );
    versionsLabel->SetFont( versionsLabel->GetFont().Bold() );
    leftSizer->Add( versionsLabel, 0, wxBOTTOM, gap );
    m_versions = new wxListCtrl( left, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                 wxLC_REPORT | wxLC_SINGLE_SEL | wxBORDER_SIMPLE );
    m_versions->AppendColumn( _( "Saved at" ), wxLIST_FORMAT_LEFT, FromDIP( 166 ) );
    m_versions->AppendColumn( _( "Version" ), wxLIST_FORMAT_LEFT, FromDIP( 115 ) );
    leftSizer->Add( m_versions, 1, wxEXPAND );
    auto hint = new wxStaticText( left, wxID_ANY,
                                 _( "Select a version to review its changes." ) );
    hint->SetForegroundColour( mutedText() );
    hint->Wrap( FromDIP( 280 ) );
    leftSizer->Add( hint, 0, wxTOP, gap );
    left->SetSizer( leftSizer );

    wxBoxSizer* rightSizer = new wxBoxSizer( wxVERTICAL );
    m_versionTitle = new wxStaticText( right, wxID_ANY, wxEmptyString );
    m_versionTitle->SetFont( m_versionTitle->GetFont().Larger().Bold() );
    m_versionDate = new wxStaticText( right, wxID_ANY, wxEmptyString );
    m_versionDate->SetForegroundColour( mutedText() );
    rightSizer->Add( m_versionTitle, 0, wxBOTTOM, FromDIP( 4 ) );
    rightSizer->Add( m_versionDate, 0, wxBOTTOM, gap );

    wxBoxSizer* compareBar = new wxBoxSizer( wxHORIZONTAL );
    compareBar->Add( new wxStaticText( right, wxID_ANY, _( "Compare with:" ) ),
                     0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap );
    m_compareChoice = new wxChoice( right, wxID_ANY );
    compareBar->Add( m_compareChoice, 1 );
    rightSizer->Add( compareBar, 0, wxEXPAND | wxBOTTOM, gap );
    m_summary = new wxStaticText( right, wxID_ANY, wxEmptyString );
    m_summary->SetFont( m_summary->GetFont().Bold() );
    rightSizer->Add( m_summary, 0, wxBOTTOM, gap );

    m_changeList = new wxListCtrl( right, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( -1, 140 ) ),
                                   wxLC_REPORT | wxLC_SINGLE_SEL | wxBORDER_SIMPLE );
    m_changeList->AppendColumn( _( "Change" ), wxLIST_FORMAT_LEFT, FromDIP( 75 ) );
    m_changeList->AppendColumn( _( "Item" ), wxLIST_FORMAT_LEFT, FromDIP( 145 ) );
    m_changeList->AppendColumn( _( "Sheet" ), wxLIST_FORMAT_LEFT, FromDIP( 150 ) );
    m_changeList->AppendColumn( _( "Details" ), wxLIST_FORMAT_LEFT, FromDIP( 300 ) );
    rightSizer->Add( m_changeList, 0, wxEXPAND | wxBOTTOM, FromDIP( 6 ) );
    m_details = new wxTextCtrl( right, wxID_ANY, wxEmptyString, wxDefaultPosition,
                               FromDIP( wxSize( -1, 48 ) ), wxTE_MULTILINE | wxTE_READONLY | wxBORDER_NONE );
    m_details->SetBackgroundColour( right->GetBackgroundColour() );
    rightSizer->Add( m_details, 0, wxEXPAND | wxBOTTOM, FromDIP( 5 ) );
    m_locate = new wxButton( right, wxID_ANY, _( "Locate in Current Schematic" ) );
    m_locate->Enable( false );
    rightSizer->Add( m_locate, 0, wxALIGN_RIGHT | wxBOTTOM, gap );

    wxBoxSizer* previewBar = new wxBoxSizer( wxHORIZONTAL );
    auto previewLabel = new wxStaticText( right, wxID_ANY, _( "Preview" ) );
    previewLabel->SetFont( previewLabel->GetFont().Bold() );
    previewBar->Add( previewLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap );
    m_previewChoice = new wxChoice( right, wxID_ANY );
    m_previewChoice->Append( _( "Selected version" ) );
    m_previewChoice->Append( _( "Comparison version" ) );
    m_previewChoice->Append( _( "Current schematic" ) );
    m_previewChoice->SetSelection( 0 );
    previewBar->Add( m_previewChoice, 0, wxRIGHT, gap );
    m_sheetChoice = new wxChoice( right, wxID_ANY );
    previewBar->Add( m_sheetChoice, 1, wxRIGHT, gap );
    auto fit = new wxButton( right, wxID_ANY, _( "Fit Sheet" ) );
    previewBar->Add( fit );
    rightSizer->Add( previewBar, 0, wxEXPAND | wxBOTTOM, FromDIP( 6 ) );

    EESCHEMA_SETTINGS* cfg = GetAppSettings<EESCHEMA_SETTINGS>( "eeschema" );
    m_galOptions.ReadConfig( *Pgm().GetCommonSettings(), cfg->m_Window, this );
    m_galOptions.m_forceDisplayCursor = false;
    m_preview = new SCH_PREVIEW_PANEL( right, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 600, 140 ) ),
                                       m_galOptions, EDA_DRAW_PANEL_GAL::GAL_TYPE_CAIRO );
    m_preview->SetStealsFocus( false );
    m_preview->ShowScrollbars( wxSHOW_SB_NEVER, wxSHOW_SB_NEVER );
    m_preview->GetGAL()->SetGridVisibility( false );
    m_preview->GetGAL()->SetAxesEnabled( false );
    auto render = m_preview->GetRenderSettings();
    render->LoadColors( ::GetColorSettings( cfg->m_ColorTheme ) );
    render->m_ShowHiddenFields = false;
    render->m_ShowHiddenPins = false;
    render->m_ShowPinNumbers = true;
    m_preview->GetGAL()->SetClearColor( render->GetBackgroundColor() );
    rightSizer->Add( m_preview, 1, wxEXPAND );
    m_previewStatus = new wxStaticText( right, wxID_ANY,
            _( "Read-only preview · Select a change to highlight it · Scroll to zoom" ) );
    m_previewStatus->SetForegroundColour( mutedText() );
    rightSizer->Add( m_previewStatus, 0, wxTOP, FromDIP( 6 ) );
    right->SetSizer( rightSizer );
    split->SplitVertically( left, right, FromDIP( 305 ) );
    outer->Add( split, 1, wxEXPAND | wxALL, margin );

    wxBoxSizer* footer = new wxBoxSizer( wxHORIZONTAL );
    auto restoreHint = new wxStaticText( this, wxID_ANY,
            _( "Restoring keeps your current version in history." ) );
    restoreHint->SetForegroundColour( mutedText() );
    footer->Add( restoreHint, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap );
    m_restore = new wxButton( this, wxID_ANY, _( "Restore This Version..." ) );
    m_restore->Enable( false );
    footer->Add( m_restore, 0, wxRIGHT, gap );
    footer->Add( new wxButton( this, wxID_CANCEL, _( "Close" ) ) );
    outer->Add( footer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, margin );
    SetSizer( outer );
    SetMinSize( FromDIP( wxSize( 1000, 680 ) ) );
    SetSize( FromDIP( wxSize( 1150, 780 ) ) );

    m_versions->Bind( wxEVT_LIST_ITEM_SELECTED,
            [this]( wxListEvent& event ) { selectVersion( event.GetIndex() ); } );
    m_changeList->Bind( wxEVT_LIST_ITEM_SELECTED,
            [this]( wxListEvent& event ) { if( !m_updating ) selectChange( event.GetIndex() ); } );
    m_compareChoice->Bind( wxEVT_CHOICE,
            [this]( wxCommandEvent& ) { if( !m_updating ) updateComparison(); } );
    m_previewChoice->Bind( wxEVT_CHOICE,
            [this]( wxCommandEvent& ) { updatePreview( false ); } );
    m_sheetChoice->Bind( wxEVT_CHOICE,
            [this]( wxCommandEvent& ) { updatePreview(); } );
    fit->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { fitPreview( false ); } );
    m_restore->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { EndModal( wxID_OK ); } );
    m_locate->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { EndModal( wxID_APPLY ); } );
}


const SCH_HISTORY_FILES& DIALOG_SCHEMATIC_HISTORY::snapshotFiles( const wxString& aHash )
{
    auto cached = m_cache.find( aHash );

    if( cached != m_cache.end() ) return cached->second;

    SCH_HISTORY_FILES files;

    if( !m_frame->Kiway().LocalHistory().ReadSchematicSnapshot( m_projectPath, aHash, files ) )
        throw std::runtime_error( "Could not read the saved schematic version" );

    files = SelectSchematicHistoryHierarchy( files, m_rootFiles );
    return m_cache.emplace( aHash, std::move( files ) ).first->second;
}


void DIALOG_SCHEMATIC_HISTORY::selectVersion( long aIndex )
{
    if( aIndex < 0 || aIndex >= static_cast<long>( m_snapshots.size() ) ) return;

    m_selectedVersion = aIndex;
    const auto& snapshot = m_snapshots[aIndex];
    m_versionTitle->SetLabel( wxString::Format( _( "Version %d · %s" ),
                                               static_cast<int>( m_snapshots.size() - aIndex ),
                                               versionLabel( snapshot ) ) );
    m_versionDate->SetLabel( snapshot.date.Format( wxS( "%Y-%m-%d  %H:%M:%S" ) ) );
    m_updating = true;
    m_compareChoice->Clear();
    m_compareChoice->Append( aIndex + 1 < static_cast<long>( m_snapshots.size() )
                                    ? _( "Previous version" ) : _( "Empty schematic (initial version)" ) );
    m_compareChoice->Append( _( "Current schematic (including unsaved changes)" ) );

    for( size_t i = 0; i < m_snapshots.size(); ++i )
        m_compareChoice->Append( wxString::Format( wxS( "v%zu  " ), m_snapshots.size() - i )
                                 + m_snapshots[i].date.Format( wxS( "%Y-%m-%d  %H:%M:%S" ) ) );

    m_compareChoice->SetSelection( 0 );
    m_previewChoice->SetSelection( 0 );
    m_updating = false;
    updateComparison();
}


void DIALOG_SCHEMATIC_HISTORY::updateComparison()
{
    if( m_selectedVersion == wxNOT_FOUND ) return;

    wxBusyCursor busy;
    m_updating = true;
    m_changeList->DeleteAllItems();
    m_details->Clear();
    m_changes.clear();
    m_selectedChange = wxNOT_FOUND;
    m_locate->Enable( false );
    m_restore->Enable( false );
    m_previewSource = -1;

    try
    {
        m_selectedFiles = snapshotFiles( GetSelectedHash() );
        int comparison = m_compareChoice->GetSelection();
        m_comparisonFiles.clear();

        if( comparison == 0 && m_selectedVersion + 1 < static_cast<long>( m_snapshots.size() ) )
            m_comparisonFiles = snapshotFiles( m_snapshots[m_selectedVersion + 1].hash );
        else if( comparison == 1 )
            m_comparisonFiles = m_currentFiles;
        else if( comparison >= 2 )
            m_comparisonFiles = snapshotFiles( m_snapshots[comparison - 2].hash );

        m_changes = CompareSchematicVersions( m_comparisonFiles, m_selectedFiles );
        int added = 0, removed = 0, modified = 0;

        for( size_t i = 0; i < m_changes.size(); ++i )
        {
            const auto& change = m_changes[i];
            long row = m_changeList->InsertItem( i, changeLabel( change.kind ) );
            m_changeList->SetItem( row, 1, change.item );
            m_changeList->SetItem( row, 2, change.file );
            m_changeList->SetItem( row, 3, change.details.BeforeFirst( '\n' ) );
            if( change.kind == SCH_HISTORY_CHANGE_KIND::ADDED ) ++added;
            if( change.kind == SCH_HISTORY_CHANGE_KIND::REMOVED ) ++removed;
            if( change.kind == SCH_HISTORY_CHANGE_KIND::MODIFIED ) ++modified;
        }

        m_summary->SetLabel( m_changes.empty() ? _( "No schematic object changes between these versions." )
                : wxString::Format( _( "%d added   ·   %d removed   ·   %d modified" ), added, removed, modified ) );
        m_restore->Enable( !CompareSchematicVersions( m_currentFiles, m_selectedFiles ).empty()
                            && !m_frame->Prj().IsReadOnly() );
    }
    catch( const std::exception& error )
    {
        m_selectedFiles.clear();
        m_comparisonFiles.clear();
        m_summary->SetLabel( _( "This version could not be compared." ) );
        m_details->ChangeValue( wxString::FromUTF8( error.what() ) );
    }

    m_updating = false;
    updatePreview();
    Layout();
}


void DIALOG_SCHEMATIC_HISTORY::selectChange( long aIndex )
{
    if( aIndex < 0 || aIndex >= static_cast<long>( m_changes.size() ) ) return;

    m_selectedChange = aIndex;
    const auto& change = m_changes[aIndex];
    m_details->ChangeValue( change.details );
    m_locate->Enable( !change.uuid.IsEmpty()
            && m_frame->Schematic().ResolveItem( KIID( change.uuid ), nullptr, true ) );

    int source = change.kind == SCH_HISTORY_CHANGE_KIND::REMOVED ? 1 : 0;
    m_previewChoice->SetSelection( source );

    // Select the changed sheet after switching versions (deleted sheets exist only on the old side).
    updatePreview( false );
    auto it = std::find( m_previewPaths.begin(), m_previewPaths.end(), change.file );

    if( it != m_previewPaths.end() )
        m_sheetChoice->SetSelection( static_cast<int>( std::distance( m_previewPaths.begin(), it ) ) );

    updatePreview( false );
    fitPreview( true );
}


void DIALOG_SCHEMATIC_HISTORY::buildPreviewModel( const SCH_HISTORY_FILES& aFiles )
{
    auto view = static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() );
    view->DetachTextVarTracker();
    view->Cleanup();
    static_cast<KIGFX::SCH_PAINTER*>( view->GetPainter() )->SetSchematic( nullptr );

    if( m_previewSchematic ) m_previewSchematic->SetProject( nullptr );
    m_previewSchematic.reset();

    if( !m_previewSettings )
    {
        m_previewSettings = std::make_unique<SETTINGS_MANAGER>();
        m_previewSettings->LoadProject( "" );
    }

    m_previewSchematic = std::make_unique<SCHEMATIC>( &m_previewSettings->Prj(), true );
    m_previewSettings->Prj().GetTextVars() = m_frame->Prj().GetTextVars();
    std::map<wxString, std::unique_ptr<SCH_SHEET>> sheets;

    for( const auto& [file, content] : aFiles )
    {
        auto sheet = std::make_unique<SCH_SHEET>( m_previewSchematic.get() );
        sheet->SetScreen( new SCH_SCREEN( m_previewSchematic.get() ) );
        sheet->GetScreen()->SetFileName( m_frame->Prj().AbsolutePath( file ) );
        sheet->SetFileName( file );
        STRING_LINE_READER reader( content, file );
        SCH_IO_KICAD_SEXPR_PARSER parser( &reader, nullptr, 0, sheet.get() );
        parser.ParseSchematic( sheet.get() );
        sheets.emplace( file, std::move( sheet ) );
    }

    for( const auto& [file, sheet] : sheets )
    {
        for( SCH_ITEM* item : sheet->GetScreen()->Items() )
        {
            auto childSheet = dynamic_cast<SCH_SHEET*>( item );
            if( !childSheet ) continue;
            wxFileName absolute( wxFileName( m_frame->Prj().AbsolutePath( file ) ).GetPathWithSep()
                                 + childSheet->GetFileName() );
            absolute.Normalize( wxPATH_NORM_DOTS );
            absolute.MakeRelativeTo( m_projectPath );
            auto child = sheets.find( absolute.GetFullPath( wxPATH_UNIX ) );

            if( child == sheets.end() ) throw std::runtime_error( "A saved child sheet could not be loaded" );

            childSheet->SetScreen( child->second->GetScreen() );
        }
    }

    std::vector<SCH_SHEET*> roots;
    for( const wxString& root : m_rootFiles )
    {
        auto it = sheets.find( root );
        if( it != sheets.end() ) roots.push_back( it->second.release() );
    }

    if( roots.empty() ) throw std::runtime_error( "This version has no root schematic" );

    m_previewSchematic->SetTopLevelSheets( roots );
    static_cast<KIGFX::SCH_PAINTER*>( view->GetPainter() )->SetSchematic( m_previewSchematic.get() );
}


void DIALOG_SCHEMATIC_HISTORY::updatePreview( bool aFit )
{
    int source = m_previewChoice->GetSelection();
    const SCH_HISTORY_FILES& files = source == 0 ? m_selectedFiles : source == 1 ? m_comparisonFiles : m_currentFiles;

    try
    {
        if( source != m_previewSource )
        {
            wxString previousSheet = m_sheetChoice->GetStringSelection();
            m_sheetChoice->Clear();
            m_previewPaths.clear();

            for( const auto& [path, content] : files )
            {
                m_previewPaths.push_back( path );
                m_sheetChoice->Append( path );
            }

            if( files.empty() )
            {
                auto view = static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() );
                view->DetachTextVarTracker();
                view->Cleanup();
                static_cast<KIGFX::SCH_PAINTER*>( view->GetPainter() )->SetSchematic( nullptr );
                if( m_previewSchematic ) m_previewSchematic->SetProject( nullptr );
                m_previewSchematic.reset();
                m_preview->ForceRefresh();
                m_previewStatus->SetLabel( _( "This side has no schematic to preview." ) );
                m_previewSource = source;
                return;
            }

            buildPreviewModel( files );
            if( !m_sheetChoice->SetStringSelection( previousSheet ) ) m_sheetChoice->SetSelection( 0 );
            m_previewSource = source;
        }

        if( !m_previewSchematic || m_sheetChoice->GetSelection() == wxNOT_FOUND ) return;
        const wxString& file = m_previewPaths[m_sheetChoice->GetSelection()];

        for( SCH_SHEET_PATH& path : m_previewSchematic->Hierarchy() )
        {
            wxFileName name( path.LastScreen()->GetFileName() );
            name.MakeRelativeTo( m_projectPath );

            if( name.GetFullPath( wxPATH_UNIX ) != file ) continue;

            m_previewSchematic->SetCurrentSheet( path );
            auto view = static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() );
            view->DetachTextVarTracker();
            view->Cleanup();
            view->DisplaySheet( path.LastScreen() );

            for( SCH_ITEM* item : path.LastScreen()->Items() )
            {
                bool highlighted = m_selectedChange != wxNOT_FOUND
                                   && item->m_Uuid.AsString() == m_changes[m_selectedChange].uuid;
                if( highlighted ) item->SetBrightened();
                else item->ClearBrightened();
                view->Update( item );
            }

            if( aFit ) fitPreview( false );
            m_preview->ForceRefresh();
            m_previewStatus->SetLabel( _( "Read-only preview · Select a change to highlight it · Scroll to zoom" ) );
            break;
        }
    }
    catch( const IO_ERROR& error )
    {
        m_restore->Enable( false );
        static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() )->Cleanup();
        m_preview->ForceRefresh();
        m_previewStatus->SetLabel( _( "Preview unavailable: " ) + error.What() );
    }
    catch( const std::exception& error )
    {
        m_restore->Enable( false );
        static_cast<KIGFX::SCH_VIEW*>( m_preview->GetView() )->Cleanup();
        m_preview->ForceRefresh();
        m_previewStatus->SetLabel( _( "Preview unavailable: " ) + wxString::FromUTF8( error.what() ) );
    }
}


void DIALOG_SCHEMATIC_HISTORY::fitPreview( bool aFocusChange )
{
    if( !m_previewSchematic || !m_previewSchematic->GetCurrentScreen() ) return;

    SCH_SCREEN* screen = m_previewSchematic->GetCurrentScreen();
    BOX2I bounds;
    bool haveBounds = false;

    for( SCH_ITEM* item : screen->Items() )
    {
        if( aFocusChange && ( m_selectedChange == wxNOT_FOUND
                             || item->m_Uuid.AsString() != m_changes[m_selectedChange].uuid ) ) continue;
        if( !haveBounds ) bounds = item->GetBoundingBox();
        else bounds.Merge( item->GetBoundingBox() );
        haveBounds = true;
    }

    if( !haveBounds )
    {
        if( aFocusChange ) { fitPreview( false ); return; }
        bounds = BOX2I( VECTOR2I( 0, 0 ), screen->GetPageSettings().GetSizeIU( schIUScale.IU_PER_MILS ) );
    }

    bounds.Inflate( schIUScale.MilsToIU( aFocusChange ? 200 : 500 ) );
    auto view = m_preview->GetView();
    view->SetScale( 1.0 );
    VECTOR2D size = view->ToWorld( ToVECTOR2D( m_preview->GetClientSize() ), false );
    double scale = std::min( std::abs( size.x / std::max<BOX2I::size_type>( 1, bounds.GetWidth() ) ),
                             std::abs( size.y / std::max<BOX2I::size_type>( 1, bounds.GetHeight() ) ) );
    view->SetScale( scale / 1.15 );
    view->SetCenter( bounds.Centre() );
    m_preview->ForceRefresh();
}


wxString DIALOG_SCHEMATIC_HISTORY::GetSelectedHash() const
{
    return m_selectedVersion == wxNOT_FOUND ? wxEmptyString : m_snapshots[m_selectedVersion].hash;
}

wxString DIALOG_SCHEMATIC_HISTORY::GetSelectedItemUuid() const
{
    return m_selectedChange == wxNOT_FOUND ? wxEmptyString : m_changes[m_selectedChange].uuid;
}

std::vector<wxString> DIALOG_SCHEMATIC_HISTORY::GetRestorePaths() const
{
    std::vector<wxString> paths;
    for( const auto& [path, content] : m_selectedFiles ) paths.push_back( path );
    return paths;
}
