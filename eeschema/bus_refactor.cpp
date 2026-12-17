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


bool BUS_SIGNATURE_CHANGER::Collect( SCH_CONNECTION* aBusConnection, wxString* aError )
{
    m_busLabels = std::make_unique<NET_RENAMER>( m_frame );

    if( !m_busLabels->Collect( aBusConnection->Name() ) )
    {
        *aError = _( "Bus not found in the connection graph." );
        return false;
    }

    // Find the group definition on one of the bus's labels
    wxString              prefix;
    std::vector<wxString> members;

    for( const NET_NAME_OCCURRENCE& occ : m_busLabels->Occurrences() )
    {
        if( occ.kind != NET_NAME_OCCURRENCE::BUS_MEMBER && parseGroup( occ.oldText, &prefix, &members ) )
        {
            m_busText = occ.oldText;
            break;
        }
    }

    if( m_busText.IsEmpty() )
    {
        *aError = _( "Only bus groups such as {SIG1 SIG2} or USB{DP DM} can be edited.  Vector "
                     "buses (D[0..7]) and aliases are not supported." );
        return false;
    }

    m_prefix = UnescapeString( prefix );
    m_members.clear();

    for( const wxString& member : members )
        m_members.push_back( UnescapeString( member ) );

    // Collect each member net now, while the connection graph still describes the old bus.
    m_memberNets.clear();

    for( const wxString& member : members )
    {
        wxString                     full = fullMemberName( prefix, member );
        std::unique_ptr<NET_RENAMER> renamer;

        for( const std::shared_ptr<SCH_CONNECTION>& memberConn : aBusConnection->Members() )
        {
            if( memberConn->IsBus() )
                continue;

            if( memberConn->LocalName() == full || memberConn->Name().AfterLast( '/' ) == full )
            {
                renamer = std::make_unique<NET_RENAMER>( m_frame );

                if( !renamer->Collect( memberConn->Name() ) )
                    renamer.reset();

                break;
            }
        }

        m_memberNets.push_back( std::move( renamer ) );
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

    wxString newText = BuildText( aPrefix, newNames );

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

    for( const NET_NAME_OCCURRENCE& occ : m_busLabels->Occurrences() )
    {
        if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER || occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL )
            continue;

        wxString              prefix;
        std::vector<wxString> members;

        // Linked hierarchical labels/pins may be spelled differently; only rewrite the ones
        // spelling this exact bus.
        if( !parseGroup( occ.oldText, &prefix, &members ) || prefix != oldPrefix
                || members != oldMembers )
        {
            continue;
        }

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

    if( !aRenameMemberNets )
        return edits;

    std::set<SCH_LABEL_BASE*>         seenLabels;
    std::map<SCH_LABEL_BASE*, size_t> otherBusEdits;   // other bus labels sharing members

    for( const BUS_SIGNATURE_MEMBER& member : aMembers )
    {
        if( member.origIndex < 0 || member.origIndex >= (int) m_memberNets.size() )
            continue;

        wxString oldFull = fullMemberName( m_prefix, m_members[member.origIndex] );
        wxString newFull = fullMemberName( aPrefix, member.name );

        if( oldFull == newFull || !m_memberNets[member.origIndex] )
            continue;

        for( const NET_NAME_OCCURRENCE& occ : m_memberNets[member.origIndex]->Occurrences() )
        {
            if( occ.kind == NET_NAME_OCCURRENCE::POWER_SYMBOL || !occ.matchesName )
                continue;

            SCH_LABEL_BASE* label = static_cast<SCH_LABEL_BASE*>( occ.item );

            // Our own bus labels are already rewritten above
            if( busLabelItems.count( label ) )
                continue;

            if( occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER )
            {
                auto it = otherBusEdits.find( label );

                if( it != otherBusEdits.end() )
                {
                    // Several members of this other bus change; accumulate them.
                    LABEL_EDIT&           edit = edits[it->second];
                    wxString              prefix;
                    std::vector<wxString> members;

                    if( parseGroup( edit.newText, &prefix, &members ) )
                    {
                        NET_NAME_OCCURRENCE merged = occ;
                        merged.busMembers = members;
                        wxString text = merged.NewText( newFull );

                        if( !text.IsEmpty() )
                            edit.newText = text;
                    }

                    continue;
                }

                otherBusEdits[label] = edits.size();
            }
            else if( !seenLabels.insert( label ).second )
            {
                continue;
            }

            LABEL_EDIT edit = makeEdit( occ, occ.NewText( newFull ) );
            edit.note = wxString::Format( _( "Member %s -> %s" ), oldFull, newFull )
                        + ( occ.note.IsEmpty() ? wxString() : wxS( "; " ) + occ.note );

            // Link groups are per renamer; keep them distinct from the bus's groups.
            if( edit.linkGroup >= 0 )
                edit.linkGroup += 1000 * ( member.origIndex + 1 );

            edits.push_back( edit );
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
