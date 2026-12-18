/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */


#include <wx/wupdlock.h>
#include <wx/dataview.h>
#include <wx/settings.h>
#include <wx/tokenzr.h>
#include <algorithm>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <widgets/ui_common.h>
#include <marker_base.h>
#include <eda_draw_frame.h>
#include <rc_item.h>
#include <rc_json_schema.h>
#include <eda_item.h>
#include <base_units.h>
#include <units_provider.h>

#define WX_DATAVIEW_WINDOW_PADDING 6


wxString RC_ITEM::GetErrorMessage( bool aTranslate ) const
{
    if( m_errorMessage.IsEmpty() )
        return GetErrorText( aTranslate );
    else
        return m_errorMessage;
}


static wxString showCoord( UNITS_PROVIDER* aUnitsProvider, const VECTOR2I& aPos )
{
    return wxString::Format( wxT( "@(%s, %s)" ),
                             aUnitsProvider->MessageTextFromValue( aPos.x ),
                             aUnitsProvider->MessageTextFromValue( aPos.y ) );
}


void RC_ITEM::AddItem( EDA_ITEM* aItem )
{
    m_ids.push_back( aItem->m_Uuid );
}


void RC_ITEM::SetItems( const EDA_ITEM* aItem, const EDA_ITEM* bItem,
                        const EDA_ITEM* cItem, const EDA_ITEM* dItem )
{
    m_ids.clear();

    if( aItem )
        m_ids.push_back( aItem->m_Uuid );

    if( bItem )
        m_ids.push_back( bItem->m_Uuid );

    if( cItem )
        m_ids.push_back( cItem->m_Uuid );

    if( dItem )
        m_ids.push_back( dItem->m_Uuid );
}


wxString RC_ITEM::getItemDescription( EDA_ITEM* aItem, int /*aIndex*/,
                                      UNITS_PROVIDER* aUnitsProvider ) const
{
    return aItem->GetItemDescription( aUnitsProvider, true );
}


wxString RC_ITEM::getSeverityString( SEVERITY aSeverity )
{
    wxString severity;

    switch( aSeverity )
    {
    case RPT_SEVERITY_ERROR:     severity = wxS( "error" );     break;
    case RPT_SEVERITY_WARNING:   severity = wxS( "warning" );   break;
    case RPT_SEVERITY_ACTION:    severity = wxS( "action" );    break;
    case RPT_SEVERITY_INFO:      severity = wxS( "info" );      break;
    case RPT_SEVERITY_EXCLUSION: severity = wxS( "exclusion" ); break;
    case RPT_SEVERITY_DEBUG:     severity = wxS( "debug" );     break;
    default:;
    };

    return severity;
}


wxString RC_ITEM::ShowReport( UNITS_PROVIDER* aUnitsProvider, SEVERITY aSeverity,
                              const std::map<KIID, EDA_ITEM*>& aItemMap ) const
{
    wxString severity = getSeverityString( aSeverity );
    bool     excluded = m_parent && m_parent->IsTreatedAsExcluded();

    if( excluded )
        severity += wxT( " (excluded)" );

    EDA_ITEM* mainItem = nullptr;
    EDA_ITEM* auxItem = nullptr;

    auto ii = aItemMap.find( GetMainItemID() );

    if( ii != aItemMap.end() )
        mainItem = ii->second;

    ii = aItemMap.find( GetAuxItemID() );

    if( ii != aItemMap.end() )
        auxItem = ii->second;

    // Note: some customers machine-process these.  So:
    // 1) don't translate
    // 2) try not to re-order or change syntax
    // 3) report settings key (which should be more stable) in addition to message

    wxString msg;

    if( mainItem && auxItem )
    {
        msg.Printf( wxT( "[%s]: %s\n    %s; %s\n    %s: %s\n    %s: %s\n" ),
                    GetSettingsKey(),
                    GetErrorMessage( false ),
                    GetViolatingRuleDesc( false ),
                    severity,
                    showCoord( aUnitsProvider, mainItem->GetPosition()),
                    getItemDescription( mainItem, 0, aUnitsProvider ),
                    showCoord( aUnitsProvider, auxItem->GetPosition()),
                    getItemDescription( auxItem, 1, aUnitsProvider ) );
    }
    else if( mainItem )
    {
        msg.Printf( wxT( "[%s]: %s\n    %s; %s\n    %s: %s\n" ),
                    GetSettingsKey(),
                    GetErrorMessage( false ),
                    GetViolatingRuleDesc( false ),
                    severity,
                    showCoord( aUnitsProvider, mainItem->GetPosition()),
                    getItemDescription( mainItem, 0, aUnitsProvider ) );
    }
    else
    {
        msg.Printf( wxT( "[%s]: %s\n    %s; %s\n" ),
                    GetSettingsKey(),
                    GetErrorMessage( false ),
                    GetViolatingRuleDesc( false ),
                    severity );
    }

    if( excluded && m_parent && !m_parent->GetComment().IsEmpty() )
        msg += wxString::Format( wxS( "    %s\n" ), m_parent->GetComment() );

    return msg;
}


