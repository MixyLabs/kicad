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
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <dialogs/dialog_create_bus_label.h>

#include <bus_label_builder.h>
#include <confirm.h>
#include <sch_edit_frame.h>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>


namespace
{
bool isValidBusName( const wxString& aName )
{
    return aName.find_first_of( wxT( " \t{}[]" ) ) == wxString::npos;
}
}


DIALOG_CREATE_BUS_LABEL::DIALOG_CREATE_BUS_LABEL( SCH_EDIT_FRAME* aParent,
                                                  const BUS_LABEL_BUILDER& aBuilder ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "Create Bus Label" ) ),
        m_builder( aBuilder )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    wxBoxSizer* nameSizer = new wxBoxSizer( wxHORIZONTAL );
    nameSizer->Add( new wxStaticText( this, wxID_ANY, _( "Bus name (optional):" ) ), 0,
                    wxALIGN_CENTER_VERTICAL | wxRIGHT, 5 );
    m_name = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition,
                             FromDIP( wxSize( 160, -1 ) ) );
    m_name->SetHint( _( "none" ) );
    OptOut( m_name );       // each bus gets its own name
    nameSizer->Add( m_name, 1, wxALIGN_CENTER_VERTICAL );
    mainSizer->Add( nameSizer, 0, wxEXPAND | wxALL, 10 );

    m_preview = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_preview->SetFont( m_preview->GetFont().Bold() );
    mainSizer->Add( m_preview, 0, wxEXPAND | wxLEFT | wxRIGHT, 10 );

    m_renameNets = new wxCheckBox( this, wxID_ANY, wxEmptyString );
    m_renameNets->SetValue( true );
    OptOut( m_renameNets );
    mainSizer->Add( m_renameNets, 0, wxEXPAND | wxALL, 10 );

    m_error = new wxStaticText( this, wxID_ANY, wxEmptyString );
    m_error->SetForegroundColour( wxColour( 200, 120, 0 ) );
    mainSizer->Add( m_error, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10 );

    wxStdDialogButtonSizer* sdb = new wxStdDialogButtonSizer();
    m_okButton = new wxButton( this, wxID_OK, _( "Place Label" ) );
    sdb->AddButton( m_okButton );
    sdb->AddButton( new wxButton( this, wxID_CANCEL ) );
    sdb->Realize();
    mainSizer->Add( sdb, 0, wxEXPAND | wxALL, 5 );

    m_name->Bind( wxEVT_TEXT, [this]( wxCommandEvent& ) { update(); } );

    SetSizer( mainSizer );
    update();
    SetInitialFocus( m_name );
    finishDialogSettings();
}


wxString DIALOG_CREATE_BUS_LABEL::GetBusName() const
{
    return m_name->GetValue().Strip( wxString::both );
}


bool DIALOG_CREATE_BUS_LABEL::GetRenameNets() const
{
    return !GetBusName().IsEmpty() && m_renameNets->GetValue();
}


void DIALOG_CREATE_BUS_LABEL::update()
{
    wxString name = GetBusName();
    bool     validName = isValidBusName( name );
    wxString label = validName ? m_builder.GetLabel( name ) : wxString();
    wxString error;

    if( !validName )
        error = _( "A bus name cannot contain spaces, braces or brackets." );
    else if( label.IsEmpty() )
        error = _( "These nets cannot be described by a bus label." );

    m_preview->SetLabel( wxString::Format( _( "Label: %s" ),
                                           label.IsEmpty() ? wxString( wxT( "-" ) ) : label ) );

    m_renameNets->SetLabel( wxString::Format( _( "Rename the selected nets to %s.<member> "
                                                 "(keeps them connected to the bus)" ),
                                              name.IsEmpty() || !validName
                                                      ? wxString( _( "NAME" ) ) : name ) );
    m_renameNets->Enable( !name.IsEmpty() && validName );

    m_error->SetLabel( error );
    m_error->Show( !error.IsEmpty() );
    m_okButton->Enable( error.IsEmpty() );

    // Grow to fit longer text, but never shrink while typing.
    wxSize size = GetSize();
    Layout();
    Fit();
    SetSize( std::max( size.x, GetSize().x ), GetSize().y );
}


bool DIALOG_CREATE_BUS_LABEL::TransferDataFromWindow()
{
    wxString name = GetBusName();

    if( !isValidBusName( name ) )
    {
        DisplayErrorMessage( this, _( "A bus name cannot contain spaces, braces or brackets." ) );
        m_name->SetFocus();
        return false;
    }

    if( m_builder.GetLabel( name ).IsEmpty() )
    {
        DisplayErrorMessage( this, _( "These nets cannot be described by a bus label." ) );
        return false;
    }

    return true;
}
