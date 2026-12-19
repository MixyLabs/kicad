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

#include <net_refactor.h>

#include <map>
#include <set>

#include <bus_alias.h>
#include <connection_graph.h>
#include <project/net_settings.h>
#include <sch_commit.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <sch_label.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet.h>
#include <sch_sheet_pin.h>
#include <sch_symbol.h>
#include <schematic.h>
#include <string_utils.h>


wxString NET_NAME_OCCURRENCE::NewText( const wxString& aNewShortName ) const
{
    wxString escaped = EscapeString( aNewShortName, CTX_NETNAME );

    switch( kind )
    {
    case POWER_SYMBOL:
        return wxEmptyString;

    case BUS_MEMBER:
    {
        wxString member = escaped;

        if( !busPrefix.IsEmpty() )
        {
            // Members of "USB{DP DM}" are the nets "USB.DP" and "USB.DM"
            if( !escaped.StartsWith( busPrefix + wxS( "." ), &member ) )
                return wxEmptyString;
        }

        if( member.IsEmpty() || memberIndex < 0 || memberIndex >= (int) busMembers.size() )
            return wxEmptyString;

        std::vector<wxString> members = busMembers;
        members[memberIndex] = member;

        wxString text = busPrefix + wxS( "{" );

        for( size_t ii = 0; ii < members.size(); ++ii )
        {
            if( ii )
                text += wxS( " " );

            text += members[ii];
        }

        return text + wxS( "}" );
    }

    default:
        return escaped;
    }
}


wxString NET_NAME_OCCURRENCE::KindName() const
{
    switch( kind )
    {
    case LOCAL_LABEL:  return _( "Label" );
    case GLOBAL_LABEL: return _( "Global label" );
    case HIER_LABEL:   return _( "Hierarchical label" );
    case SHEET_PIN:    return _( "Sheet pin" );
    case BUS_MEMBER:   return _( "Bus member" );
    case POWER_SYMBOL: return _( "Power symbol" );
    }

    return wxEmptyString;
}


NET_RENAMER::NET_RENAMER( SCH_EDIT_FRAME* aFrame ) :
        m_frame( aFrame )
{
}


bool NET_RENAMER::contains( const SCH_ITEM* aItem ) const
{
    for( const NET_NAME_OCCURRENCE& occ : m_occurrences )
    {
        if( occ.item == aItem && occ.kind != NET_NAME_OCCURRENCE::BUS_MEMBER )
            return true;
    }

    return false;
}


bool NET_RENAMER::containsBusMember( const SCH_ITEM* aItem ) const
{
    for( const NET_NAME_OCCURRENCE& occ : m_occurrences )
    {
        if( occ.item == aItem && occ.kind == NET_NAME_OCCURRENCE::BUS_MEMBER )
            return true;
    }

    return false;
}