void RC_ITEM::GetJsonViolation( RC_JSON::VIOLATION& aViolation, UNITS_PROVIDER* aUnitsProvider,
                                SEVERITY aSeverity, const std::map<KIID, EDA_ITEM*>& aItemMap ) const
{
    aViolation.severity = getSeverityString( aSeverity );
    aViolation.description = GetErrorMessage( false );
    aViolation.type = GetSettingsKey();

    if( m_parent && m_parent->IsTreatedAsExcluded() )
    {
        aViolation.excluded = true;
        aViolation.comment = m_parent->GetComment();
    }
    else
    {
        aViolation.excluded = false;
    }

    EDA_ITEM* mainItem = nullptr;
    EDA_ITEM* auxItem = nullptr;

    auto ii = aItemMap.find( GetMainItemID() );

    if( ii != aItemMap.end() )
        mainItem = ii->second;

    ii = aItemMap.find( GetAuxItemID() );

    if( ii != aItemMap.end() )
        auxItem = ii->second;

    if( mainItem )
    {
        RC_JSON::AFFECTED_ITEM item;
        item.description = getItemDescription( mainItem, 0, aUnitsProvider );
        item.uuid = mainItem->m_Uuid.AsString();
        item.pos.x = EDA_UNIT_UTILS::UI::ToUserUnit( aUnitsProvider->GetIuScale(),
                                                     aUnitsProvider->GetUserUnits(),
                                                     mainItem->GetPosition().x );
        item.pos.y = EDA_UNIT_UTILS::UI::ToUserUnit( aUnitsProvider->GetIuScale(),
                                                     aUnitsProvider->GetUserUnits(),
                                                     mainItem->GetPosition().y );
        aViolation.items.emplace_back( item );
    }

    if( auxItem )
    {
        RC_JSON::AFFECTED_ITEM item;
        item.description = getItemDescription( auxItem, 1, aUnitsProvider );
        item.uuid = auxItem->m_Uuid.AsString();
        item.pos.x = EDA_UNIT_UTILS::UI::ToUserUnit( aUnitsProvider->GetIuScale(),
                                                     aUnitsProvider->GetUserUnits(),
                                                     auxItem->GetPosition().x );
        item.pos.y = EDA_UNIT_UTILS::UI::ToUserUnit( aUnitsProvider->GetIuScale(),
                                                     aUnitsProvider->GetUserUnits(),
                                                     auxItem->GetPosition().y );
        aViolation.items.emplace_back( item );
    }
}


KIID RC_TREE_MODEL::ToUUID( wxDataViewItem aItem )
{
    const RC_TREE_NODE* node = RC_TREE_MODEL::ToNode( aItem );

    if( node && node->m_RcItem )
    {
        const std::shared_ptr<RC_ITEM> rc_item = node->m_RcItem;

        switch( node->m_Type )
        {
        case RC_TREE_NODE::MARKER:
        case RC_TREE_NODE::COMMENT:
            // rc_item->GetParent() can be null, if the parent is not existing
            // when a RC item has no corresponding ERC/DRC marker
            if( rc_item->GetParent() )
                return rc_item->GetParent()->GetUUID();

            break;

        case RC_TREE_NODE::MAIN_ITEM: return rc_item->GetMainItemID();
        case RC_TREE_NODE::AUX_ITEM:  return rc_item->GetAuxItemID();
        case RC_TREE_NODE::AUX_ITEM2: return rc_item->GetAuxItem2ID();
        case RC_TREE_NODE::AUX_ITEM3: return rc_item->GetAuxItem3ID();
        case RC_TREE_NODE::GROUP:     break;
        }
    }

    return niluuid;
}


RC_TREE_MODEL::RC_TREE_MODEL( EDA_DRAW_FRAME* aParentFrame, wxDataViewCtrl* aView ) :
        m_editFrame( aParentFrame ),
        m_view( aView ),
        m_severities( 0 ),
        m_rcItemsProvider( nullptr )
{
}


