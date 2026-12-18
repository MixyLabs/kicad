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

#include <bus_refactor.h>

#include <map>
#include <set>

#include <project/net_settings.h>
#include <sch_commit.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <schematic.h>
#include <bus_alias.h>
#include <sch_label.h>
#include <sch_sheet_pin.h>
#include <string_utils.h>


namespace
{
wxString fullMemberName( const wxString& aPrefix, const wxString& aMember )
{
    return aPrefix.IsEmpty() ? aMember : aPrefix + wxS( "." ) + aMember;
}


bool parseGroup( const wxString& aText, wxString* aPrefix, std::vector<wxString>* aMembers )
{
    return SCH_CONNECTION::IsBusLabel( aText )
           && NET_SETTINGS::ParseBusGroup( aText, aPrefix, aMembers );
}


bool isVector( const wxString& aText )
{
    wxString              name;
    std::vector<wxString> bits;
    return NET_SETTINGS::ParseBusVector( aText, &name, &bits );
}


/// The nets carried by one group member: its bits for a vector (OE[1..2] -> OE1 OE2),
/// otherwise the member itself.
std::vector<wxString> expandBits( const wxString& aMember )
{
    wxString              name;
    std::vector<wxString> bits;

    if( NET_SETTINGS::ParseBusVector( aMember, &name, &bits ) )
        return bits;

    return { aMember };
}
}


BUS_SIGNATURE_CHANGER::BUS_SIGNATURE_CHANGER( SCH_EDIT_FRAME* aFrame ) :
        m_frame( aFrame )
{
}


wxString BUS_SIGNATURE_CHANGER::BuildText( const wxString& aPrefix,
                                           const std::vector<wxString>& aMembers )
{
    wxString text = EscapeString( aPrefix, CTX_NETNAME ) + wxS( "{" );

    for( size_t ii = 0; ii < aMembers.size(); ++ii )
    {
        if( ii )
            text += wxS( " " );

        text += EscapeString( aMembers[ii], CTX_NETNAME );
    }

    return text + wxS( "}" );
}


wxString BUS_SIGNATURE_CHANGER::NewBusText( const wxString& aPrefix,
                                            const std::vector<wxString>& aMembers ) const
{
    if( m_isVector && aPrefix.IsEmpty() && aMembers.size() == 1 )
    {
        wxString member = EscapeString( aMembers[0], CTX_NETNAME );

        if( isVector( member ) )
            return member;
    }

    return BuildText( aPrefix, aMembers );
}


