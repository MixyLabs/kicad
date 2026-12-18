/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright (C) 2007 Jean-Pierre Charras, jp.charras at wanadoo.fr
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

#pragma once

#include <map>

#include <wx/htmllbox.h>

#include <dialog_erc_base.h>
#include <widgets/progress_reporter_base.h>


/**
 * Event sent to parent when dialog is mode-less.
 */
wxDECLARE_EVENT( EDA_EVT_CLOSE_ERC_DIALOG, wxCommandEvent );


#define DIALOG_ERC_WINDOW_NAME "DialogErcWindowName"


class SCH_MARKER;
class RC_FILTER_BAR;
class RC_TREE_NODE;


class DIALOG_ERC : public DIALOG_ERC_BASE, PROGRESS_REPORTER_BASE
{
public:
    DIALOG_ERC( SCH_EDIT_FRAME* parent );
    ~DIALOG_ERC();

    bool TransferDataToWindow() override;

    // PROGRESS_REPORTER_BASE calls
    bool updateUI() override;
    void AdvancePhase( const wxString& aMessage ) override;
    void Report( const wxString& aMessage ) override;

    void PrevMarker();
    void NextMarker();
    void SelectMarker( const SCH_MARKER* aMarker );

    /**
     * Exclude aMarker from the ERC list. If aMarker is nullptr, exclude the selected marker
     * in this dialog.
     *
     * @param aMarker aMarker to exclude
     */
    void ExcludeMarker( SCH_MARKER* aMarker = nullptr );

    void UpdateData();
    void UpdateAnnotationWarning();

    /// The schematic editor switched sheets; refreshes a list scoped to the current sheet.
    void OnCurrentSheetChanged();

private:
    int getSeverities();

    // from DIALOG_ERC_BASE:
    void OnMenu( wxCommandEvent& aEvent ) override;
    void OnCharHook( wxKeyEvent& aEvt ) override;
    void OnCloseErcDialog( wxCloseEvent& event ) override;
    void OnRunERCClick( wxCommandEvent& event ) override;
    void OnDeleteOneClick( wxCommandEvent& event ) override;
    void OnDeleteAllClick( wxCommandEvent& event ) override;
    void OnERCItemSelected( wxDataViewEvent& aEvent ) override;
    void OnERCItemDClick( wxDataViewEvent& aEvent ) override;
    void OnERCItemRClick( wxDataViewEvent& aEvent ) override;
    void OnIgnoredItemRClick( wxListEvent& aEvent ) override;
    void OnEditViolationSeverities( wxHyperlinkEvent& aEvent ) override;

    void OnLinkClicked( wxHtmlLinkEvent& event ) override;

    void OnSeverity( wxCommandEvent& aEvent ) override;
    void OnSaveReport( wxCommandEvent& aEvent ) override;
    void OnCancelClick( wxCommandEvent& event ) override;

    void centerMarkerIdleHandler( wxIdleEvent& aEvent );

    void redrawDrawPanel();

    void testErc();

    void deleteAllMarkers( bool aIncludeExclusions );

    void syncCheckboxes();
    void updateDisplayedCounts();

    /**
     * Markers a context-menu click on \a aNode should act on: the whole selection when the
     * clicked row is part of a multiple selection, all members of a clicked group heading,
     * otherwise just the clicked marker (which then becomes the sole selection).
     */
    std::vector<RC_TREE_NODE*> contextTargets( RC_TREE_NODE* aNode );
    void showBulkMenu( const std::vector<RC_TREE_NODE*>& aTargets );
    void setMarkersExcluded( const std::vector<SCH_MARKER*>& aMarkers, bool aExcluded,
                             const wxString& aComment = wxEmptyString );

    void   createFilterBar();
    void   rebuildSheetCache();
    void   updateSheetScopes();
    size_t sheetHashOf( const std::shared_ptr<RC_ITEM>& aItem ) const;

    /// True if the violation shows on the sheet instance \a aSheetHash.  Markers that aren't
    /// sheet-specific show on every instance of a reused sheet.
    bool   isOnSheet( const std::shared_ptr<RC_ITEM>& aItem, size_t aSheetHash ) const;

private:
    SCH_EDIT_FRAME*    m_parent;
    SCHEMATIC*         m_currentSchematic;

    wxString           m_violationsTitleTemplate;
    wxString           m_ignoredTitleTemplate;

    std::shared_ptr<RC_ITEMS_PROVIDER> m_markerProvider;
    RC_TREE_MODEL*                     m_markerTreeModel;   // wx reference-counted ptr

    bool               m_running;
    bool               m_ercRun;

    const SCH_MARKER*  m_centerMarkerOnIdle;

    bool               m_crossprobe;
    bool               m_scroll_on_crossprobe;
    bool               m_showAllErrors;

    RC_FILTER_BAR*     m_filterBar;

    // Sheet lookups for the filter bar; keyed by SCH_SHEET_PATH hash, rebuilt on every refresh.
    std::map<size_t, wxString>    m_sheetLabels;
    std::map<size_t, int>         m_sheetOrder;
    std::map<const void*, size_t> m_screenSheets;    // first sheet path using each screen
    std::map<size_t, const void*> m_sheetScreens;    // screen of each sheet path
};
