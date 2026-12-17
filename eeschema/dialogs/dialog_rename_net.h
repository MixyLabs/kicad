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

#ifndef DIALOG_RENAME_NET_H
#define DIALOG_RENAME_NET_H

#include <vector>

#include <dialog_shim.h>
#include <wx/treelist.h>

class NET_RENAMER;
class SCH_EDIT_FRAME;
class wxStaticText;
class wxTextCtrl;


/**
 * Rename Net with a refactoring-style preview: every label, sheet pin and bus member that
 * names the net, grouped by sheet, each with a checkbox.
 */
class DIALOG_RENAME_NET : public DIALOG_SHIM
{
public:
    DIALOG_RENAME_NET( SCH_EDIT_FRAME* aParent, NET_RENAMER& aRenamer );

    wxString          GetNewName() const;
    std::vector<bool> GetEnabled() const { return m_enabled; }

private:
    void buildTree();
    void updatePreview();
    void setChecked( size_t aIndex, bool aChecked );
    void onNameChanged( wxCommandEvent& aEvent );
    void onItemChecked( wxTreeListEvent& aEvent );

    SCH_EDIT_FRAME*             m_frame;
    NET_RENAMER&                m_renamer;
    wxTextCtrl*                 m_newName;
    wxStaticText*               m_warning;
    wxTreeListCtrl*             m_tree;
    std::vector<wxTreeListItem> m_rows;      // per occurrence
    std::vector<bool>           m_enabled;   // per occurrence
};

#endif // DIALOG_RENAME_NET_H
