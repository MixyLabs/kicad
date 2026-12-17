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

#ifndef DIALOG_BUS_SIGNATURE_H
#define DIALOG_BUS_SIGNATURE_H

#include <set>
#include <vector>

#include <bus_refactor.h>
#include <dialog_shim.h>
#include <wx/treelist.h>

class SCH_EDIT_FRAME;
class wxCheckBox;
class wxListBox;
class wxStaticText;
class wxTextCtrl;


/**
 * IntelliJ-style "Change Signature" for a bus group: edit the prefix and member list
 * (add / remove / rename / reorder) and preview every label that changes.
 */
class DIALOG_BUS_SIGNATURE : public DIALOG_SHIM
{
public:
    DIALOG_BUS_SIGNATURE( SCH_EDIT_FRAME* aParent, BUS_SIGNATURE_CHANGER& aChanger );

    const std::vector<LABEL_EDIT>& GetEdits() const { return m_edits; }
    std::vector<bool>              GetEnabled() const;

private:
    void refreshMembers( int aSelect );
    void replan();
    void onAdd( wxCommandEvent& aEvent );
    void onRemove( wxCommandEvent& aEvent );
    void onRename( wxCommandEvent& aEvent );
    void onMove( int aDelta );
    void onItemChecked( wxTreeListEvent& aEvent );
    bool askName( const wxString& aTitle, wxString& aName );

    BUS_SIGNATURE_CHANGER&            m_changer;
    std::vector<BUS_SIGNATURE_MEMBER> m_members;
    std::vector<LABEL_EDIT>           m_edits;
    std::vector<wxTreeListItem>       m_rows;
    std::set<SCH_LABEL_BASE*>         m_unchecked;

    wxTextCtrl*     m_prefix;
    wxListBox*      m_memberList;
    wxCheckBox*     m_renameMembers;
    wxStaticText*   m_signature;
    wxStaticText*   m_warnings;
    wxTreeListCtrl* m_tree;
};

#endif // DIALOG_BUS_SIGNATURE_H
