/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <boost/test/unit_test.hpp>
#include <qa_utils/wx_utils/unit_test_utils.h>
#include <local_history.h>
#include <sch_history_diff.h>
#include <pgm_base.h>
#include <schematic.h>
#include <settings/common_settings.h>
#include <settings/settings_manager.h>
#include <wildcards_and_files_ext.h>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

#include <algorithm>

namespace
{
std::string schematic( const std::string& aObjects )
{
    return "(kicad_sch (version 20250114) (generator eeschema) " + aObjects + ")";
}

std::string symbol( const std::string& aValue, const std::string& aPosition = "10 20",
                    const std::string& aUuid = "component-1" )
{
    return "(symbol (lib_id \"Device:R\") (at " + aPosition + " 0) (unit 1) (uuid \"" + aUuid
           + "\") (property \"Reference\" \"R2\") (property \"Value\" \"" + aValue + "\"))";
}

std::vector<SCH_HISTORY_CHANGE> compare( const std::string& aBefore, const std::string& aAfter )
{
    return CompareSchematicVersions( { { wxS( "main.kicad_sch" ), schematic( aBefore ) } },
                                      { { wxS( "main.kicad_sch" ), schematic( aAfter ) } } );
}

struct HISTORY_FIXTURE
{
    HISTORY_FIXTURE()
    {
        auto& settings = Pgm().GetCommonSettings()->m_Backup;
        enabled = settings.enabled;
        format = settings.format;
        location = settings.location;
        settings.enabled = false;
        settings.format = BACKUP_FORMAT::ZIP;
        settings.location = BACKUP_LOCATION::PROJECT_DIR;
        root = wxFileName::CreateTempFileName( wxStandardPaths::Get().GetTempDir()
                                              + wxFILE_SEP_PATH + wxS( "kicad-history-test-" ) );
        wxRemoveFile( root );
        BOOST_REQUIRE( wxFileName::Mkdir( root ) );
        write( wxS( "test.kicad_pro" ), "{}" );
        write( wxS( "main.kicad_sch" ), schematic( symbol( "10k" ) ) );
    }

    ~HISTORY_FIXTURE()
    {
        history.WaitForPendingSave();
        // root is the private directory returned by CreateTempFileName, never a user project.
        wxFileName::Rmdir( root, wxPATH_RMDIR_RECURSIVE );
        auto& settings = Pgm().GetCommonSettings()->m_Backup;
        settings.enabled = enabled;
        settings.format = format;
        settings.location = location;
    }

    wxString absolute( const wxString& aPath ) const { return root + wxFILE_SEP_PATH + aPath; }

    void write( const wxString& aPath, const std::string& aContent )
    {
        wxFileName::Mkdir( wxFileName( absolute( aPath ) ).GetPath(), 0777, wxPATH_MKDIR_FULL );
        wxFFile file( absolute( aPath ), wxS( "wb" ) );
        BOOST_REQUIRE( file.IsOpened() );
        BOOST_REQUIRE( file.Write( aContent.data(), aContent.size() ) );
    }

    std::string read( const wxString& aPath )
    {
        wxFFile file( absolute( aPath ), wxS( "rb" ) );
        BOOST_REQUIRE( file.IsOpened() );
        std::string content( static_cast<size_t>( file.Length() ), '\0' );
        BOOST_REQUIRE_EQUAL( file.Read( content.data(), content.size() ), content.size() );
        return content;
    }

    void save() { BOOST_REQUIRE( history.CommitSchematicSnapshot( root, { absolute( wxS( "main.kicad_sch" ) ) } ) ); }

    wxString root;
    LOCAL_HISTORY history;
    bool enabled;
    BACKUP_FORMAT format;
    BACKUP_LOCATION location;
};
}

BOOST_AUTO_TEST_SUITE( SchematicHistoryDiff )

BOOST_AUTO_TEST_CASE( ValueChangeNamesComponentAndShowsBothValues )
{
    auto changes = compare( symbol( "10k" ), symbol( "4.7k" ) );
    BOOST_REQUIRE_EQUAL( changes.size(), 1 );
    BOOST_CHECK( changes[0].kind == SCH_HISTORY_CHANGE_KIND::MODIFIED );
    BOOST_CHECK( changes[0].item == wxS( "R2" ) );
    BOOST_CHECK( changes[0].uuid == wxS( "component-1" ) );
    BOOST_CHECK( changes[0].details.Contains( wxS( "10k" ) ) );
    BOOST_CHECK( changes[0].details.Contains( wxS( "4.7k" ) ) );
}

