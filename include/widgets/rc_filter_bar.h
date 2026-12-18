/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef RC_FILTER_BAR_H
#define RC_FILTER_BAR_H

#include <functional>
#include <vector>

#include <wx/panel.h>
#include <wx/timer.h>

#include <rc_item.h>

class wxChoice;
class wxSearchCtrl;
class wxStaticText;


/**
 * A search / scope / group-by / sort row for an ERC or DRC violations list.
 *
 * Changes are pushed straight into the RC_TREE_MODEL (which is rebuilt); the owner gets a
 * callback afterwards so it can refresh anything that depends on the visible rows.
 */
class RC_FILTER_BAR : public wxPanel
{
public:
    using ITEM_KEY_FN = RC_TREE_MODEL::ITEM_KEY_FN;
    using ITEM_FILTER_FN = RC_TREE_MODEL::ITEM_FILTER_FN;
    using ITEM_LESS_FN = RC_TREE_MODEL::ITEM_LESS_FN;

    RC_FILTER_BAR( wxWindow* aParent, RC_TREE_MODEL* aModel );
    ~RC_FILTER_BAR() override;

    /// "None", "Type" and "Severity" grouping, plus "Default", "Type" and "Severity" sorting
    /// are always present; add tool-specific ones here (before the first ApplyToModel()).
    void AddGroupOption( const wxString& aLabel, ITEM_KEY_FN aKey );
    void AddSortOption( const wxString& aLabel, ITEM_LESS_FN aLess );

    /**
     * Show a scope chooser (e.g. sheets).  The first option should be the "everything" one and
     * may have a null filter.  The previous selection is kept when its label still exists.
     */
    void SetScopeOptions( const wxString& aLabel,
                          const std::vector<std::pair<wxString, ITEM_FILTER_FN>>& aOptions );

    /// Index of the selected scope option (0 = the first, "everything" option).
    int  GetScope() const;

    int  GetGroupBy() const;
    void SetGroupBy( int aIndex );
    int  GetSortBy() const;
    void SetSortBy( int aIndex );

    /// Push the current settings into the model without rebuilding it.
    void ApplyToModel();

    /// Called after the model was rebuilt because of a change made in this bar.
    void SetOnChanged( std::function<void()> aCallback ) { m_onChanged = std::move( aCallback ); }

    /// Refresh the "showing N of M" text; call after the owner rebuilds the model.
    void UpdateStatus();

    void FocusSearch();

private:
    void onSearchText( wxCommandEvent& aEvent );
    void onSearchCancel( wxCommandEvent& aEvent );
    void onChoice( wxCommandEvent& aEvent );
    void onTimer( wxTimerEvent& aEvent );
    void applyAndRefresh();

    RC_TREE_MODEL* m_model;

    wxSearchCtrl*  m_search;
    wxStaticText*  m_scopeLabel;
    wxChoice*      m_scope;
    wxChoice*      m_groupBy;
    wxChoice*      m_sortBy;
    wxStaticText*  m_status;
    wxTimer        m_debounce;

    std::vector<ITEM_FILTER_FN> m_scopeFns;
    std::vector<ITEM_KEY_FN>    m_groupFns;
    std::vector<ITEM_LESS_FN>   m_sortFns;

    std::function<void()>       m_onChanged;
};

#endif // RC_FILTER_BAR_H
