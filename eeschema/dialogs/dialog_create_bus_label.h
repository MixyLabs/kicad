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

#ifndef DIALOG_CREATE_BUS_LABEL_H
#define DIALOG_CREATE_BUS_LABEL_H

#include <dialog_shim.h>

class BUS_LABEL_BUILDER;
class SCH_EDIT_FRAME;
class wxButton;
class wxCheckBox;
class wxStaticText;
class wxTextCtrl;


/// Asks for an optional bus name when the selected nets share no "PREFIX." of their own.
class DIALOG_CREATE_BUS_LABEL : public DIALOG_SHIM
{
public:
    DIALOG_CREATE_BUS_LABEL( SCH_EDIT_FRAME* aParent, const BUS_LABEL_BUILDER& aBuilder );

    /// Empty for an unnamed bus.
    wxString GetBusName() const;

    /// Rename the member nets to BUSNAME.member so they stay connected to the named bus.
    bool GetRenameNets() const;

    bool TransferDataFromWindow() override;

private:
    void update();

    const BUS_LABEL_BUILDER& m_builder;
    wxTextCtrl*              m_name;
    wxStaticText*            m_preview;
    wxCheckBox*              m_renameNets;
    wxStaticText*            m_error;
    wxButton*                m_okButton;
};

#endif // DIALOG_CREATE_BUS_LABEL_H