BOOST_AUTO_TEST_CASE( FormattingAndObjectOrderingDoNotCreateChanges )
{
    std::string old = symbol( "10k" ) + " (label \"VCC\" (at 1 2 0) (uuid \"label-1\"))";
    std::string newer = "(label \"VCC\" (uuid \"label-1\") (at 1 2 0))\n"
                        "(symbol (property \"Value\" \"10k\") (uuid \"component-1\")"
                        "(unit 1) (property \"Reference\" \"R2\") (at 10 20 0) (lib_id \"Device:R\"))";
    BOOST_CHECK( compare( old, newer ).empty() );
}

BOOST_AUTO_TEST_CASE( AddedRemovedAndMovedObjects )
{
    auto changes = compare( symbol( "10k" ) + "(junction (at 5 5) (uuid \"removed\"))",
                            symbol( "10k", "30 40" ) + "(label \"NEW\" (at 5 5) (uuid \"added\"))" );
    BOOST_REQUIRE_EQUAL( changes.size(), 3 );
    BOOST_CHECK_EQUAL( std::count_if( changes.begin(), changes.end(), []( const auto& c )
                       { return c.kind == SCH_HISTORY_CHANGE_KIND::ADDED; } ), 1 );
    BOOST_CHECK_EQUAL( std::count_if( changes.begin(), changes.end(), []( const auto& c )
                       { return c.kind == SCH_HISTORY_CHANGE_KIND::REMOVED; } ), 1 );
    auto moved = std::find_if( changes.begin(), changes.end(), []( const auto& c )
                              { return c.uuid == wxS( "component-1" ); } );
    BOOST_REQUIRE( moved != changes.end() );
    BOOST_CHECK( moved->details.Contains( wxS( "30" ) ) );
}

BOOST_AUTO_TEST_CASE( NumericFormattingDoesNotHideSmallMovesOrCreateFalseChanges )
{
    BOOST_CHECK( compare( symbol( "10k", "10 20" ), symbol( "10k", "10.0 20.000" ) ).empty() );
    auto changes = compare( symbol( "10k", "10 20" ), symbol( "10k", "10.00000001 20" ) );
    BOOST_REQUIRE_EQUAL( changes.size(), 1 );
    BOOST_CHECK( changes[0].kind == SCH_HISTORY_CHANGE_KIND::MODIFIED );
}

BOOST_AUTO_TEST_CASE( WireAndLabelChanges )
{
    auto changes = compare( "(wire (pts (xy 1 2) (xy 3 4)) (uuid \"wire-1\"))"
                            "(label \"VCC\" (at 1 2 0) (uuid \"label-1\"))",
                            "(wire (pts (xy 1 2) (xy 8 9)) (uuid \"wire-1\"))"
                            "(label \"GND\" (at 1 2 0) (uuid \"label-1\"))" );
    BOOST_REQUIRE_EQUAL( changes.size(), 2 );
    BOOST_CHECK( std::any_of( changes.begin(), changes.end(), []( const auto& c )
                  { return c.details.Contains( wxS( "VCC" ) ) && c.details.Contains( wxS( "GND" ) ); } ) );
}

BOOST_AUTO_TEST_CASE( LibraryGraphicsChangesIdentifyAffectedComponents )
{
    auto changes = compare( "(lib_symbols (symbol \"Device:R\" (pin_names (offset 1))))" + symbol( "10k" ),
                            "(lib_symbols (symbol \"Device:R\" (pin_names (offset 2))))" + symbol( "10k" ) );
    BOOST_REQUIRE_EQUAL( changes.size(), 1 );
    BOOST_CHECK( changes[0].item == wxS( "R2" ) );
}

BOOST_AUTO_TEST_CASE( DeletedSheetsIncludeTheirRemovedComponents )
{
    SCH_HISTORY_FILES before = { { wxS( "main.kicad_sch" ), schematic( "" ) },
                                 { wxS( "sub/page.kicad_sch" ), schematic( symbol( "10k" ) ) } };
    SCH_HISTORY_FILES after = { { wxS( "main.kicad_sch" ), schematic( "" ) } };
    auto changes = CompareSchematicVersions( before, after );
    BOOST_REQUIRE_EQUAL( changes.size(), 1 );
    BOOST_CHECK( changes[0].kind == SCH_HISTORY_CHANGE_KIND::REMOVED );
    BOOST_CHECK( changes[0].file == wxS( "sub/page.kicad_sch" ) );
}

