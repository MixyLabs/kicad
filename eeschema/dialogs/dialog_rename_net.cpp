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

#include <dialogs/dialog_rename_net.h>

#include <algorithm>
#include <map>
#include <numeric>

#include <net_refactor.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <string_utils.h>

#include <wx/display.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>


namespace
{
class ROW_DATA : public wxClientData
{
public:
    ROW_DATA( int aIndex ) : m_index( aIndex ) {}
    int m_index;     // occurrence index, -1 for sheet rows
};
}


DIALOG_RENAME_NET::DIALOG_RENAME_NET( SCH_EDIT_FRAME* aParent, NET_RENAMER& aRenamer ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "Rename Net" ), wxDefaultPosition, wxDefaultSize,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent ),
        m_renamer( aRenamer )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    wxFlexGridSizer* grid = new wxFlexGridSizer( 2, 5, 8 );
    grid->AddGrowableCol( 1 );

    grid->Add( new wxStaticText( this, wxID_ANY, _( "Net:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    grid->Add( new wxStaticText( this, wxID_ANY, UnescapeString( aRenamer.GetNetName() ) ), 0,
               wxALIGN_CENTER_VERTICAL );

    grid->Add( new wxStaticText( this, wxID_ANY, _( "New name:" ) ), 0, wxALIGN_CENTER_VERTICAL );
    m_newName = new wxTextCtrl( this, wxID_ANY, UnescapeString( aRenamer.GetShortName() ) );
    OptOut( m_newName );    // always start from the net's current name
    grid->Add( m_newName, 1, wxEXPAND );

    mainSizer->Add( grid, 0, wxEXPAND | wxALL, 10 );

    m_warning = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_warning->SetForegroundColour( *wxRED );
    mainSizer->Add( m_warning, 0, wxEXPAND | wxLEFT | wxRIGHT, 10 );

    wxStaticText* previewLabel = new wxStaticText( this, wxID_ANY, _( "Occurrences:" ) );
    mainSizer->Add( previewLabel, 0, wxLEFT | wxRIGHT | wxTOP, 10 );

    m_tree = new wxTreeListCtrl( this, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 760, 320 ) ),
                                 wxTL_CHECKBOX | wxTL_3STATE | wxTL_SINGLE );
    m_tree->AppendColumn( _( "Occurrence" ), FromDIP( 230 ) );
    m_tree->AppendColumn( _( "Current Text" ), FromDIP( 150 ) );
    m_tree->AppendColumn( _( "New Text" ), FromDIP( 150 ) );
    m_tree->AppendColumn( _( "Note" ), FromDIP( 220 ) );
    mainSizer->Add( m_tree, 1, wxEXPAND | wxALL, 10 );

    wxStdDialogButtonSizer* buttons = new wxStdDialogButtonSizer();
    buttons->AddButton( new wxButton( this, wxID_OK, _( "Rename" ) ) );
    buttons->AddButton( new wxButton( this, wxID_CANCEL ) );
    buttons->Realize();
    mainSizer->Add( buttons, 0, wxEXPAND | wxALL, 5 );

    SetSizerAndFit( mainSizer );

    m_enabled.resize( aRenamer.Occurrences().size(), false );

    for( size_t ii = 0; ii < m_enabled.size(); ++ii )
    {
        const NET_NAME_OCCURRENCE& occ = aRenamer.Occurrences()[ii];
        m_enabled[ii] = occ.renamable && occ.matchesName;
    }

    buildTree();
    updatePreview();

    m_newName->Bind( wxEVT_TEXT, &DIALOG_RENAME_NET::onNameChanged, this );
    m_tree->Bind( wxEVT_TREELIST_ITEM_CHECKED, &DIALOG_RENAME_NET::onItemChecked, this );

    SetInitialFocus( m_newName );
    m_newName->SelectAll();

    finishDialogSettings();
}


wxString DIALOG_RENAME_NET::GetNewName() const
{
    wxString name = m_newName->GetValue();
    name.Trim().Trim( false );
    return name;
}


void DIALOG_RENAME_NET::buildTree()
{
    std::vector<NET_NAME_OCCURRENCE>& occs = m_renamer.Occurrences();

    // Group rows by sheet, in page order.
    std::vector<size_t> order( occs.size() );
    std::iota( order.begin(), order.end(), 0 );

    std::stable_sort( order.begin(), order.end(),
                      [&]( size_t a, size_t b )
                      {
                          int cmp = StrNumCmp( occs[a].sheet.GetPageNumber(),
                                               occs[b].sheet.GetPageNumber(), true );

                          if( cmp != 0 )
                              return cmp < 0;

                          return occs[a].kind < occs[b].kind;
                      } );

    std::map<wxString, wxTreeListItem> sheetRows;
    m_rows.assign( occs.size(), wxTreeListItem() );

    for( size_t ii : order )
    {
        const NET_NAME_OCCURRENCE& occ = occs[ii];
        wxString                   sheetKey = occ.sheet.PathHumanReadable( false );

        auto it = sheetRows.find( sheetKey );

        if( it == sheetRows.end() )
        {
            wxString label = wxString::Format( _( "Page %s: %s" ), occ.sheet.GetPageNumber(),
                                               sheetKey );
            wxTreeListItem row = m_tree->AppendItem( m_tree->GetRootItem(), label, -1, -1,
                                                     new ROW_DATA( -1 ) );
            it = sheetRows.emplace( sheetKey, row ).first;
        }

        wxTreeListItem row = m_tree->AppendItem( it->second, occ.KindName(), -1, -1,
                                                 new ROW_DATA( (int) ii ) );
        m_tree->SetItemText( row, 1, UnescapeString( occ.oldText ) );
        m_tree->SetItemText( row, 3, occ.note );
        m_rows[ii] = row;
    }

    // Translated notes can be long: widen the Note column (and the dialog) to show them whole.
    int noteWidth = 0;

    for( const NET_NAME_OCCURRENCE& occ : occs )
        noteWidth = std::max( noteWidth, m_tree->GetTextExtent( occ.note ).x );

    noteWidth += FromDIP( 24 );

    int extra = noteWidth - m_tree->GetColumnWidth( 3 );

    if( extra > 0 )
    {
        int maxWidth = wxDisplay( this ).GetClientArea().width * 9 / 10;

        m_tree->SetColumnWidth( 3, noteWidth );
        SetSize( std::min( GetSize().x + extra, maxWidth ), GetSize().y );
    }

    for( size_t ii = 0; ii < m_rows.size(); ++ii )
        m_tree->CheckItem( m_rows[ii], m_enabled[ii] ? wxCHK_CHECKED : wxCHK_UNCHECKED );

    for( const auto& [key, row] : sheetRows )
    {
        m_tree->Expand( row );

        wxTreeListItem child = m_tree->GetFirstChild( row );

        if( child.IsOk() )
            m_tree->UpdateItemParentStateRecursively( child );
    }
}