RC_TREE_NODE* RC_TREE_MODEL::createNode( RC_TREE_NODE* aParent,
                                         const std::shared_ptr<RC_ITEM>& aRcItem,
                                         RC_TREE_NODE::NODE_TYPE aType )
{
    RC_TREE_NODE* node = new RC_TREE_NODE( aParent, aRcItem, aType );

    node->m_Handle = &m_handles.emplace_back();
    node->m_Handle->m_Node = node;

    return node;
}


void RC_TREE_MODEL::retireNodeTree( RC_TREE_NODE* aNode )
{
    if( !aNode )
        return;

    if( aNode->m_Handle )
        aNode->m_Handle->m_Node = nullptr;

    for( RC_TREE_NODE* child : aNode->m_Children )
        retireNodeTree( child );
}


void RC_TREE_MODEL::deleteNodeTree( RC_TREE_NODE* aNode )
{
    if( !aNode )
        return;

    delete aNode;
}


void RC_TREE_MODEL::clearTree()
{
    for( RC_TREE_NODE* topLevelNode : m_tree )
    {
        retireNodeTree( topLevelNode );
        deleteNodeTree( topLevelNode );
    }

    m_tree.clear();
    m_markers.clear();
}


RC_TREE_MODEL::~RC_TREE_MODEL()
{
    clearTree();
}


RC_TREE_NODE* RC_TREE_MODEL::createMarkerNode( RC_TREE_NODE* aParent,
                                               const std::shared_ptr<RC_ITEM>& aRcItem )
{
    RC_TREE_NODE* n = createNode( aParent, aRcItem, RC_TREE_NODE::MARKER );

    if( aRcItem->GetMainItemID() != niluuid )
        n->m_Children.push_back( createNode( n, aRcItem, RC_TREE_NODE::MAIN_ITEM ) );

    if( aRcItem->GetAuxItemID() != niluuid )
        n->m_Children.push_back( createNode( n, aRcItem, RC_TREE_NODE::AUX_ITEM ) );

    if( aRcItem->GetAuxItem2ID() != niluuid )
        n->m_Children.push_back( createNode( n, aRcItem, RC_TREE_NODE::AUX_ITEM2 ) );

    if( aRcItem->GetAuxItem3ID() != niluuid )
        n->m_Children.push_back( createNode( n, aRcItem, RC_TREE_NODE::AUX_ITEM3 ) );

    if( MARKER_BASE* marker = aRcItem->GetParent() )
    {
        if( marker->IsExcluded() && !marker->GetComment().IsEmpty() )
            n->m_Children.push_back( createNode( n, aRcItem, RC_TREE_NODE::COMMENT ) );
    }

    return n;
}


void RC_TREE_MODEL::SetFilterText( const wxString& aText )
{
    m_filterTerms.clear();

    wxStringTokenizer tokenizer( aText.Lower(), wxS( " \t" ), wxTOKEN_STRTOK );

    while( tokenizer.HasMoreTokens() )
        m_filterTerms.push_back( tokenizer.GetNextToken() );
}


bool RC_TREE_MODEL::matchesFilterText( const RC_TREE_NODE* aMarkerNode ) const
{
    if( m_filterTerms.empty() )
        return true;

    wxString haystack = aMarkerNode->m_RcItem->GetErrorText( true );
    haystack << wxS( "\n" ) << getNodeText( aMarkerNode );

    for( const RC_TREE_NODE* child : aMarkerNode->m_Children )
        haystack << wxS( "\n" ) << getNodeText( child );

    haystack.MakeLower();

    for( const wxString& term : m_filterTerms )
    {
        if( !haystack.Contains( term ) )
            return false;
    }

    return true;
}


int RC_TREE_MODEL::GetUnfilteredMarkerCount() const
{
    return m_rcItemsProvider ? m_rcItemsProvider->GetCount() : 0;
}


