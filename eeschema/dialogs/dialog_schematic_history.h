/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <dialog_shim.h>
#include <gal_display_options_common.h>
#include <local_history.h>
#include <sch_history_diff.h>

#include <memory>

class SCH_EDIT_FRAME;
class SCH_PREVIEW_PANEL;
class SCHEMATIC;
class SETTINGS_MANAGER;
class wxButton;
class wxChoice;
class wxListCtrl;
class wxStaticText;
class wxTextCtrl;

class DIALOG_SCHEMATIC_HISTORY : public DIALOG_SHIM
{
public:
    explicit DIALOG_SCHEMATIC_HISTORY( SCH_EDIT_FRAME* aFrame );
    ~DIALOG_SCHEMATIC_HISTORY() override;

    wxString GetSelectedHash() const;
    wxString GetSelectedItemUuid() const;
    std::vector<wxString> GetRestorePaths() const;

private:
    void buildUi();
    void selectVersion( long aIndex );
    void updateComparison();
    void selectChange( long aIndex );
    void updatePreview( bool aFit = true );
    void buildPreviewModel( const SCH_HISTORY_FILES& aFiles );
    void fitPreview( bool aFocusChange );
    const SCH_HISTORY_FILES& snapshotFiles( const wxString& aHash );

    SCH_EDIT_FRAME* m_frame;
    wxString m_projectPath;
    std::vector<wxString> m_rootFiles;
    std::vector<LOCAL_HISTORY_SNAPSHOT_INFO> m_snapshots;
    std::map<wxString, SCH_HISTORY_FILES> m_cache;
    SCH_HISTORY_FILES m_currentFiles;
    SCH_HISTORY_FILES m_selectedFiles;
    SCH_HISTORY_FILES m_comparisonFiles;
    std::vector<SCH_HISTORY_CHANGE> m_changes;
    std::vector<wxString> m_previewPaths;
    long m_selectedVersion = wxNOT_FOUND;
    long m_selectedChange = wxNOT_FOUND;
    int m_previewSource = -1;
    bool m_updating = false;

    GAL_DISPLAY_OPTIONS_IMPL m_galOptions;
    std::unique_ptr<SETTINGS_MANAGER> m_previewSettings;
    std::unique_ptr<SCHEMATIC> m_previewSchematic;

    wxListCtrl* m_versions = nullptr;
    wxListCtrl* m_changeList = nullptr;
    wxStaticText* m_versionTitle = nullptr;
    wxStaticText* m_versionDate = nullptr;
    wxStaticText* m_summary = nullptr;
    wxStaticText* m_previewStatus = nullptr;
    wxTextCtrl* m_details = nullptr;
    wxChoice* m_compareChoice = nullptr;
    wxChoice* m_previewChoice = nullptr;
    wxChoice* m_sheetChoice = nullptr;
    SCH_PREVIEW_PANEL* m_preview = nullptr;
    wxButton* m_restore = nullptr;
    wxButton* m_locate = nullptr;
};