void DIALOG_RENAME_NET::updatePreview()
{
    std::vector<NET_NAME_OCCURRENCE>& occs = m_renamer.Occurrences();
    wxString                          name = GetNewName();
    wxString                          message;
    bool                              invalid = false;
    bool                              merging = false;

    if( name.IsEmpty() )
    {
        message = _( "Enter a name." );
        invalid = true;
    }
    else if( SCH_CONNECTION::IsBusLabel( name ) )
    {
        message = _( "A net name can't be a bus label." );
        invalid = true;
    }
    else if( EscapeString( name, CTX_NETNAME ) == m_renamer.GetShortName() )
    {
        invalid = true;     // unchanged
    }
    else if( m_renamer.WouldMerge( name ) )
    {
        message = _( "A net with this name already exists; the nets will be merged." );
        merging = true;
    }

    if( !invalid && !m_renamer.GetAliases().empty() )
    {
        wxString aliases;

        for( const wxString& alias : m_renamer.GetAliases() )
            aliases += ( aliases.IsEmpty() ? wxS( "{" ) : wxS( ", {" ) ) + alias + wxS( "}" );

        if( !message.IsEmpty() )
            message += wxS( "\n" );

        // Explicit line breaks: wrapping a label that grows after the dialog has been sized
        // isn't reliable on every platform.
        message += wxString::Format( _( "The net is a member of bus alias %s.\n"
                                        "Alias definitions are not renamed: the renamed net will "
                                        "leave the bus\nunless you also edit the alias in "
                                        "Schematic Setup." ),
                                     aliases );
        merging = true;     // a warning, not an error
    }

    for( size_t ii = 0; ii < occs.size(); ++ii )
    {
        wxString newText = occs[ii].renamable ? occs[ii].NewText( name ) : wxString();
        m_tree->SetItemText( m_rows[ii], 2, UnescapeString( newText ) );
    }

    bool anyEnabled = false;

    for( size_t ii = 0; ii < occs.size(); ++ii )
    {
        if( m_enabled[ii] && !occs[ii].NewText( name ).IsEmpty() )
            anyEnabled = true;
    }

    m_warning->SetLabel( message );
    m_warning->Wrap( std::max( FromDIP( 300 ), GetClientSize().x - FromDIP( 20 ) ) );
    m_warning->SetForegroundColour( merging ? wxColour( 200, 120, 0 ) : *wxRED );

    if( wxWindow* ok = FindWindow( wxID_OK ) )
        ok->Enable( anyEnabled && !invalid );

    Layout();

    // Grow (never shrink) to fit a wrapped warning
    wxSize minClient = GetSizer()->GetMinSize();

    if( minClient.y > GetClientSize().y )
    {
        SetClientSize( GetClientSize().x, minClient.y );
        Layout();
    }
}


void DIALOG_RENAME_NET::setChecked( size_t aIndex, bool aChecked )
{
    const NET_NAME_OCCURRENCE& occ = m_renamer.Occurrences()[aIndex];

    if( aChecked && !occ.renamable )
        aChecked = false;

    m_enabled[aIndex] = aChecked;
    m_tree->CheckItem( m_rows[aIndex], aChecked ? wxCHK_CHECKED : wxCHK_UNCHECKED );
    m_tree->UpdateItemParentStateRecursively( m_rows[aIndex] );
}


void DIALOG_RENAME_NET::onItemChecked( wxTreeListEvent& aEvent )
{
    wxTreeListItem item = aEvent.GetItem();
    ROW_DATA*      data = static_cast<ROW_DATA*>( m_tree->GetItemData( item ) );
    bool           checked = m_tree->GetCheckedState( item ) == wxCHK_CHECKED;

    std::vector<size_t> targets;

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

    std::vector<NET_NAME_OCCURRENCE>& occs = m_renamer.Occurrences();

    // Hierarchical labels and their sheet pins go together.
    for( size_t ii = 0, count = targets.size(); ii < count; ++ii )
    {
        int group = occs[targets[ii]].linkGroup;

        if( group < 0 )
            continue;

        for( size_t jj = 0; jj < occs.size(); ++jj )
        {
            if( occs[jj].linkGroup == group )
                targets.push_back( jj );
        }
    }

    bool refused = false;

    for( size_t idx : targets )
    {
        if( checked && !occs[idx].renamable )
            refused = true;

        setChecked( idx, checked );
    }

    if( refused && targets.size() == 1 )
        wxBell();

    updatePreview();
}


void DIALOG_RENAME_NET::onNameChanged( wxCommandEvent& aEvent )
{
    updatePreview();
}