void RC_TREE_MODEL::rebuildTree( std::shared_ptr<RC_ITEMS_PROVIDER> aProvider, int aSeverities )
{
    m_rcItemsProvider = std::move( aProvider );

    if( aSeverities != m_severities )
        m_severities = aSeverities;

    if( m_rcItemsProvider )
        m_rcItemsProvider->SetSeverities( m_severities );

    clearTree();
    m_matchedCount = 0;

    if( !m_rcItemsProvider )
        return;

    if( m_prepareFn )
        m_prepareFn();

    std::vector<std::shared_ptr<RC_ITEM>> items;
    int                                   count = m_rcItemsProvider->GetCount();

    items.reserve( count );

    for( int i = 0; i < count; ++i )
    {
        std::shared_ptr<RC_ITEM> rcItem = m_rcItemsProvider->GetItem( i );

        if( !rcItem )
            continue;

        if( m_filterFn && !m_filterFn( rcItem ) )
            continue;

        items.push_back( std::move( rcItem ) );
    }

    if( m_sortFn )
        std::stable_sort( items.begin(), items.end(), m_sortFn );

    // wxDataView::ExpandAll() pukes with large lists
    const size_t maxMarkers = 1000;

    std::map<wxString, RC_TREE_NODE*> groups;

    for( const std::shared_ptr<RC_ITEM>& rcItem : items )
    {
        RC_TREE_NODE* n = createMarkerNode( nullptr, rcItem );

        if( !matchesFilterText( n ) )
        {
            retireNodeTree( n );
            deleteNodeTree( n );
            continue;
        }

        m_matchedCount++;

        wxString      key;
        RC_TREE_NODE* existingGroup = nullptr;

        if( m_groupKeyFn )
        {
            key = m_groupKeyFn( rcItem );

            auto it = groups.find( key );

            if( it != groups.end() )
            {
                existingGroup = it->second;
                existingGroup->m_GroupTotal++;     // counted even beyond the list cap
            }
        }

        if( m_markers.size() >= maxMarkers )
        {
            // Past the cap: keep counting matches (for group headings and the status line)
            // without listing them.
            if( m_groupKeyFn && !existingGroup )
                groups[key] = nullptr;

            retireNodeTree( n );
            deleteNodeTree( n );
            continue;
        }

        if( m_groupKeyFn )
        {
            RC_TREE_NODE*& group = groups[key];

            if( !group )
            {
                // Groups appear in order of their first (sorted) member.
                group = createNode( nullptr, nullptr, RC_TREE_NODE::GROUP );
                group->m_GroupLabel = key;
                group->m_GroupTotal = 1;
                m_tree.push_back( group );
            }

            n->m_Parent = group;
            group->m_Children.push_back( n );
        }
        else
        {
            m_tree.push_back( n );
        }

        m_markers.push_back( n );
    }

    // Keep m_markers in display order when grouped.
    if( m_groupKeyFn )
    {
        m_markers.clear();

        for( RC_TREE_NODE* group : m_tree )
        {
            for( RC_TREE_NODE* marker : group->m_Children )
                m_markers.push_back( marker );
        }
    }
}


void RC_TREE_MODEL::rebuildModel( std::shared_ptr<RC_ITEMS_PROVIDER> aProvider, int aSeverities )
{
    wxWindowUpdateLocker updateLock( m_view );

    std::shared_ptr<RC_ITEM> selectedRcItem = nullptr;

    if( m_view )
    {
        RC_TREE_NODE* selectedNode = ToNode( m_view->GetSelection() );
        selectedRcItem = selectedNode ? selectedNode->m_RcItem : nullptr;

        // Even with the updateLock, wxWidgets sometimes ties its knickers in a knot trying
        // to run a wxdataview_selection_changed_callback() on a row that has been deleted.
        m_view->UnselectAll();
    }

    BeforeReset();

    rebuildTree( std::move( aProvider ), aSeverities );

    // Must be called after a significant change of items to force the
    // wxDataViewModel to reread all of them, repopulating itself entirely.
    AfterReset();

#ifdef __WXGTK__
    // The fastest method to update wxDataViewCtrl is to rebuild from
    // scratch by calling Cleared(). Linux requires to reassociate model to
    // display data, but Windows will create multiple associations.
    // On MacOS, this crashes KiCad. See https://gitlab.com/kicad/code/kicad/-/issues/3666
    // and https://gitlab.com/kicad/code/kicad/-/issues/3653
    m_view->AssociateModel( this );
#endif

    m_view->ClearColumns();

    int width = m_view->GetClientSize().GetWidth() - WX_DATAVIEW_WINDOW_PADDING;

    if( width <= 0 )
        width = 600;

    m_view->AppendTextColumn( wxEmptyString, 0, wxDATAVIEW_CELL_INERT, width );

    ExpandAll();

    // Most annoyingly wxWidgets won't tell us the scroll position (and no, all the usual
    // routines don't work), so we can only restore the scroll position based on a selection.
    if( selectedRcItem )
    {
        for( RC_TREE_NODE* candidate : m_markers )
        {
            if( candidate->m_RcItem == selectedRcItem )
            {
                m_view->Select( ToItem( candidate ) );
                m_view->EnsureVisible( ToItem( candidate ) );
                break;
            }
        }
    }
}


void RC_TREE_MODEL::Update( std::shared_ptr<RC_ITEMS_PROVIDER> aProvider, int aSeverities )
{
    rebuildModel( aProvider, aSeverities );
}


void RC_TREE_MODEL::Refresh()
{
    rebuildModel( m_rcItemsProvider, m_severities );
}