bool NET_RENAMER::Collect( const wxString& aNetName, const wxString& aPreferredName,
                           bool aFallback )
{
    m_occurrences.clear();
    m_sheets.clear();
    m_aliases.clear();
    m_netName = aNetName;
    m_shortName = aPreferredName;

    CONNECTION_GRAPH* graph = m_frame->Schematic().ConnectionGraph();

    if( !graph )
        return false;

    const std::vector<CONNECTION_SUBGRAPH*>& subgraphs = graph->GetAllSubgraphs( aNetName );

    if( subgraphs.empty() )
        return false;

    // The net is named after its strongest driver, which is the last path component of the
    // net name (subgraphs on other sheets may know it under another name).
    if( m_shortName.IsEmpty() )
    {
        wxString last = aNetName.AfterLast( '/' );

        for( const CONNECTION_SUBGRAPH* sg : subgraphs )
        {
            const SCH_CONNECTION* conn = sg->GetDriverConnection();

            if( conn && conn->LocalName() == last )
            {
                m_shortName = last;
                break;
            }
        }
    }

    if( m_shortName.IsEmpty() )
    {
        for( const CONNECTION_SUBGRAPH* sg : subgraphs )
        {
            if( const SCH_CONNECTION* conn = sg->GetDriverConnection() )
            {
                m_shortName = conn->LocalName();

                if( !m_shortName.IsEmpty() )
                    break;
            }
        }
    }

    if( m_shortName.IsEmpty() )
        m_shortName = aNetName.AfterLast( '/' );

    wxString unescapedName = UnescapeString( m_shortName );

    for( const std::shared_ptr<BUS_ALIAS>& alias : m_frame->Schematic().GetAllBusAliases() )
    {
        for( const wxString& member : alias->Members() )
        {
            if( member == unescapedName || member == m_shortName )
            {
                m_aliases.push_back( alias->GetName() );
                break;
            }
        }
    }

    std::set<const SCH_SYMBOL*> powerSymbols;

    for( const CONNECTION_SUBGRAPH* sg : subgraphs )
    {
        const SCH_SHEET_PATH& sheet = sg->GetSheet();

        if( std::find( m_sheets.begin(), m_sheets.end(), sheet ) == m_sheets.end() )
            m_sheets.push_back( sheet );

        for( SCH_ITEM* item : sg->GetItems() )
        {
            switch( item->Type() )
            {
            case SCH_LABEL_T:
            case SCH_GLOBAL_LABEL_T:
            case SCH_HIER_LABEL_T:
            case SCH_SHEET_PIN_T:
                addLabel( item, sheet );
                break;

            case SCH_PIN_T:
            {
                SCH_SYMBOL* symbol = dynamic_cast<SCH_SYMBOL*>( item->GetParentSymbol() );

                if( symbol && symbol->IsPower() && powerSymbols.insert( symbol ).second )
                {
                    NET_NAME_OCCURRENCE occ;
                    occ.kind = NET_NAME_OCCURRENCE::POWER_SYMBOL;
                    occ.item = symbol;
                    occ.screen = sheet.LastScreen();
                    occ.sheet = sheet;
                    occ.oldText = symbol->GetValue( false, &sheet, false );
                    occ.matchesName = false;
                    occ.renamable = false;
                    occ.note = _( "Power symbols define their net; use Change Symbol to "
                                  "pick another power symbol" );
                    occ.linkGroup = -1;
                    occ.memberIndex = -1;
                    m_occurrences.push_back( occ );
                }

                break;
            }

            default:
                break;
            }
        }
    }

    for( const SCH_SHEET_PATH& sheet : m_sheets )
        addBusLabels( sheet );

    linkHierarchy();

    if( !aPreferredName.IsEmpty() && aFallback )
    {
        bool found = false;

        for( const NET_NAME_OCCURRENCE& occ : m_occurrences )
            found |= occ.matchesName && occ.renamable;

        // The picked name isn't written on any renamable label; fall back to the net's own.
        if( !found )
            return Collect( aNetName );
    }

    return true;
}


void NET_RENAMER::addLabel( SCH_ITEM* aItem, const SCH_SHEET_PATH& aSheet )
{
    if( contains( aItem ) )
        return;

    SCH_LABEL_BASE* label = static_cast<SCH_LABEL_BASE*>( aItem );

    NET_NAME_OCCURRENCE occ;

    switch( aItem->Type() )
    {
    case SCH_GLOBAL_LABEL_T: occ.kind = NET_NAME_OCCURRENCE::GLOBAL_LABEL; break;
    case SCH_HIER_LABEL_T:   occ.kind = NET_NAME_OCCURRENCE::HIER_LABEL;   break;
    case SCH_SHEET_PIN_T:    occ.kind = NET_NAME_OCCURRENCE::SHEET_PIN;    break;
    default:                 occ.kind = NET_NAME_OCCURRENCE::LOCAL_LABEL;  break;
    }

    occ.item = aItem;
    occ.screen = aSheet.LastScreen();
    occ.sheet = aSheet;
    occ.oldText = label->GetText();
    occ.linkGroup = -1;
    occ.memberIndex = -1;

    wxString shown = label->GetShownText( &aSheet, false );

    occ.matchesName = occ.oldText == m_shortName || shown == m_shortName;
    occ.renamable = occ.oldText == shown;

    if( !occ.renamable )
        occ.note = _( "Text uses variables; edit it by hand" );
    else if( !occ.matchesName )
        occ.note = _( "Connected under another name" );
    else if( aItem->Type() == SCH_SHEET_PIN_T && aItem->GetParent() )
        occ.note = wxString::Format( _( "Pin on sheet '%s'" ),
                                     static_cast<SCH_SHEET*>( aItem->GetParent() )->GetShownName( false ) );

    m_occurrences.push_back( occ );
}


