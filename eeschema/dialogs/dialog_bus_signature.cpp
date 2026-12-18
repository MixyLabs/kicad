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

#include <dialogs/dialog_bus_signature.h>

#include <map>
#include <numeric>

#include <project/net_settings.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <string_utils.h>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>


namespace
{
class ROW_DATA : public wxClientData
{
public:
    ROW_DATA( int aIndex ) : m_index( aIndex ) {}
    int m_index;     // edit index, -1 for sheet rows
};
}


DIALOG_BUS_SIGNATURE::DIALOG_BUS_SIGNATURE( SCH_EDIT_FRAME* aParent,
                                            BUS_SIGNATURE_CHANGER& aChanger ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "Change Bus Signature" ), wxDefaultPosition,
                     wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_changer( aChanger )
{
    for( size_t ii = 0; ii < aChanger.GetMembers().size(); ++ii )
        m_members.push_back( { aChanger.GetMembers()[ii], (int) ii } );

    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    wxFlexGridSizer* grid = new wxFlexGridSizer( 2, 5, 8 );
    grid->AddGrowableCol( 1 );
    grid->Add( new wxStaticText( this, wxID_ANY, _( "Bus:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    grid->Add( new wxStaticText( this, wxID_ANY, UnescapeString( aChanger.GetBusText() ) ), 0,
               wxALIGN_CENTER_VERTICAL );
    grid->Add( new wxStaticText( this, wxID_ANY, _( "Prefix:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    m_prefix = new wxTextCtrl( this, wxID_ANY, aChanger.GetPrefix() );
    m_prefix->SetHint( _( "none" ) );
    OptOut( m_prefix );         // always start from the bus's own prefix
    grid->Add( m_prefix, 1, wxEXPAND );
    mainSizer->Add( grid, 0, wxEXPAND | wxALL, 10 );

    wxStaticText* membersLabel = new wxStaticText( this, wxID_ANY, _( "Members:" ) );
    mainSizer->Add( membersLabel, 0, wxLEFT | wxRIGHT, 10 );

    wxBoxSizer* memberSizer = new wxBoxSizer( wxHORIZONTAL );
    m_memberList = new wxListBox( this, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 260, 160 ) ) );
    OptOut( m_memberList );
    memberSizer->Add( m_memberList, 1, wxEXPAND | wxRIGHT, 5 );

    wxBoxSizer* buttons = new wxBoxSizer( wxVERTICAL );

    auto addButton =
            [&]( const wxString& aLabel, std::function<void()> aHandler )
            {
                wxButton* btn = new wxButton( this, wxID_ANY, aLabel );
                btn->Bind( wxEVT_BUTTON, [aHandler]( wxCommandEvent& ) { aHandler(); } );
                buttons->Add( btn, 0, wxEXPAND | wxBOTTOM, 3 );
            };

    addButton( _( "Add..." ),    [this]() { wxCommandEvent e; onAdd( e ); } );
    addButton( _( "Rename..." ), [this]() { wxCommandEvent e; onRename( e ); } );
    addButton( _( "Remove" ),    [this]() { wxCommandEvent e; onRemove( e ); } );
    addButton( _( "Move Up" ),   [this]() { onMove( -1 ); } );
    addButton( _( "Move Down" ), [this]() { onMove( 1 ); } );
    memberSizer->Add( buttons, 0 );
    mainSizer->Add( memberSizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10 );

    m_renameMembers = new wxCheckBox( this, wxID_ANY,
                                      _( "Rename labels of member nets to match (keeps them "
                                         "connected)" ) );
    m_renameMembers->SetValue( true );
    mainSizer->Add( m_renameMembers, 0, wxALL, 10 );

    m_signature = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_signature->SetFont( m_signature->GetFont().Bold() );
    mainSizer->Add( m_signature, 0, wxLEFT | wxRIGHT, 10 );

    m_warnings = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_warnings->SetForegroundColour( wxColour( 200, 120, 0 ) );
    mainSizer->Add( m_warnings, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10 );

    m_tree = new wxTreeListCtrl( this, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 760, 260 ) ),
                                 wxTL_CHECKBOX | wxTL_3STATE | wxTL_SINGLE );
    m_tree->AppendColumn( _( "Occurrence" ), FromDIP( 200 ) );
    m_tree->AppendColumn( _( "Current Text" ), FromDIP( 170 ) );
    m_tree->AppendColumn( _( "New Text" ), FromDIP( 170 ) );
    m_tree->AppendColumn( _( "Note" ), FromDIP( 220 ) );
    mainSizer->Add( m_tree, 1, wxEXPAND | wxALL, 10 );

    wxStdDialogButtonSizer* sdb = new wxStdDialogButtonSizer();
    sdb->AddButton( new wxButton( this, wxID_OK, _( "Refactor" ) ) );
    sdb->AddButton( new wxButton( this, wxID_CANCEL ) );
    sdb->Realize();
    mainSizer->Add( sdb, 0, wxEXPAND | wxALL, 5 );

    SetSizerAndFit( mainSizer );

    m_prefix->Bind( wxEVT_TEXT, [this]( wxCommandEvent& ) { replan(); } );
    m_renameMembers->Bind( wxEVT_CHECKBOX, [this]( wxCommandEvent& ) { replan(); } );
    m_memberList->Bind( wxEVT_LISTBOX_DCLICK, &DIALOG_BUS_SIGNATURE::onRename, this );
    m_tree->Bind( wxEVT_TREELIST_ITEM_CHECKED, &DIALOG_BUS_SIGNATURE::onItemChecked, this );

    refreshMembers( 0 );
    SetInitialFocus( m_memberList );
    finishDialogSettings();
}


void DIALOG_BUS_SIGNATURE::refreshMembers( int aSelect )
{
    m_memberList->Clear();

    for( const BUS_SIGNATURE_MEMBER& member : m_members )
    {
        wxString text = member.name;

        if( member.origIndex < 0 )
            text += wxS( "   " ) + _( "(new)" );
        else if( member.name != m_changer.GetMembers()[member.origIndex] )
            text += wxS( "   (" ) + m_changer.GetMembers()[member.origIndex] + wxS( ")" );

        m_memberList->Append( text );
    }

    if( aSelect >= 0 && aSelect < (int) m_members.size() )
        m_memberList->SetSelection( aSelect );

    replan();
}


bool DIALOG_BUS_SIGNATURE::askName( const wxString& aTitle, wxString& aName )
{
    wxTextEntryDialog dlg( this, _( "Member name:" ), aTitle, aName );

    if( dlg.ShowModal() != wxID_OK )
        return false;

    wxString name = dlg.GetValue().Trim().Trim( false );

    if( name.IsEmpty() || name.Contains( wxS( " " ) ) || name.Contains( wxS( "{" ) )
            || name.Contains( wxS( "}" ) ) )
    {
        wxMessageBox( _( "Member names can't be empty or contain spaces or braces." ),
                      aTitle, wxOK | wxICON_WARNING, this );
        return false;
    }

    if( name.Contains( wxS( "[" ) ) || name.Contains( wxS( "]" ) ) )
    {
        wxString              vecName;
        std::vector<wxString> bits;

        if( !NET_SETTINGS::ParseBusVector( EscapeString( name, CTX_NETNAME ), &vecName, &bits ) )
        {
            wxMessageBox( _( "Vector members must look like NAME[0..7]." ), aTitle,
                          wxOK | wxICON_WARNING, this );
            return false;
        }
    }

    for( const BUS_SIGNATURE_MEMBER& member : m_members )
    {
        if( member.name == name && member.name != aName )
        {
            wxMessageBox( _( "The bus already has a member with this name." ), aTitle,
                          wxOK | wxICON_WARNING, this );
            return false;
        }
    }

    aName = name;
    return true;
}


void DIALOG_BUS_SIGNATURE::onAdd( wxCommandEvent& aEvent )
{
    wxString name;

    if( !askName( _( "Add Member" ), name ) )
        return;

    int sel = m_memberList->GetSelection();
    int at = sel == wxNOT_FOUND ? (int) m_members.size() : sel + 1;

    m_members.insert( m_members.begin() + at, { name, -1 } );
    refreshMembers( at );
}


void DIALOG_BUS_SIGNATURE::onRename( wxCommandEvent& aEvent )
{
    int sel = m_memberList->GetSelection();

    if( sel == wxNOT_FOUND )
        return;

    wxString name = m_members[sel].name;

    if( askName( _( "Rename Member" ), name ) )
    {
        m_members[sel].name = name;
        refreshMembers( sel );
    }
}


void DIALOG_BUS_SIGNATURE::onRemove( wxCommandEvent& aEvent )
{
    int sel = m_memberList->GetSelection();

    if( sel == wxNOT_FOUND || m_members.size() <= 1 )
    {
        wxBell();
        return;
    }

    m_members.erase( m_members.begin() + sel );
    refreshMembers( std::min( sel, (int) m_members.size() - 1 ) );
}


void DIALOG_BUS_SIGNATURE::onMove( int aDelta )
{
    int sel = m_memberList->GetSelection();
    int to = sel + aDelta;

    if( sel == wxNOT_FOUND || to < 0 || to >= (int) m_members.size() )
        return;

    std::swap( m_members[sel], m_members[to] );
    refreshMembers( to );
}


void DIALOG_BUS_SIGNATURE::replan()
{
    wxString prefix = m_prefix->GetValue().Trim().Trim( false );
    bool     prefixOk = !prefix.Contains( wxS( " " ) ) && !prefix.Contains( wxS( "{" ) )
                        && !prefix.Contains( wxS( "}" ) ) && !prefix.Contains( wxS( "." ) );

    std::vector<wxString> names;

    for( const BUS_SIGNATURE_MEMBER& member : m_members )
        names.push_back( member.name );

    wxArrayString warnings;
    m_edits = m_changer.Plan( prefix, m_members, m_renameMembers->GetValue(), &warnings );

    m_signature->SetLabel( wxString::Format( _( "New bus: %s" ),
                                             UnescapeString( m_changer.NewBusText( prefix, names ) ) ) );

    if( !prefixOk )
        warnings.Insert( _( "The prefix can't contain spaces, braces or dots." ), 0 );

    m_warnings->SetLabel( wxJoin( warnings, '\n', 0 ) );

    // Rebuild the preview tree, grouped by sheet in page order
    m_tree->DeleteAllItems();
    m_rows.assign( m_edits.size(), wxTreeListItem() );

    std::vector<size_t> order( m_edits.size() );
    std::iota( order.begin(), order.end(), 0 );
    std::stable_sort( order.begin(), order.end(),
                      [&]( size_t a, size_t b )
                      {
                          return StrNumCmp( m_edits[a].sheet.GetPageNumber(),
                                            m_edits[b].sheet.GetPageNumber(), true ) < 0;
                      } );

    std::map<wxString, wxTreeListItem> sheetRows;
    bool                               anyEnabled = false;

    for( size_t ii : order )
    {
        const LABEL_EDIT& edit = m_edits[ii];
        wxString          sheetKey = edit.sheet.PathHumanReadable( false );

        auto it = sheetRows.find( sheetKey );

        if( it == sheetRows.end() )
        {
            wxTreeListItem row = m_tree->AppendItem( m_tree->GetRootItem(),
                                                     wxString::Format( _( "Page %s: %s" ),
                                                                       edit.sheet.GetPageNumber(),
                                                                       sheetKey ),
                                                     -1, -1, new ROW_DATA( -1 ) );
            it = sheetRows.emplace( sheetKey, row ).first;
        }

        wxTreeListItem row = m_tree->AppendItem( it->second, edit.kind, -1, -1,
                                                 new ROW_DATA( (int) ii ) );
        m_tree->SetItemText( row, 1, UnescapeString( edit.oldText ) );
        m_tree->SetItemText( row, 2, UnescapeString( edit.newText ) );
        m_tree->SetItemText( row, 3, edit.note );

        bool checked = edit.renamable && !m_unchecked.count( edit.label );
        m_tree->CheckItem( row, checked ? wxCHK_CHECKED : wxCHK_UNCHECKED );
        m_rows[ii] = row;

        anyEnabled |= checked && edit.newText != edit.oldText;
    }

    for( const auto& [key, row] : sheetRows )
    {
        m_tree->Expand( row );
        m_tree->UpdateItemParentStateRecursively( m_tree->GetFirstChild( row ) );
    }

    if( wxWindow* ok = FindWindow( wxID_OK ) )
        ok->Enable( anyEnabled && prefixOk && !m_members.empty() );

    Layout();
}


void DIALOG_BUS_SIGNATURE::onItemChecked( wxTreeListEvent& aEvent )
{
    wxTreeListItem item = aEvent.GetItem();
    ROW_DATA*      data = static_cast<ROW_DATA*>( m_tree->GetItemData( item ) );
    bool           checked = m_tree->GetCheckedState( item ) == wxCHK_CHECKED;

    std::vector<int> targets;

    if( data && data->m_index < 0 )
    {
        for( wxTreeListItem child = m_tree->GetFirstChild( item ); child.IsOk();
             child = m_tree->GetNextSibling( child ) )
        {
            targets.push_back( static_cast<ROW_DATA*>( m_tree->GetItemData( child ) )->m_index );
        }
    }
    else if( data )
    {
        targets.push_back( data->m_index );
    }

    // Hierarchical labels and their sheet pins go together.
    for( size_t ii = 0, count = targets.size(); ii < count; ++ii )
    {
        int group = m_edits[targets[ii]].linkGroup;

        for( size_t jj = 0; group >= 0 && jj < m_edits.size(); ++jj )
        {
            if( m_edits[jj].linkGroup == group )
                targets.push_back( (int) jj );
        }
    }

    for( int idx : targets )
    {
        if( checked && m_edits[idx].renamable )
            m_unchecked.erase( m_edits[idx].label );
        else
            m_unchecked.insert( m_edits[idx].label );
    }

    CallAfter( [this]() { replan(); } );
}


std::vector<bool> DIALOG_BUS_SIGNATURE::GetEnabled() const
{
    std::vector<bool> enabled;

    for( const LABEL_EDIT& edit : m_edits )
        enabled.push_back( edit.renamable && !m_unchecked.count( edit.label ) );

    return enabled;
}