void RC_TREE_MODEL::ExpandAll()
{
    for( RC_TREE_NODE* topLevelNode : m_tree )
        m_view->Expand( ToItem( topLevelNode ) );

    if( m_groupKeyFn )
    {
        for( RC_TREE_NODE* marker : m_markers )
            m_view->Expand( ToItem( marker ) );
    }
}


std::vector<RC_TREE_NODE*> RC_TREE_MODEL::GetSelectedMarkers() const
{
    std::vector<RC_TREE_NODE*>        result;
    std::unordered_set<RC_TREE_NODE*> seen;

    if( !m_view )
        return result;

    auto add =
            [&]( RC_TREE_NODE* aMarker )
            {
                if( aMarker && aMarker->m_Type == RC_TREE_NODE::MARKER
                        && seen.insert( aMarker ).second )
                {
                    result.push_back( aMarker );
                }
            };

    wxDataViewItemArray selections;
    m_view->GetSelections( selections );

    for( const wxDataViewItem& item : selections )
    {
        RC_TREE_NODE* node = ToNode( item );

        if( !node )
            continue;

        if( node->m_Type == RC_TREE_NODE::GROUP )
        {
            for( RC_TREE_NODE* child : node->m_Children )
                add( child );

            continue;
        }

        while( node && node->m_Type != RC_TREE_NODE::MARKER )
            node = node->m_Parent;

        add( node );
    }

    // Report in display order rather than click order
    std::unordered_map<RC_TREE_NODE*, size_t> order;

    for( size_t ii = 0; ii < m_markers.size(); ++ii )
        order[m_markers[ii]] = ii;

    std::sort( result.begin(), result.end(),
               [&]( RC_TREE_NODE* a, RC_TREE_NODE* b )
               {
                   return order[a] < order[b];
               } );

    return result;
}


bool RC_TREE_MODEL::IsContainer( wxDataViewItem const& aItem ) const
{
    const RC_TREE_NODE* node = ToNode( aItem );

    if( !aItem.IsOk() )    // tree root
        return true;

    if( node == nullptr )
        return false;

    return node->m_Type == RC_TREE_NODE::MARKER || node->m_Type == RC_TREE_NODE::GROUP;
}


wxDataViewItem RC_TREE_MODEL::GetParent( wxDataViewItem const& aItem ) const
{
    const RC_TREE_NODE* node = ToNode( aItem );
    return node ? ToItem( node->m_Parent ) : wxDataViewItem();
}


unsigned int RC_TREE_MODEL::GetChildren( wxDataViewItem const& aItem,
                                         wxDataViewItemArray&  aChildren ) const
{
    const RC_TREE_NODE* node = ToNode( aItem );
    const std::vector<RC_TREE_NODE*>& children = node ? node->m_Children : m_tree;

    if( aItem.IsOk() && !node )
        return 0;

    for( const RC_TREE_NODE* child : children )
        aChildren.push_back( ToItem( child ) );

    return children.size();
}


wxString RC_TREE_MODEL::groupText( const RC_TREE_NODE* aNode ) const
{
    int listed = (int) aNode->m_Children.size();
    int total = std::max( listed, aNode->m_GroupTotal );

    if( total > listed )
        return wxString::Format( _( "%s (%d, first %d listed)" ), aNode->m_GroupLabel, total,
                                 listed );

    return wxString::Format( wxS( "%s (%d)" ), aNode->m_GroupLabel, listed );
}


wxString RC_TREE_MODEL::getNodeText( const RC_TREE_NODE* aNode ) const
{
    if( aNode->m_Type == RC_TREE_NODE::GROUP )
        return groupText( aNode );

    if( !aNode->m_RcItem )
        return wxEmptyString;

    const std::shared_ptr<RC_ITEM> rcItem = aNode->m_RcItem;
    MARKER_BASE*                   marker = rcItem->GetParent();
    EDA_ITEM*                      item = nullptr;
    wxString                       msg;

    switch( aNode->m_Type )
    {
    case RC_TREE_NODE::MARKER:
        if( marker )
        {
            SEVERITY severity = marker->GetSeverity();

            if( severity == RPT_SEVERITY_EXCLUSION )
            {
                if( m_editFrame->GetSeverity( rcItem->GetErrorCode() ) == RPT_SEVERITY_WARNING )
                    msg = _( "Excluded warning: " );
                else
                    msg = _( "Excluded error: " );
            }
            else if( severity == RPT_SEVERITY_WARNING )
            {
                msg = _( "Warning: " );
            }
            else
            {
                msg = _( "Error: " );
            }
        }

        msg += rcItem->GetErrorMessage( true );
        break;

    case RC_TREE_NODE::MAIN_ITEM:
        if( marker && marker->GetMarkerType() == MARKER_BASE::MARKER_DRAWING_SHEET )
            msg = _( "Drawing Sheet" );
        else
            item = m_editFrame->ResolveItem( rcItem->GetMainItemID() );

        break;

    case RC_TREE_NODE::AUX_ITEM:
        item = m_editFrame->ResolveItem( rcItem->GetAuxItemID() );
        break;

    case RC_TREE_NODE::AUX_ITEM2:
        item = m_editFrame->ResolveItem( rcItem->GetAuxItem2ID() );
        break;

    case RC_TREE_NODE::AUX_ITEM3:
        item = m_editFrame->ResolveItem( rcItem->GetAuxItem3ID() );
        break;

    case RC_TREE_NODE::COMMENT:
        if( marker )
            msg = marker->GetComment();

        break;

    case RC_TREE_NODE::GROUP:
        break;
    }

    if( item )
        msg += item->GetItemDescription( m_editFrame, true );

    return msg;
}