void NET_RENAMER::addBusLabels( const SCH_SHEET_PATH& aSheet )
{
    SCH_SCREEN* screen = aSheet.LastScreen();

    if( !screen )
        return;

    std::vector<SCH_LABEL_BASE*> labels;

    for( SCH_ITEM* item : screen->Items().OfType( SCH_LABEL_T ) )
        labels.push_back( static_cast<SCH_LABEL_BASE*>( item ) );

    for( SCH_ITEM* item : screen->Items().OfType( SCH_GLOBAL_LABEL_T ) )
        labels.push_back( static_cast<SCH_LABEL_BASE*>( item ) );

    for( SCH_ITEM* item : screen->Items().OfType( SCH_HIER_LABEL_T ) )
        labels.push_back( static_cast<SCH_LABEL_BASE*>( item ) );

    for( SCH_ITEM* item : screen->Items().OfType( SCH_SHEET_T ) )
    {
        for( SCH_SHEET_PIN* pin : static_cast<SCH_SHEET*>( item )->GetPins() )
            labels.push_back( pin );
    }

    for( SCH_LABEL_BASE* label : labels )
    {
        wxString text = label->GetText();

        if( !SCH_CONNECTION::IsBusLabel( text ) )
            continue;

        NET_NAME_OCCURRENCE occ;
        occ.kind = NET_NAME_OCCURRENCE::BUS_MEMBER;
        occ.item = label;
        occ.screen = screen;
        occ.sheet = aSheet;
        occ.oldText = text;
        occ.matchesName = true;
        occ.renamable = true;
        occ.linkGroup = -1;
        occ.memberIndex = -1;

        wxString              prefix;
        std::vector<wxString> members;

        if( NET_SETTINGS::ParseBusGroup( text, &prefix, &members ) )
        {
            for( size_t ii = 0; ii < members.size(); ++ii )
            {
                wxString full = prefix.IsEmpty() ? members[ii] : prefix + wxS( "." ) + members[ii];

                if( full == m_shortName )
                {
                    occ.busPrefix = prefix;
                    occ.busMembers = members;
                    occ.memberIndex = (int) ii;

                    if( !prefix.IsEmpty() )
                        occ.note = wxString::Format( _( "New name must keep the '%s.' prefix" ),
                                                     prefix );

                    m_occurrences.push_back( occ );
                    break;
                }

                // Vector inside a group, e.g. "{A[0..3] B}"
                wxString              vecName;
                std::vector<wxString> expanded;

                if( NET_SETTINGS::ParseBusVector( members[ii], &vecName, &expanded ) )
                {
                    for( const wxString& bit : expanded )
                    {
                        wxString fullBit = prefix.IsEmpty() ? bit : prefix + wxS( "." ) + bit;

                        if( fullBit == m_shortName )
                        {
                            occ.renamable = false;
                            occ.note = _( "Member of a vector bus; rename the bus instead" );
                            m_occurrences.push_back( occ );
                            break;
                        }
                    }
                }
            }
        }
        else
        {
            wxString              vecName;
            std::vector<wxString> expanded;

            if( NET_SETTINGS::ParseBusVector( text, &vecName, &expanded )
                    && std::find( expanded.begin(), expanded.end(), m_shortName ) != expanded.end() )
            {
                occ.renamable = false;
                occ.note = _( "Member of a vector bus; rename the bus instead" );
                m_occurrences.push_back( occ );
            }
        }
    }
}