BOOST_AUTO_TEST_CASE( HierarchyUsesSavedChildSheetsAndRejectsMissingExternalSheets )
{
    SCH_HISTORY_FILES files = { { wxS( "main.kicad_sch" ), schematic(
            "(sheet (uuid \"sheet-1\") (property \"Sheetfile\" \"sub/page.kicad_sch\"))" ) },
        { wxS( "sub/page.kicad_sch" ), schematic( "" ) },
        { wxS( "unrelated.kicad_sch" ), schematic( "" ) } };
    auto selected = SelectSchematicHistoryHierarchy( files, { wxS( "main.kicad_sch" ) } );
    BOOST_CHECK_EQUAL( selected.size(), 2 );
    files.erase( wxS( "sub/page.kicad_sch" ) );
    BOOST_CHECK_THROW( SelectSchematicHistoryHierarchy( files, { wxS( "main.kicad_sch" ) } ), std::exception );
    files[wxS( "main.kicad_sch" )] = schematic(
            "(sheet (uuid \"sheet-1\") (property \"Sheetfile\" \"../external.kicad_sch\"))" );
    BOOST_CHECK_THROW( SelectSchematicHistoryHierarchy( files, { wxS( "main.kicad_sch" ) } ), std::exception );
}

BOOST_AUTO_TEST_CASE( InvalidDataIsNotReportedAsAnEmptyDiff )
{
    BOOST_CHECK_THROW( CompareSchematicVersions( {}, { { wxS( "main.kicad_sch" ), "not a schematic" } } ), std::exception );
    BOOST_CHECK_THROW( compare( "", symbol( "10k" ) + symbol( "4.7k" ) ), std::exception );
    BOOST_CHECK_THROW( CompareSchematicVersions( {}, { { wxS( "main.kicad_sch" ), "(kicad_sch (symbol" } } ), std::exception );
}

