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

#include <widgets/rc_filter_bar.h>

#include <algorithm>

#include <marker_base.h>
#include <widgets/ui_common.h>

#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>


static SEVERITY itemSeverity( const std::shared_ptr<RC_ITEM>& aItem )
{
    if( MARKER_BASE* marker = aItem->GetParent() )
        return marker->GetSeverity();

    return RPT_SEVERITY_UNDEFINED;
}


RC_FILTER_BAR::RC_FILTER_BAR( wxWindow* aParent, RC_TREE_MODEL* aModel ) :
        wxPanel( aParent, wxID_ANY ),
        m_model( aModel ),
        m_debounce( this )
{
    wxBoxSizer* sizer = new wxBoxSizer( wxHORIZONTAL );

    m_search = new wxSearchCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                                 wxDefaultSize, wxTE_PROCESS_ENTER );
    m_search->ShowCancelButton( true );
    m_search->SetDescriptiveText( _( "Filter violations" ) );
    m_search->SetMinSize( wxSize( FromDIP( 160 ), -1 ) );
    m_search->SetToolTip( _( "Show only violations whose message or affected items contain "
                             "all of the given words" ) );
    sizer->Add( m_search, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    m_scopeLabel = new wxStaticText( this, wxID_ANY, wxEmptyString );
    sizer->Add( m_scopeLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3 );
    m_scope = new wxChoice( this, wxID_ANY );
    sizer->Add( m_scope, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );
    m_scopeLabel->Hide();
    m_scope->Hide();

    sizer->Add( new wxStaticText( this, wxID_ANY, _( "Group by:" ) ), 0,
                wxALIGN_CENTER_VERTICAL | wxRIGHT, 3 );
    m_groupBy = new wxChoice( this, wxID_ANY );
    sizer->Add( m_groupBy, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    sizer->Add( new wxStaticText( this, wxID_ANY, _( "Sort by:" ) ), 0,
                wxALIGN_CENTER_VERTICAL | wxRIGHT, 3 );
    m_sortBy = new wxChoice( this, wxID_ANY );
    sizer->Add( m_sortBy, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8 );

    m_status = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_status->SetFont( KIUI::GetInfoFont( this ) );
    sizer->Add( m_status, 0, wxALIGN_CENTER_VERTICAL );

    SetSizer( sizer );

    AddGroupOption( _( "None" ), nullptr );
    AddGroupOption( _( "Type" ),
                    []( const std::shared_ptr<RC_ITEM>& aItem )
                    {
                        return aItem->GetErrorText( true );
                    } );
    AddGroupOption( _( "Severity" ),
                    []( const std::shared_ptr<RC_ITEM>& aItem ) -> wxString
                    {
                        switch( itemSeverity( aItem ) )
                        {
                        case RPT_SEVERITY_ERROR:     return _( "Errors" );
                        case RPT_SEVERITY_WARNING:   return _( "Warnings" );
                        case RPT_SEVERITY_EXCLUSION: return _( "Exclusions" );
                        default:                     return _( "Other" );
                        }
                    } );

    AddSortOption( _( "Default" ), nullptr );
    AddSortOption( _( "Severity" ),
                   []( const std::shared_ptr<RC_ITEM>& a, const std::shared_ptr<RC_ITEM>& b )
                   {
                       return itemSeverity( a ) > itemSeverity( b );
                   } );
    AddSortOption( _( "Type" ),
                   []( const std::shared_ptr<RC_ITEM>& a, const std::shared_ptr<RC_ITEM>& b )
                   {
                       return a->GetErrorText( true ).CmpNoCase( b->GetErrorText( true ) ) < 0;
                   } );
    AddSortOption( _( "Description" ),
                   []( const std::shared_ptr<RC_ITEM>& a, const std::shared_ptr<RC_ITEM>& b )
                   {
                       return a->GetErrorMessage( true ).CmpNoCase( b->GetErrorMessage( true ) ) < 0;
                   } );

    m_groupBy->SetSelection( 0 );
    m_sortBy->SetSelection( 0 );

    m_search->Bind( wxEVT_TEXT, &RC_FILTER_BAR::onSearchText, this );
    m_search->Bind( wxEVT_TEXT_ENTER, &RC_FILTER_BAR::onSearchText, this );
    m_search->Bind( wxEVT_SEARCHCTRL_CANCEL_BTN, &RC_FILTER_BAR::onSearchCancel, this );
    m_scope->Bind( wxEVT_CHOICE, &RC_FILTER_BAR::onChoice, this );
    m_groupBy->Bind( wxEVT_CHOICE, &RC_FILTER_BAR::onChoice, this );
    m_sortBy->Bind( wxEVT_CHOICE, &RC_FILTER_BAR::onChoice, this );
    Bind( wxEVT_TIMER, &RC_FILTER_BAR::onTimer, this, m_debounce.GetId() );
}


RC_FILTER_BAR::~RC_FILTER_BAR()
{
    m_debounce.Stop();
}


void RC_FILTER_BAR::AddGroupOption( const wxString& aLabel, ITEM_KEY_FN aKey )
{
    m_groupBy->Append( aLabel );
    m_groupFns.push_back( std::move( aKey ) );
}


void RC_FILTER_BAR::AddSortOption( const wxString& aLabel, ITEM_LESS_FN aLess )
{
    m_sortBy->Append( aLabel );
    m_sortFns.push_back( std::move( aLess ) );
}


void RC_FILTER_BAR::SetScopeOptions( const wxString& aLabel,
                                     const std::vector<std::pair<wxString, ITEM_FILTER_FN>>& aOptions )
{
    wxString previous = m_scope->GetStringSelection();

    m_scope->Clear();
    m_scopeFns.clear();

    for( const auto& [label, fn] : aOptions )
    {
        m_scope->Append( label );
        m_scopeFns.push_back( fn );
    }

    int sel = previous.IsEmpty() ? wxNOT_FOUND : m_scope->FindString( previous, true );
    m_scope->SetSelection( sel == wxNOT_FOUND ? 0 : sel );

    m_scopeLabel->SetLabel( aLabel );
    m_scopeLabel->Show( !aOptions.empty() );
    m_scope->Show( !aOptions.empty() );
    // Sheet paths can be long; don't let them squeeze the search box.
    m_scope->SetMinSize( wxDefaultSize );
    m_scope->InvalidateBestSize();
    m_scope->SetMinSize( wxSize( std::min( m_scope->GetBestSize().x, FromDIP( 220 ) ), -1 ) );
    Layout();
}


int RC_FILTER_BAR::GetScope() const
{
    return std::max( 0, m_scope->GetSelection() );
}


int RC_FILTER_BAR::GetGroupBy() const
{
    return std::max( 0, m_groupBy->GetSelection() );
}


void RC_FILTER_BAR::SetGroupBy( int aIndex )
{
    if( aIndex >= 0 && aIndex < (int) m_groupFns.size() )
        m_groupBy->SetSelection( aIndex );
}


int RC_FILTER_BAR::GetSortBy() const
{
    return std::max( 0, m_sortBy->GetSelection() );
}


void RC_FILTER_BAR::SetSortBy( int aIndex )
{
    if( aIndex >= 0 && aIndex < (int) m_sortFns.size() )
        m_sortBy->SetSelection( aIndex );
}


void RC_FILTER_BAR::ApplyToModel()
{
    m_model->SetFilterText( m_search->GetValue() );

    int scope = m_scope->GetSelection();
    m_model->SetFilter( scope >= 0 && scope < (int) m_scopeFns.size() ? m_scopeFns[scope]
                                                                      : nullptr );
    m_model->SetGrouping( m_groupFns[GetGroupBy()] );
    m_model->SetSort( m_sortFns[GetSortBy()] );
}


void RC_FILTER_BAR::UpdateStatus()
{
    int shown = m_model->GetShownMarkerCount();
    int total = m_model->GetUnfilteredMarkerCount();

    if( shown < total )
        m_status->SetLabel( wxString::Format( _( "Showing %d of %d" ), shown, total ) );
    else
        m_status->SetLabel( wxEmptyString );

    Layout();
}


void RC_FILTER_BAR::FocusSearch()
{
    m_search->SetFocus();
    m_search->SelectAll();
}


void RC_FILTER_BAR::applyAndRefresh()
{
    m_debounce.Stop();
    ApplyToModel();
    m_model->Refresh();
    UpdateStatus();

    if( m_onChanged )
        m_onChanged();
}


void RC_FILTER_BAR::onSearchText( wxCommandEvent& aEvent )
{
    if( aEvent.GetEventType() == wxEVT_TEXT_ENTER )
        applyAndRefresh();
    else
        m_debounce.StartOnce( 300 );
}


void RC_FILTER_BAR::onSearchCancel( wxCommandEvent& aEvent )
{
    m_search->ChangeValue( wxEmptyString );
    applyAndRefresh();
}


void RC_FILTER_BAR::onChoice( wxCommandEvent& aEvent )
{
    applyAndRefresh();
}


void RC_FILTER_BAR::onTimer( wxTimerEvent& aEvent )
{
    applyAndRefresh();
}