bool BUS_SIGNATURE_CHANGER::Collect( SCH_CONNECTION* aBusConnection, const wxString& aLocalName,
                                     wxString* aError )
{
    m_busLabels = std::make_unique<NET_RENAMER>( m_frame );
    m_busText.Clear();
    m_isVector = false;

    if( !m_busLabels->Collect( aBusConnection->Name(), aLocalName ) )
    {
        *aError = _( "Bus not found in the connection graph." );
        return false;
    }

    // Find the group definition on one of the bus's labels
    wxString              prefix;
    std::vector<wxString> members;

    // Bus aliases ({SD_CTRL}) are defined in Schematic Setup, not on labels
    for( const NET_NAME_OCCURRENCE& occ : m_busLabels->Occurrences() )
    {
        if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER || occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL )
            continue;

        wxString              aliasPrefix;
        std::vector<wxString> aliasMembers;
        bool                  usesAlias = false;

        if( parseGroup( occ.oldText, &aliasPrefix, &aliasMembers ) )
        {
            for( const wxString& member : aliasMembers )
                usesAlias |= m_frame->Schematic().GetBusAlias( UnescapeString( member ) ) != nullptr;
        }

        if( usesAlias )
        {
            *aError = wxString::Format( _( "%s uses a bus alias; edit alias members in "
                                           "Schematic Setup > Bus Alias Definitions." ),
                                        UnescapeString( occ.oldText ) );
            return false;
        }
    }

    // Prefer the spelling on the user's sheet, then any other; a group over a plain vector
    // bus (which is edited as a group with a single vector member).
    const wxString& localName = m_busLabels->GetShortName();

    for( int pass = 0; pass < 4 && m_busText.IsEmpty(); ++pass )
    {
        bool localOnly = pass == 0 || pass == 1;
        bool wantGroup = pass == 0 || pass == 2;

        for( const NET_NAME_OCCURRENCE& occ : m_busLabels->Occurrences() )
        {
            if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER
                    || occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL )
            {
                continue;
            }

            if( localOnly && occ.oldText != localName )
                continue;

            if( wantGroup && parseGroup( occ.oldText, &prefix, &members ) )
            {
                m_busText = occ.oldText;
                break;
            }
            else if( !wantGroup && isVector( occ.oldText ) )
            {
                m_busText = occ.oldText;
                m_isVector = true;
                prefix.Clear();
                members = { occ.oldText };
                break;
            }
        }
    }

    if( m_busText.IsEmpty() )
    {
        *aError = _( "Only bus groups such as {SIG1 SIG2} or USB{DP DM} and vector buses such "
                     "as D[0..7] can be edited.  Bus aliases are not supported." );
        return false;
    }

    m_prefix = UnescapeString( prefix );
    m_members.clear();

    for( const wxString& member : members )
        m_members.push_back( UnescapeString( member ) );

    // Collect each member net now, while the connection graph still describes the old bus.
    // Vector members carry one net per bit.
    std::vector<std::shared_ptr<SCH_CONNECTION>> leaves;

    for( const std::shared_ptr<SCH_CONNECTION>& conn : aBusConnection->AllMembers() )
    {
        if( !conn->IsBus() )
            leaves.push_back( conn );
    }

    m_memberNets.clear();

    for( const wxString& member : members )
    {
        std::vector<std::unique_ptr<NET_RENAMER>> bitNets;

        for( const wxString& bit : expandBits( member ) )
        {
            wxString                     full = fullMemberName( prefix, bit );
            std::unique_ptr<NET_RENAMER> renamer;

            for( const std::shared_ptr<SCH_CONNECTION>& leaf : leaves )
            {
                if( leaf->LocalName() == full || leaf->Name().AfterLast( '/' ) == full )
                {
                    renamer = std::make_unique<NET_RENAMER>( m_frame );

                    // The member's net may be named after another sheet (A0 here, A_BUF0
                    // there); the labels to follow are the ones spelling this bus's member.
                    if( !renamer->Collect( leaf->Name(), full, false ) )
                        renamer.reset();

                    break;
                }
            }

            bitNets.push_back( std::move( renamer ) );
        }

        m_memberNets.push_back( std::move( bitNets ) );
    }

    return true;
}