void NET_RENAMER::linkHierarchy()
{
    SCHEMATIC&     schematic = m_frame->Schematic();
    SCH_SHEET_LIST hierarchy = schematic.BuildSheetListSortedByPageNumbers();

    auto pathForScreen =
            [&]( SCH_SCREEN* aScreen ) -> SCH_SHEET_PATH
            {
                for( const SCH_SHEET_PATH& path : hierarchy )
                {
                    if( path.LastScreen() == aScreen )
                        return path;
                }

                return SCH_SHEET_PATH();
            };

    // Every sheet symbol in the design, with the screen it sits on
    std::vector<std::pair<SCH_SHEET*, SCH_SCREEN*>> sheetSymbols;
    SCH_SCREENS                                     screens( schematic.Root() );

    for( SCH_SCREEN* screen = screens.GetFirst(); screen; screen = screens.GetNext() )
    {
        for( SCH_ITEM* item : screen->Items().OfType( SCH_SHEET_T ) )
            sheetSymbols.emplace_back( static_cast<SCH_SHEET*>( item ), screen );
    }

    std::map<std::pair<SCH_SCREEN*, wxString>, int> groups;

    auto groupFor =
            [&]( SCH_SCREEN* aChildScreen, const wxString& aText )
            {
                auto [it, inserted] = groups.try_emplace( { aChildScreen, aText },
                                                          (int) groups.size() );
                return it->second;
            };

    // A bus label member found on one sheet; its hierarchical counterpart (sheet pin <->
    // hierarchical label) carries the same bus text and must change with it.
    auto addLinkedBusMember =
            [&]( size_t aSource, SCH_ITEM* aItem, SCH_SCREEN* aScreen, const wxString& aNote )
            {
                NET_NAME_OCCURRENCE occ = m_occurrences[aSource];
                occ.item = aItem;
                occ.screen = aScreen;
                occ.sheet = pathForScreen( aScreen );

                // Keep the reason a member can't be renamed (e.g. vector bus) visible
                if( occ.renamable )
                    occ.note = aNote;
                m_occurrences.push_back( occ );
            };

    // m_occurrences grows while we walk it; that closes the hierarchy transitively.
    for( size_t ii = 0; ii < m_occurrences.size(); ++ii )
    {
        NET_NAME_OCCURRENCE::KIND kind = m_occurrences[ii].kind;
        wxString                  text = m_occurrences[ii].oldText;

        if( kind == NET_NAME_OCCURRENCE::BUS_MEMBER )
        {
            SCH_ITEM* item = m_occurrences[ii].item;

            if( item->Type() == SCH_HIER_LABEL_T )
            {
                SCH_SCREEN* childScreen = m_occurrences[ii].screen;
                m_occurrences[ii].linkGroup = groupFor( childScreen, text );

                for( const auto& [sheet, parentScreen] : sheetSymbols )
                {
                    if( sheet->GetScreen() != childScreen )
                        continue;

                    for( SCH_SHEET_PIN* pin : sheet->GetPins() )
                    {
                        if( pin->GetText() != text || containsBusMember( pin ) )
                            continue;

                        addLinkedBusMember( ii, pin, parentScreen,
                                            wxString::Format( _( "Pin on sheet '%s'" ),
                                                              sheet->GetShownName( false ) ) );
                        m_occurrences.back().linkGroup = m_occurrences[ii].linkGroup;
                    }
                }
            }
            else if( item->Type() == SCH_SHEET_PIN_T )
            {
                SCH_SHEET*  sheet = static_cast<SCH_SHEET*>( item->GetParent() );
                SCH_SCREEN* childScreen = sheet ? sheet->GetScreen() : nullptr;

                if( !childScreen )
                    continue;

                m_occurrences[ii].linkGroup = groupFor( childScreen, text );

                for( SCH_ITEM* child : childScreen->Items().OfType( SCH_HIER_LABEL_T ) )
                {
                    if( static_cast<SCH_HIERLABEL*>( child )->GetText() != text
                            || containsBusMember( child ) )
                    {
                        continue;
                    }

                    addLinkedBusMember( ii, child, childScreen, _( "Inside the sheet" ) );
                    m_occurrences.back().linkGroup = m_occurrences[ii].linkGroup;
                }
            }
        }
        else if( kind == NET_NAME_OCCURRENCE::HIER_LABEL )
        {
            SCH_SCREEN* childScreen = m_occurrences[ii].screen;
            m_occurrences[ii].linkGroup = groupFor( childScreen, text );

            for( const auto& [sheet, parentScreen] : sheetSymbols )
            {
                if( sheet->GetScreen() != childScreen )
                    continue;

                for( SCH_SHEET_PIN* pin : sheet->GetPins() )
                {
                    if( pin->GetText() != text || contains( pin ) )
                        continue;

                    SCH_SHEET_PATH parentPath = pathForScreen( parentScreen );

                    addLabel( pin, parentPath );
                    m_occurrences.back().screen = parentScreen;
                    m_occurrences.back().linkGroup = m_occurrences[ii].linkGroup;
                    m_occurrences.back().note = wxString::Format( _( "Pin on sheet '%s'" ),
                                                                  sheet->GetShownName( false ) );
                }
            }
        }
        else if( kind == NET_NAME_OCCURRENCE::SHEET_PIN )
        {
            SCH_SHEET*  sheet = static_cast<SCH_SHEET*>( m_occurrences[ii].item->GetParent() );
            SCH_SCREEN* childScreen = sheet ? sheet->GetScreen() : nullptr;

            if( !childScreen )
                continue;

            m_occurrences[ii].linkGroup = groupFor( childScreen, text );

            for( SCH_ITEM* item : childScreen->Items().OfType( SCH_HIER_LABEL_T ) )
            {
                SCH_HIERLABEL* label = static_cast<SCH_HIERLABEL*>( item );

                if( label->GetText() != text || contains( label ) )
                    continue;

                addLabel( label, pathForScreen( childScreen ) );
                m_occurrences.back().screen = childScreen;
                m_occurrences.back().linkGroup = m_occurrences[ii].linkGroup;
                m_occurrences.back().note = _( "Inside the sheet" );
            }
        }
    }

    // A linked group is renamed together or not at all.
    std::map<int, bool> groupMatches;
    std::map<int, bool> groupRenamable;

    for( const NET_NAME_OCCURRENCE& occ : m_occurrences )
    {
        if( occ.linkGroup < 0 )
            continue;

        groupMatches[occ.linkGroup] |= occ.matchesName;

        if( !groupRenamable.count( occ.linkGroup ) )
            groupRenamable[occ.linkGroup] = true;

        groupRenamable[occ.linkGroup] &= occ.renamable;
    }

    for( NET_NAME_OCCURRENCE& occ : m_occurrences )
    {
        if( occ.linkGroup < 0 )
            continue;

        occ.matchesName = groupMatches[occ.linkGroup];
        occ.renamable = groupRenamable[occ.linkGroup];
    }
}