void RC_TREE_MODEL::GetValue( wxVariant& aVariant, wxDataViewItem const& aItem,
                              unsigned int aCol ) const
{
    if( !aItem.IsOk() || m_view->IsFrozen() || m_tree.empty() )
        return;

    const RC_TREE_NODE* node = ToNode( aItem );

    if( !node )
        return;

    wxString msg = getNodeText( node );
    msg.Replace( wxS( "\n" ), wxS( " " ) );
    aVariant = msg;
}


bool RC_TREE_MODEL::GetAttr( wxDataViewItem const&   aItem,
                             unsigned int            aCol,
                             wxDataViewItemAttr&     aAttr ) const
{
    if( !aItem.IsOk() || m_view->IsFrozen() || m_tree.empty() )
        return false;

    const RC_TREE_NODE* node = ToNode( aItem );

    if( node && node->m_Type == RC_TREE_NODE::GROUP )
    {
        aAttr.SetBold( true );
        return true;
    }

    if( !node || !node->m_RcItem )
        return false;

    bool ret = false;
    bool heading = node->m_Type == RC_TREE_NODE::MARKER;

    if( heading )
    {
        aAttr.SetBold( true );
        ret = true;
    }

    if( node->m_RcItem->GetParent()
            && node->m_RcItem->GetParent()->GetSeverity() == RPT_SEVERITY_EXCLUSION )
    {
        wxColour textColour = wxSystemSettings::GetColour( wxSYS_COLOUR_LISTBOXTEXT );
        double   brightness = KIGFX::COLOR4D( textColour ).GetBrightness();

        if( brightness > 0.5 )
        {
            int lightness = static_cast<int>( brightness * ( heading ? 50 : 60 ) );
            aAttr.SetColour( textColour.ChangeLightness( lightness ) );
        }
        else
        {
            aAttr.SetColour( textColour.ChangeLightness( heading ? 170 : 165 ) );
        }

        aAttr.SetItalic( true );   // Strikethrough would be better, if wxWidgets supported it
        ret = true;
    }

    return ret;
}


void RC_TREE_MODEL::ValueChanged( RC_TREE_NODE* aNode )
{
    if( !aNode )
        return;

    if( aNode->m_Type == RC_TREE_NODE::GROUP )
    {
        wxDataViewModel::ValueChanged( ToItem( aNode ), 0 );
        return;
    }

    if( aNode->m_Type != RC_TREE_NODE::MARKER )
    {
        ValueChanged( aNode->m_Parent );
        return;
    }

    wxDataViewItem markerItem = ToItem( aNode );

    wxDataViewModel::ValueChanged( markerItem, 0 );

    for( const RC_TREE_NODE* child : aNode->m_Children )
        wxDataViewModel::ValueChanged( ToItem( child ), 0 );

    // Comment items can come and go depening on exclusion state and comment content.
    //
    const std::shared_ptr<RC_ITEM> rcItem = aNode->m_RcItem;
    MARKER_BASE*                   marker = rcItem ? rcItem->GetParent() : nullptr;

    if( marker )
    {
        bool          needsCommentNode = marker->IsExcluded() && !marker->GetComment().IsEmpty();
        RC_TREE_NODE* commentNode = aNode->m_Children.empty() ? nullptr : aNode->m_Children.back();

        if( commentNode && commentNode->m_Type != RC_TREE_NODE::COMMENT )
            commentNode = nullptr;

        if( needsCommentNode && !commentNode )
        {
            commentNode = createNode( aNode, rcItem, RC_TREE_NODE::COMMENT );
            wxDataViewItemArray newItems;
            newItems.push_back( ToItem( commentNode ) );

            aNode->m_Children.push_back( commentNode );
            ItemsAdded( markerItem, newItems );
        }
        else if( commentNode && !needsCommentNode )
        {
            wxDataViewItemArray deletedItems;
            deletedItems.push_back( ToItem( commentNode ) );

            aNode->m_Children.erase( aNode->m_Children.end() - 1 );
            retireNodeTree( commentNode );
            ItemsDeleted( markerItem, deletedItems );
            deleteNodeTree( commentNode );
        }
    }
}