BOOST_AUTO_TEST_CASE( CircularSheetReferencesAreRejected )
{
    SCH_HISTORY_FILES files = { { wxS( "main.kicad_sch" ), schematic(
            "(sheet (uuid \"sheet-1\") (property \"Sheetfile\" \"main.kicad_sch\"))" ) } };
    BOOST_CHECK_THROW( SelectSchematicHistoryHierarchy( files, { wxS( "main.kicad_sch" ) } ), std::exception );
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE( SchematicHistoryStorage, HISTORY_FIXTURE )

BOOST_AUTO_TEST_CASE( ManualVersionsWorkWithAutomaticBackupsDisabledAndSkipUnchangedSaves )
{
    save();
    wxString first = history.GetHeadHash( root );
    BOOST_REQUIRE( !first.IsEmpty() );
    save();
    BOOST_CHECK_EQUAL( history.GetHeadHash( root ), first );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    save();
    wxString second = history.GetHeadHash( root );
    auto versions = history.GetSchematicSnapshots( root );
    BOOST_REQUIRE_EQUAL( versions.size(), 2 );
    BOOST_CHECK_EQUAL( versions[0].hash, second );
    BOOST_CHECK_EQUAL( versions[1].hash, first );
}

BOOST_AUTO_TEST_CASE( ReadOnlySnapshotReadsDoNotModifyTheProject )
{
    save();
    wxString first = history.GetHeadHash( root );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    std::string current = read( wxS( "main.kicad_sch" ) );
    SCH_HISTORY_FILES files;
    BOOST_REQUIRE( history.ReadSchematicSnapshot( root, first, files ) );
    BOOST_CHECK( files.at( wxS( "main.kicad_sch" ) ).find( "10k" ) != std::string::npos );
    BOOST_CHECK_EQUAL( read( wxS( "main.kicad_sch" ) ), current );
}

BOOST_AUTO_TEST_CASE( RestorePreservesNewVersionAndLeavesBoardUntouched )
{
    save();
    wxString first = history.GetHeadHash( root );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    save();
    wxString second = history.GetHeadHash( root );
    write( wxS( "test.kicad_pcb" ), "current board" );
    wxString error;
    BOOST_REQUIRE( history.RestoreSchematicSnapshot( root, first, { wxS( "main.kicad_sch" ) }, error ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "10k" ) != std::string::npos );
    BOOST_CHECK_EQUAL( read( wxS( "test.kicad_pcb" ) ), "current board" );
    BOOST_REQUIRE( history.RestoreSchematicSnapshot( root, second, { wxS( "main.kicad_sch" ) }, error ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "4.7k" ) != std::string::npos );
    BOOST_CHECK( history.GetHeadHash( root ) != first );
    BOOST_CHECK( history.GetHeadHash( root ) != second );
}

BOOST_AUTO_TEST_CASE( FailedRestoreRollsBackAlreadyWrittenSheets )
{
    write( wxS( "sub/page.kicad_sch" ), schematic( "" ) );
    BOOST_REQUIRE( history.CommitSchematicSnapshot( root,
            { absolute( wxS( "main.kicad_sch" ) ), absolute( wxS( "sub/page.kicad_sch" ) ) } ) );
    wxString first = history.GetHeadHash( root );
    wxRemoveFile( absolute( wxS( "sub/page.kicad_sch" ) ) );
    wxFileName::Rmdir( absolute( wxS( "sub" ) ) );
    write( wxS( "sub" ), "blocks the directory" );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    wxString error;
    BOOST_CHECK( !history.RestoreSchematicSnapshot( root, first,
                        { wxS( "main.kicad_sch" ), wxS( "sub/page.kicad_sch" ) }, error ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "4.7k" ) != std::string::npos );
    BOOST_CHECK_EQUAL( read( wxS( "sub" ) ), "blocks the directory" );
}

BOOST_AUTO_TEST_CASE( RestoreRejectsInvalidPathsBeforeWritingAnything )
{
    save();
    wxString first = history.GetHeadHash( root );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    wxString error;
    BOOST_CHECK( !history.RestoreSchematicSnapshot( root, first,
                        { wxS( "main.kicad_sch" ), wxS( "../outside.kicad_sch" ) }, error ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "4.7k" ) != std::string::npos );
}

BOOST_AUTO_TEST_CASE( SchematicVersionListIgnoresBoardOnlyCommits )
{
    save();
    auto& settings = Pgm().GetCommonSettings()->m_Backup;
    settings.enabled = true;
    settings.format = BACKUP_FORMAT::INCREMENTAL;
    write( wxS( "test.kicad_pcb" ), "board change" );
    BOOST_REQUIRE( history.CommitFullProjectSnapshot( root, wxS( "PCB Save" ) ) );
    BOOST_CHECK_EQUAL( history.GetSchematicSnapshots( root ).size(), 1 );
}

BOOST_AUTO_TEST_CASE( LockedSheetsAreProtectedButTheCallingEditorsOwnFileCanBeRestored )
{
    save();
    wxString first = history.GetHeadHash( root );
    write( wxS( "main.kicad_sch" ), schematic( symbol( "4.7k" ) ) );
    wxFileName lock( absolute( wxS( "main.kicad_sch" ) ) );
    lock.SetName( FILEEXT::LockFilePrefix + lock.GetName() );
    lock.SetExt( lock.GetExt() + wxS( "." ) + FILEEXT::LockFileExtension );
    write( lock.GetFullName(), "{}" );
    wxString error;
    BOOST_CHECK( !history.RestoreSchematicSnapshot( root, first, { wxS( "main.kicad_sch" ) }, error ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "4.7k" ) != std::string::npos );
    BOOST_REQUIRE( history.RestoreSchematicSnapshot( root, first, { wxS( "main.kicad_sch" ) },
                                                      error, absolute( wxS( "main.kicad_sch" ) ) ) );
    BOOST_CHECK( read( wxS( "main.kicad_sch" ) ).find( "10k" ) != std::string::npos );
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_CASE( SchematicHistoryPreviewDoesNotChangeEditorGlobalState )
{
    SCHEMATIC editor( nullptr );
    bool existed = SCHEMATIC::m_IsSchematicExists;
    {
        SCHEMATIC preview( nullptr, true );
        BOOST_CHECK_EQUAL( SCHEMATIC::m_IsSchematicExists, existed );
    }
    BOOST_CHECK_EQUAL( SCHEMATIC::m_IsSchematicExists, existed );
}