bool NET_RENAMER::WouldMerge( const wxString& aNewShortName ) const
{
    CONNECTION_GRAPH* graph = m_frame->Schematic().ConnectionGraph();
    wxString          escaped = EscapeString( aNewShortName, CTX_NETNAME );

    if( !graph || escaped == m_shortName )
        return false;

    std::vector<wxString> candidates = { escaped };

    for( const SCH_SHEET_PATH& sheet : m_sheets )
        candidates.push_back( sheet.PathHumanReadable( true, false, true ) + escaped );

    for( const wxString& candidate : candidates )
    {
        if( candidate != m_netName && !graph->GetAllSubgraphs( candidate ).empty() )
            return true;
    }

    return false;
}


int NET_RENAMER::Apply( const wxString& aNewShortName, const std::vector<bool>& aEnabled,
                        SCH_COMMIT* aCommit )
{
    SCH_COMMIT  localCommit( m_frame );
    SCH_COMMIT& commit = aCommit ? *aCommit : localCommit;
    int         changed = 0;

    for( size_t ii = 0; ii < m_occurrences.size() && ii < aEnabled.size(); ++ii )
    {
        const NET_NAME_OCCURRENCE& occ = m_occurrences[ii];

        if( !aEnabled[ii] || !occ.renamable )
            continue;

        wxString newText = occ.NewText( aNewShortName );

        if( newText.IsEmpty() || newText == occ.oldText )
            continue;

        SCH_LABEL_BASE* label = dynamic_cast<SCH_LABEL_BASE*>( occ.item );

        if( !label )
            continue;

        if( occ.item->Type() == SCH_SHEET_PIN_T )
            commit.Modify( occ.item->GetParent(), occ.screen );
        else
            commit.Modify( occ.item, occ.screen );

        label->SetText( newText );
        ++changed;
    }

    if( changed && !aCommit )
        commit.Push( _( "Rename Net" ) );

    return changed;
}
