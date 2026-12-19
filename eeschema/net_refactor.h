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

#ifndef NET_REFACTOR_H
#define NET_REFACTOR_H

#include <vector>

#include <wx/string.h>

#include <sch_sheet_path.h>

class SCH_COMMIT;
class SCH_EDIT_FRAME;
class SCH_ITEM;
class SCH_SCREEN;


/**
 * One place where a net's name is written down: a label, a sheet pin, a member of a bus
 * label, or (not renamable here) a power symbol.
 */
struct NET_NAME_OCCURRENCE
{
    enum KIND
    {
        LOCAL_LABEL,
        GLOBAL_LABEL,
        HIER_LABEL,
        SHEET_PIN,
        BUS_MEMBER,
        POWER_SYMBOL
    };

    KIND           kind;
    SCH_ITEM*      item;
    SCH_SCREEN*    screen;           ///< Screen holding the item (or its parent sheet)
    SCH_SHEET_PATH sheet;            ///< A sheet instance showing it (for display)
    wxString       oldText;          ///< Raw label text
    bool           matchesName;      ///< Text is the net's own name (selected by default)
    bool           renamable;
    wxString       note;             ///< Why it can't be renamed, or what else changes
    int            linkGroup;        ///< Occurrences that must change together (-1 = none)

    // BUS_MEMBER only
    wxString              busPrefix;
    std::vector<wxString> busMembers;
    int                   memberIndex;

    /// The text the item gets for \a aNewShortName (escaped); empty when not applicable.
    wxString NewText( const wxString& aNewShortName ) const;

    wxString KindName() const;
};


/**
 * Finds every label, sheet pin and bus label member that names a net, across the whole
 * hierarchy, by following the connection graph (the same nets highlighting shows), and
 * renames the selected ones in a single undoable commit.
 */
class NET_RENAMER
{
public:
    NET_RENAMER( SCH_EDIT_FRAME* aFrame );

    /**
     * @param aNetName full connection name, e.g. "/power/VBUS"
     * @param aPreferredName name as written on the label the user picked (escaped).  A net
     *                       can carry several names across the hierarchy (a hierarchical
     *                       label and the differently named net it connects to); this one
     *                       decides which labels are ticked.  Empty: the net's own name.
     * @param aFallback      if no renamable label carries \a aPreferredName, use the net's own
     *                       name instead (otherwise nothing is ticked).
     * @return false if the net has no subgraphs
     */
    bool Collect( const wxString& aNetName, const wxString& aPreferredName = wxEmptyString,
                  bool aFallback = true );

    const wxString& GetNetName() const { return m_netName; }

    /// Name as written on its labels (escaped), e.g. "VBUS"
    const wxString& GetShortName() const { return m_shortName; }

    std::vector<NET_NAME_OCCURRENCE>& Occurrences() { return m_occurrences; }

    /// True if another net already uses \a aNewShortName on one of this net's sheets.
    bool WouldMerge( const wxString& aNewShortName ) const;

    /// Bus aliases listing the net as a member (alias definitions are not renamed).
    const std::vector<wxString>& GetAliases() const { return m_aliases; }

    /**
     * Rename the occurrences flagged in \a aEnabled to \a aNewShortName (unescaped).
     * @param aCommit if given, the changes are added to it and left for the caller to push.
     * @return number of items changed
     */
    int Apply( const wxString& aNewShortName, const std::vector<bool>& aEnabled,
               SCH_COMMIT* aCommit = nullptr );

private:
    void addLabel( SCH_ITEM* aItem, const SCH_SHEET_PATH& aSheet );
    void addBusLabels( const SCH_SHEET_PATH& aSheet );
    void linkHierarchy();
    bool contains( const SCH_ITEM* aItem ) const;
    bool containsBusMember( const SCH_ITEM* aItem ) const;

    SCH_EDIT_FRAME*                  m_frame;
    wxString                         m_netName;
    wxString                         m_shortName;
    std::vector<NET_NAME_OCCURRENCE> m_occurrences;
    std::vector<SCH_SHEET_PATH>      m_sheets;
    std::vector<wxString>            m_aliases;
};

#endif // NET_REFACTOR_H