std::vector<LABEL_EDIT> BUS_SIGNATURE_CHANGER::Plan( const wxString& aPrefix,
                                                     const std::vector<BUS_SIGNATURE_MEMBER>& aMembers,
                                                     bool aRenameMemberNets,
                                                     wxArrayString* aWarnings ) const
{
    std::vector<LABEL_EDIT>       edits;
    std::set<SCH_LABEL_BASE*>     busLabelItems;
    std::vector<wxString>         newNames;

    for( const BUS_SIGNATURE_MEMBER& member : aMembers )
        newNames.push_back( member.name );

    wxString newText = NewBusText( aPrefix, newNames );

    auto makeEdit =
            [&]( const NET_NAME_OCCURRENCE& aOcc, const wxString& aNewText )
            {
                LABEL_EDIT edit;
                edit.label = static_cast<SCH_LABEL_BASE*>( aOcc.item );
                edit.screen = aOcc.screen;
                edit.sheet = aOcc.sheet;
                edit.kind = aOcc.KindName();
                edit.oldText = aOcc.oldText;
                edit.newText = aNewText;
                edit.note = aOcc.note;
                edit.renamable = aOcc.renamable && !aNewText.IsEmpty();
                edit.linkGroup = aOcc.linkGroup;
                return edit;
            };

    // 1. The bus labels themselves (and linked hierarchical labels / sheet pins)
    wxString              oldPrefix;
    std::vector<wxString> oldMembers;
    parseGroup( m_busText, &oldPrefix, &oldMembers );

    auto spellsThisBus =
            [&]( const wxString& aText )
            {
                if( m_isVector )
                    return aText == m_busText;

                wxString              prefix;
                std::vector<wxString> members;

                return parseGroup( aText, &prefix, &members ) && prefix == oldPrefix
                       && members == oldMembers;
            };

    for( const NET_NAME_OCCURRENCE& occ : m_busLabels->Occurrences() )
    {
        if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER || occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL )
            continue;

        // Linked hierarchical labels/pins may be spelled differently; only rewrite the ones
        // spelling this exact bus.
        if( !spellsThisBus( occ.oldText ) )
            continue;

        if( busLabelItems.insert( static_cast<SCH_LABEL_BASE*>( occ.item ) ).second )
            edits.push_back( makeEdit( occ, newText ) );
    }

    // 2. Member nets whose full name changes
    std::set<int> kept;

    for( const BUS_SIGNATURE_MEMBER& member : aMembers )
    {
        if( member.origIndex >= 0 )
            kept.insert( member.origIndex );
    }

    for( size_t ii = 0; ii < m_members.size(); ++ii )
    {
        if( !kept.count( (int) ii ) )
        {
            aWarnings->Add( wxString::Format( _( "'%s' is removed; wires labelled with it will no "
                                                 "longer connect to the bus." ),
                                              fullMemberName( m_prefix, m_members[ii] ) ) );
        }
    }

    wxString escOldPrefix = EscapeString( m_prefix, CTX_NETNAME );
    wxString escNewPrefix = EscapeString( aPrefix, CTX_NETNAME );

    for( const BUS_SIGNATURE_MEMBER& member : aMembers )
    {
        if( member.origIndex < 0 || member.origIndex >= (int) m_members.size() )
            continue;

        std::vector<wxString> oldBits = expandBits( EscapeString( m_members[member.origIndex], CTX_NETNAME ) );
        std::vector<wxString> newBits = expandBits( EscapeString( member.name, CTX_NETNAME ) );

        if( newBits.size() < oldBits.size() )
        {
            wxString dropped;

            for( size_t bit = newBits.size(); bit < oldBits.size(); ++bit )
                dropped += ( dropped.IsEmpty() ? wxString() : wxString( wxS( ", " ) ) )
                           + UnescapeString( fullMemberName( escOldPrefix, oldBits[bit] ) );

            aWarnings->Add( wxString::Format( _( "%s no longer belong to the bus; their labels "
                                                 "are left unchanged." ),
                                              dropped ) );
        }
    }

    if( !aRenameMemberNets )
        return edits;

    // Other bus labels carrying a changed member are rewritten member by member, matching
    // against their original text so that swapped names don't collide.
    struct OTHER_BUS
    {
        size_t                editIndex;
        bool                  vector;
        wxString              prefix;
        std::vector<wxString> orig;
        std::vector<wxString> current;
        std::set<wxString>    notes;
    };

    std::set<SCH_LABEL_BASE*>             seenLabels;
    std::map<SCH_LABEL_BASE*, OTHER_BUS>  otherBuses;
    int                                   groupBase = 0;

    auto rewriteOtherBus =
            [&]( const NET_NAME_OCCURRENCE& aOcc, const wxString& aOldFull, const wxString& aNewFull )
            {
                SCH_LABEL_BASE* label = static_cast<SCH_LABEL_BASE*>( aOcc.item );
                auto            it = otherBuses.find( label );

                if( it == otherBuses.end() )
                {
                    OTHER_BUS bus;

                    if( parseGroup( aOcc.oldText, &bus.prefix, &bus.orig ) )
                        bus.vector = false;
                    else if( isVector( aOcc.oldText ) )
                    {
                        bus.vector = true;
                        bus.orig = { aOcc.oldText };
                    }
                    else
                        return;

                    bus.current = bus.orig;
                    bus.editIndex = edits.size();
                    edits.push_back( makeEdit( aOcc, aOcc.oldText ) );
                    it = otherBuses.emplace( label, bus ).first;
                }

                OTHER_BUS& bus = it->second;
                bool       found = false;

                for( size_t ii = 0; ii < bus.orig.size(); ++ii )
                {
                    if( fullMemberName( bus.prefix, bus.orig[ii] ) != aOldFull )
                        continue;

                    wxString token = aNewFull;

                    if( !bus.prefix.IsEmpty() && !aNewFull.StartsWith( bus.prefix + wxS( "." ), &token ) )
                        token.Clear();

                    if( !token.IsEmpty() )
                    {
                        bus.current[ii] = token;
                        found = true;
                        bus.notes.insert( wxString::Format( _( "Member %s -> %s" ),
                                                            UnescapeString( aOldFull ),
                                                            UnescapeString( aNewFull ) ) );
                    }
                }

                if( !found )
                {
                    bus.notes.insert( wxString::Format( _( "Carries %s under another spelling; "
                                                           "edit it by hand" ),
                                                        UnescapeString( aOldFull ) ) );
                }

                LABEL_EDIT& edit = edits[bus.editIndex];

                if( bus.vector )
                {
                    edit.newText = bus.current[0];
                }
                else
                {
                    edit.newText = bus.prefix + wxS( "{" );

                    for( size_t ii = 0; ii < bus.current.size(); ++ii )
                        edit.newText += ( ii ? wxS( " " ) : wxS( "" ) ) + bus.current[ii];

                    edit.newText += wxS( "}" );
                }

                // Text with variables can't be rewritten safely
                wxString shown = label->GetShownText( &aOcc.sheet, false );
                edit.renamable = edit.newText != edit.oldText && aOcc.oldText == shown;

                edit.note.Clear();

                for( const wxString& note : bus.notes )
                    edit.note += ( edit.note.IsEmpty() ? wxString() : wxString( wxS( "; " ) ) ) + note;
            };

    for( const BUS_SIGNATURE_MEMBER& member : aMembers )
    {
        if( member.origIndex < 0 || member.origIndex >= (int) m_memberNets.size() )
            continue;

        wxString oldTok = EscapeString( m_members[member.origIndex], CTX_NETNAME );
        wxString newTok = EscapeString( member.name, CTX_NETNAME );
        wxString oldFull = fullMemberName( escOldPrefix, oldTok );
        wxString newFull = fullMemberName( escNewPrefix, newTok );

        if( oldFull == newFull )
            continue;

        std::vector<wxString> oldBits = expandBits( oldTok );
        std::vector<wxString> newBits = expandBits( newTok );
        const auto&           bitNets = m_memberNets[member.origIndex];

        for( size_t bit = 0; bit < bitNets.size() && bit < oldBits.size(); ++bit )
        {
            groupBase += 1000;

            if( !bitNets[bit] )
                continue;

            wxString oldBitFull = fullMemberName( escOldPrefix, oldBits[bit] );
            wxString newBitFull = bit < newBits.size() ? fullMemberName( escNewPrefix, newBits[bit] )
                                                       : wxString();

            for( const NET_NAME_OCCURRENCE& occ : bitNets[bit]->Occurrences() )
            {
                if( occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL )
                    continue;

                SCH_LABEL_BASE* label = static_cast<SCH_LABEL_BASE*>( occ.item );

                // Our own bus labels are already rewritten above
                if( busLabelItems.count( label ) )
                    continue;

                if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER )
                {
                    // Another bus carrying this member: rewrite the whole member there
                    rewriteOtherBus( occ, oldFull, newFull );
                    continue;
                }

                if( !occ.matchesName || newBitFull.IsEmpty() || !seenLabels.insert( label ).second )
                    continue;

                LABEL_EDIT edit = makeEdit( occ, occ.NewText( UnescapeString( newBitFull ) ) );
                edit.note = wxString::Format( _( "Member %s -> %s" ), UnescapeString( oldBitFull ),
                                              UnescapeString( newBitFull ) )
                            + ( occ.note.IsEmpty() ? wxString() : wxS( "; " ) + occ.note );

                // Link groups are per renamer; keep them distinct from the bus's groups.
                if( edit.linkGroup >= 0 )
                    edit.linkGroup += groupBase;

                edits.push_back( edit );
            }
        }
    }

    return edits;
}


int BUS_SIGNATURE_CHANGER::Apply( const std::vector<LABEL_EDIT>& aEdits,
                                  const std::vector<bool>& aEnabled )
{
    SCH_COMMIT commit( m_frame );
    int        changed = 0;

    for( size_t ii = 0; ii < aEdits.size() && ii < aEnabled.size(); ++ii )
    {
        const LABEL_EDIT& edit = aEdits[ii];

        if( !aEnabled[ii] || !edit.renamable || edit.newText == edit.oldText )
            continue;

        if( edit.label->Type() == SCH_SHEET_PIN_T )
            commit.Modify( edit.label->GetParent(), edit.screen );
        else
            commit.Modify( edit.label, edit.screen );

        edit.label->SetText( edit.newText );
        ++changed;
    }

    if( changed )
        commit.Push( _( "Change Bus Signature" ) );

    return changed;
}