void RC_TREE_MODEL::removeMarkerNode( RC_TREE_NODE* aMarkerNode )
{
    RC_TREE_NODE*               group = aMarkerNode->m_Parent;
    std::vector<RC_TREE_NODE*>& siblings = group ? group->m_Children : m_tree;
    wxDataViewItem              markerItem = ToItem( aMarkerNode );
    wxDataViewItem              parentItem = ToItem( group );
    wxDataViewItemArray         childItems;

    for( RC_TREE_NODE* child : aMarkerNode->m_Children )
    {
        childItems.push_back( ToItem( child ) );
        retireNodeTree( child );
    }

    ItemsDeleted( markerItem, childItems );

    retireNodeTree( aMarkerNode );
    std::erase( siblings, aMarkerNode );
    std::erase( m_markers, aMarkerNode );
    m_matchedCount = std::max( 0, m_matchedCount - 1 );

    if( group )
        group->m_GroupTotal = std::max( 0, group->m_GroupTotal - 1 );
    ItemDeleted( parentItem, markerItem );
    deleteNodeTree( aMarkerNode );

    if( group )
    {
        if( group->m_Children.empty() )
        {
            retireNodeTree( group );
            std::erase( m_tree, group );
            ItemDeleted( wxDataViewItem(), parentItem );
            deleteNodeTree( group );
        }
        else
        {
            wxDataViewModel::ValueChanged( parentItem, 0 );
        }
    }
}


void RC_TREE_MODEL::DeleteCurrentItem( bool aDeep )
{
    DeleteItems( true, true, aDeep );
}


void RC_TREE_MODEL::DeleteItems( bool aCurrentOnly, bool aIncludeExclusions, bool aDeep )
{
    if( !m_rcItemsProvider )
        return;

    // With aCurrentOnly, "current" means every marker covered by the (possibly multiple)
    // selection, falling back to the marker owning the current row.
    std::unordered_set<const RC_ITEM*> targets;
    RC_TREE_NODE*                      selectAfter = nullptr;

    if( aCurrentOnly )
    {
        std::vector<RC_TREE_NODE*> selected = GetSelectedMarkers();

        if( selected.empty() && m_view )
        {
            RC_TREE_NODE* current = ToNode( m_view->GetCurrentItem() );

            while( current && current->m_Type != RC_TREE_NODE::MARKER )
                current = current->m_Parent;

            if( current )
                selected.push_back( current );
        }

        if( selected.empty() )
        {
            wxBell();
            return;
        }

        for( RC_TREE_NODE* node : selected )
            targets.insert( node->m_RcItem.get() );

        // Select the first surviving marker after the last deleted one (or before the first).
        auto lastIt = std::find( m_markers.begin(), m_markers.end(), selected.back() );

        for( auto it = lastIt; it != m_markers.end(); ++it )
        {
            if( !targets.count( ( *it )->m_RcItem.get() ) )
            {
                selectAfter = *it;
                break;
            }
        }

        if( !selectAfter )
        {
            auto firstIt = std::find( m_markers.begin(), m_markers.end(), selected.front() );

            while( firstIt != m_markers.begin() )
            {
                --firstIt;

                if( !targets.count( ( *firstIt )->m_RcItem.get() ) )
                {
                    selectAfter = *firstIt;
                    break;
                }
            }
        }
    }

    // wxWidgets 3.1.x on MacOS (at least) loses the expanded state of the tree when deleting
    // items.
    std::vector<RC_TREE_NODE*> expanded;

    if( m_view && aCurrentOnly )
    {
        for( RC_TREE_NODE* node : m_tree )
        {
            if( m_view->IsExpanded( ToItem( node ) ) )
                expanded.push_back( node );
        }

        if( m_groupKeyFn )
        {
            for( RC_TREE_NODE* node : m_markers )
            {
                if( m_view->IsExpanded( ToItem( node ) ) )
                    expanded.push_back( node );
            }
        }
    }

    if( m_view )
    {
        m_view->UnselectAll();
        m_view->Freeze();
    }

    std::unordered_map<const RC_ITEM*, RC_TREE_NODE*> nodeFor;

    for( RC_TREE_NODE* node : m_markers )
        nodeFor[node->m_RcItem.get()] = node;

    for( int i = m_rcItemsProvider->GetCount() - 1; i >= 0; --i )
    {
        std::shared_ptr<RC_ITEM> rcItem = m_rcItemsProvider->GetItem( i );
        MARKER_BASE*             marker = rcItem->GetParent();
        bool                     excluded = marker && marker->GetSeverity() == RPT_SEVERITY_EXCLUSION;

        if( aCurrentOnly )
        {
            if( !targets.count( rcItem.get() ) )
                continue;
        }
        else if( excluded && !aIncludeExclusions )
        {
            continue;
        }

        auto it = nodeFor.find( rcItem.get() );

        if( it != nodeFor.end() )   // Careful; tree is filtered and truncated for large datasets
        {
            std::erase( expanded, it->second );

            if( RC_TREE_NODE* group = it->second->m_Parent )
            {
                if( group->m_Children.size() == 1 )
                    std::erase( expanded, group );
            }

            removeMarkerNode( it->second );
            nodeFor.erase( it );
        }

        // Only deep delete the current item(s) here; others will be done by the caller, which
        // can more efficiently delete all markers on the board.
        m_rcItemsProvider->DeleteItem( i, aDeep && aCurrentOnly );
    }

    if( m_view && aCurrentOnly )
    {
        for( RC_TREE_NODE* node : expanded )
            m_view->Expand( ToItem( node ) );

        if( selectAfter )
        {
            wxDataViewItem selItem = ToItem( selectAfter );
            m_view->Select( selItem );

            // wxEVT_COMMAND_DATAVIEW_SELECTION_CHANGED doesn't get propogated from the Select()
            // call on (at least) MSW.
            wxDataViewEvent selectEvent( wxEVT_COMMAND_DATAVIEW_SELECTION_CHANGED, m_view, selItem );
            m_view->GetEventHandler()->ProcessEvent( selectEvent );
        }
    }

    if( m_view )
        m_view->Thaw();
}


