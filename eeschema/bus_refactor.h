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

#ifndef BUS_REFACTOR_H
#define BUS_REFACTOR_H

#include <memory>
#include <vector>

#include <wx/arrstr.h>
#include <wx/string.h>

#include <net_refactor.h>
#include <sch_sheet_path.h>

class SCH_CONNECTION;
class SCH_EDIT_FRAME;
class SCH_LABEL_BASE;
class SCH_SCREEN;


/// One text change planned by a schematic refactoring.
struct LABEL_EDIT
{
    SCH_LABEL_BASE* label;
    SCH_SCREEN*     screen;
    SCH_SHEET_PATH  sheet;
    wxString        kind;
    wxString        oldText;
    wxString        newText;
    wxString        note;
    bool            renamable;
    int             linkGroup;      ///< Edits that must be applied together (-1 = none)
};


/// A member in the edited signature; origIndex is -1 for members added in the dialog.
struct BUS_SIGNATURE_MEMBER
{
    wxString name;      // unescaped
    int      origIndex;
};


/**
 * "Change Signature" for bus groups such as {SIG1 SIG2} or USB{DP DM} and vector buses such
 * as D[0..7]: reorder, add, remove or rename members and change the prefix.  Vector members
 * are renamed bit by bit (OE[1..2] -> XY[1..2] renames OE1 -> XY1 and OE2 -> XY2).  Every label carrying the bus is rewritten, and
 * the labels of member nets follow their new names (e.g. SIG1 -> CH1.SIG1 when wrapping in
 * a CH1 prefix) so connectivity is preserved.
 */
class BUS_SIGNATURE_CHANGER
{
public:
    BUS_SIGNATURE_CHANGER( SCH_EDIT_FRAME* aFrame );

    /**
     * @param aLocalName the bus text as written on the sheet the user works on; picks the bus
     *                   definition when the bus is known under several names.
     */
    bool Collect( SCH_CONNECTION* aBusConnection, const wxString& aLocalName, wxString* aError );

    const wxString&              GetPrefix() const { return m_prefix; }    // unescaped
    const std::vector<wxString>& GetMembers() const { return m_members; }  // unescaped
    wxString                     GetBusText() const { return m_busText; }

    static wxString BuildText( const wxString& aPrefix, const std::vector<wxString>& aMembers );

    /// Text of the edited bus; a plain vector bus (D[0..7]) stays a vector when only its
    /// name or range changes.
    wxString NewBusText( const wxString& aPrefix, const std::vector<wxString>& aMembers ) const;

    bool IsVectorBus() const { return m_isVector; }

    std::vector<LABEL_EDIT> Plan( const wxString& aPrefix,
                                  const std::vector<BUS_SIGNATURE_MEMBER>& aMembers,
                                  bool aRenameMemberNets, wxArrayString* aWarnings ) const;

    int Apply( const std::vector<LABEL_EDIT>& aEdits, const std::vector<bool>& aEnabled );

private:
    SCH_EDIT_FRAME*                           m_frame;
    wxString                                  m_busText;    // raw text of the driving label
    wxString                                  m_prefix;
    std::vector<wxString>                     m_members;
    std::unique_ptr<NET_RENAMER>              m_busLabels;
    bool                                      m_isVector = false;

    /// Per original member: one renamer per net (one for a plain member, one per bit for a
    /// vector member such as OE[1..2]).  Entries may be null when a net isn't found.
    std::vector<std::vector<std::unique_ptr<NET_RENAMER>>> m_memberNets;
};

#endif // BUS_REFACTOR_H
