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

#ifndef BUS_LABEL_BUILDER_H
#define BUS_LABEL_BUILDER_H

#include <vector>

#include <wx/string.h>


/**
 * Builds the text of a bus label whose members are a given list of net names.
 *
 * Works on unescaped net names (as the user reads them) and produces unescaped label text:
 *  - a "PREFIX." shared by every name becomes a named group:  DUT.TMS DUT.TDO -> DUT{TMS TDO}
 *  - consecutive numbered names become a vector:              D0 .. D7 -> D[0..7]
 *  - several of them form an unnamed group:                   TX1 TX2 RX1 RX2 -> {TX[1..2] RX[1..2]}
 *
 * Every result is expanded again with KiCad's own bus parser and must give back exactly the
 * given nets; anything that does not survive that round trip is written out member by member.
 */
class BUS_LABEL_BUILDER
{
public:
    /// @param aNetNames the member nets, in the order they should appear; duplicates are dropped.
    explicit BUS_LABEL_BUILDER( const std::vector<wxString>& aNetNames );

    /// The "PREFIX" shared by every net as "PREFIX.member", or empty.
    const wxString& GetCommonPrefix() const { return m_commonPrefix; }

    /**
     * The label text.  @a aBusName names the group when the nets share no common prefix
     * (it is ignored otherwise); member nets of a named group are called BUSNAME.member.
     * Returns an empty string if no label can describe the nets.
     */
    wxString GetLabel( const wxString& aBusName = wxEmptyString ) const;

    /// Expand a bus label into the full names of its member nets.  False if it isn't a bus.
    static bool ExpandLabel( const wxString& aLabel, std::vector<wxString>* aNetNames );

private:
    /// The group members (vectors or single names) describing m_members.
    std::vector<wxString> buildTokens( bool aCompact ) const;

    wxString format( const wxString& aBusName, const std::vector<wxString>& aTokens ) const;

    bool describes( const wxString& aLabel, const wxString& aBusName ) const;

    std::vector<wxString> m_netNames;       ///< unique, in order
    wxString              m_commonPrefix;
    std::vector<wxString> m_members;        ///< m_netNames without the common prefix
};

#endif // BUS_LABEL_BUILDER_H