static RC_TREE_NODE* owningMarker( RC_TREE_NODE* aNode )
{
    while( aNode && aNode->m_Type != RC_TREE_NODE::MARKER )
        aNode = aNode->m_Parent;

    return aNode;
}


void RC_TREE_MODEL::PrevMarker()
{
    RC_TREE_NODE* currentNode = ToNode( m_view->GetCurrentItem() );
    RC_TREE_NODE* prevMarker = nullptr;

    if( currentNode && currentNode->m_Type == RC_TREE_NODE::GROUP )
        currentNode = currentNode->m_Children.empty() ? nullptr : currentNode->m_Children.front();
    else
        currentNode = owningMarker( currentNode );

    for( RC_TREE_NODE* candidate : m_markers )
    {
        if( candidate == currentNode )
            break;
        else
            prevMarker = candidate;
    }

    if( prevMarker )
    {
        m_view->UnselectAll();
        m_view->Select( ToItem( prevMarker ) );
    }
}


void RC_TREE_MODEL::NextMarker()
{
    RC_TREE_NODE* currentNode = ToNode( m_view->GetCurrentItem() );

    if( currentNode && currentNode->m_Type == RC_TREE_NODE::GROUP )
        currentNode = currentNode->m_Children.empty() ? nullptr : currentNode->m_Children.back();
    else
        currentNode = owningMarker( currentNode );

    RC_TREE_NODE* nextMarker = nullptr;
    bool          trigger = currentNode == nullptr;

    for( RC_TREE_NODE* candidate : m_markers )
    {
        if( candidate == currentNode )
        {
            trigger = true;
        }
        else if( trigger )
        {
            nextMarker = candidate;
            break;
        }
    }

    if( nextMarker )
    {
        m_view->UnselectAll();
        m_view->Select( ToItem( nextMarker ) );
    }
}


void RC_TREE_MODEL::SelectMarker( const MARKER_BASE* aMarker )
{
    wxCHECK( !m_view->IsFrozen(), /* void */ );

    for( RC_TREE_NODE* candidate : m_markers )
    {
        if( candidate->m_RcItem->GetParent() == aMarker )
        {
            m_view->UnselectAll();
            m_view->Select( ToItem( candidate ) );
            return;
        }
    }
}


void RC_TREE_MODEL::CenterMarker( const MARKER_BASE* aMarker )
{
    wxCHECK( !m_view->IsFrozen(), /* void */ );

    for( RC_TREE_NODE* candidate : m_markers )
    {
        if( candidate->m_RcItem->GetParent() == aMarker )
        {
            m_view->EnsureVisible( ToItem( candidate ) );
            return;
        }
    }
}
