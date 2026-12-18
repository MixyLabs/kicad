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

#include <widgets/search_everywhere.h>

#include <algorithm>
#include <map>

#include <eda_draw_frame.h>
#include <hotkeys_basic.h>
#include <string_utils.h>
#include <tool/action_manager.h>
#include <tool/actions.h>
#include <tool/selection.h>
#include <tool/tool_action.h>
#include <tool/tool_manager.h>
#include <widgets/search_pane.h>
#include <widgets/ui_common.h>

#include <wx/app.h>
#include <wx/eventfilter.h>
#include <wx/listctrl.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tglbtn.h>
#include <wx/tokenzr.h>
#include <wx/toplevel.h>
#include <wx/wupdlock.h>

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>     // GetAsyncKeyState()
#endif


namespace
{

/// Most recently run palette actions, newest first (process-wide).
std::vector<std::string> g_recentActions;

/// Last query typed into the popup.
wxString g_lastQuery;


/**
 * Rank \a aText against \a aQuery: exact > prefix > word-start > substring > acronym >
 * all-words > subsequence.  Zero means no match.
 */
int matchScore( const wxString& aText, const wxString& aQuery )
{
    if( aQuery.IsEmpty() )
        return 1;

    wxString text = aText.Lower();
    wxString query = aQuery.Lower();

    if( text == query )
        return 1000;

    if( text.StartsWith( query ) )
        return 900 - std::min<int>( 100, text.length() - query.length() );

    int pos = text.Find( query );

    if( pos != wxNOT_FOUND )
    {
        bool wordStart = pos == 0 || !wxIsalnum( text[pos - 1] );
        return ( wordStart ? 700 : 500 ) - std::min( 100, pos );
    }

    // Acronym: "ar" matches "Add Rectangle"
    wxString initials;
    bool     atWordStart = true;

    for( wxUniChar c : text )
    {
        if( wxIsalnum( c ) )
        {
            if( atWordStart )
                initials += c;

            atWordStart = false;
        }
        else
        {
            atWordStart = true;
        }
    }

    if( initials.StartsWith( query ) )
        return 450;

    // Every space-separated word appears somewhere
    wxStringTokenizer tokens( query, wxS( " " ), wxTOKEN_STRTOK );
    bool              allWords = tokens.CountTokens() > 1;

    while( allWords && tokens.HasMoreTokens() )
    {
        if( !text.Contains( tokens.GetNextToken() ) )
            allWords = false;
    }

    if( allWords )
        return 350;

    // Characters in order
    size_t qi = 0;
    size_t first = 0;
    size_t last = 0;

    for( size_t ti = 0; ti < text.length() && qi < query.length(); ++ti )
    {
        if( text[ti] == query[qi] )
        {
            if( qi == 0 )
                first = ti;

            last = ti;
            ++qi;
        }
    }

    // Scattered letters are a weak match; the more spread out, the weaker.
    if( qi == query.length() && query.length() >= 2 )
        return 100 - std::min<int>( 90, ( last - first + 1 ) - query.length() );

    return 0;
}


/**
 * The command palette: every user-facing action handled by a tool in this editor.
 */
class ACTION_SEARCH_HANDLER : public SEARCH_HANDLER
{
public:
    ACTION_SEARCH_HANDLER( EDA_DRAW_FRAME* aFrame ) :
            SEARCH_HANDLER( _( "Actions" ) ),
            m_frame( aFrame )
    {
        m_columns.emplace_back( _( "Action" ), 6, wxLIST_FORMAT_LEFT );
        m_columns.emplace_back( _( "Description" ), 8, wxLIST_FORMAT_LEFT );
        m_columns.emplace_back( _( "Hotkey" ), 2, wxLIST_FORMAT_RIGHT );
    }

    int Search( const wxString& aQuery ) override
    {
        m_hits.clear();

        TOOL_MANAGER* toolMgr = m_frame->GetToolManager();

        if( !toolMgr )
            return 0;

        ACTION_MANAGER* actionMgr = toolMgr->GetActionManager();
        SELECTION&      selection = m_frame->GetCurrentSelection();

        for( const auto& [name, action] : actionMgr->GetActions() )
        {
            wxString friendly = action->GetFriendlyName();

            if( friendly.IsEmpty() || action == &ACTIONS::searchEverywhere
                    || action == &ACTIONS::findAction )
            {
                continue;
            }

            // Only actions some tool of this editor can handle
            if( !name.starts_with( "common." ) )
            {
                size_t dot = name.rfind( '.' );

                if( dot == std::string::npos || !toolMgr->FindTool( name.substr( 0, dot ) ) )
                    continue;
            }

            int score = matchScore( friendly, aQuery );

            if( !score )
            {
                wxString desc = action->GetDescription().Lower();
                wxStringTokenizer tokens( aQuery.Lower(), wxS( " " ), wxTOKEN_STRTOK );
                bool              all = tokens.HasMoreTokens();

                while( all && tokens.HasMoreTokens() )
                    all = desc.Contains( tokens.GetNextToken() );

                score = all ? 60 : 0;
            }

            auto recent = std::find( g_recentActions.begin(), g_recentActions.end(), name );

            if( aQuery.IsEmpty() && recent == g_recentActions.end() )
                continue;

            if( !score )
                continue;

            if( recent != g_recentActions.end() )
                score += 50 - std::min<int>( 49, recent - g_recentActions.begin() );

            bool enabled = true;

            if( const ACTION_CONDITIONS* cond = actionMgr->GetCondition( *action ) )
            {
                if( cond->enableCondition )
                    enabled = cond->enableCondition( selection );
            }

            m_hits.push_back( { action, score, enabled } );
        }

        std::stable_sort( m_hits.begin(), m_hits.end(),
                          []( const ACTION_HIT& a, const ACTION_HIT& b )
                          {
                              // Disabled actions sink, but a good match that's disabled
                              // still beats a few scattered letters.
                              int aRank = a.score - ( a.enabled ? 0 : 300 );
                              int bRank = b.score - ( b.enabled ? 0 : 300 );

                              if( aRank != bRank )
                                  return aRank > bRank;

                              if( a.enabled != b.enabled )
                                  return a.enabled;

                              return a.action->GetFriendlyName() < b.action->GetFriendlyName();
                          } );

        return (int) m_hits.size();
    }

    wxString GetResultCell( int aRow, int aCol ) override
    {
        if( aRow < 0 || aRow >= (int) m_hits.size() )
            return wxEmptyString;

        const TOOL_ACTION* action = m_hits[aRow].action;

        switch( aCol )
        {
        case 0:  return action->GetFriendlyName();
        case 1:  return action->GetDescription();
        case 2:  return action->GetHotKey() ? KeyNameFromKeyCode( action->GetHotKey() )
                                            : wxString();
        default: return wxEmptyString;
        }
    }

    void Sort( int aCol, bool aAscending, std::vector<long>* aSelection ) override {}

    bool IsEnabled( long aRow ) const
    {
        return aRow >= 0 && aRow < (long) m_hits.size() && m_hits[aRow].enabled;
    }

    int Score( long aRow ) const { return m_hits[aRow].score; }

    void SelectItems( std::vector<long>& aItemRows ) override
    {
        if( aItemRows.size() != 1 || !IsEnabled( aItemRows[0] ) )
            return;

        TOOL_ACTION* action = m_hits[aItemRows[0]].action;

        std::erase( g_recentActions, action->GetName() );
        g_recentActions.insert( g_recentActions.begin(), action->GetName() );

        if( g_recentActions.size() > 30 )
            g_recentActions.resize( 30 );

        m_frame->GetToolManager()->RunAction( *action );
    }

private:
    struct ACTION_HIT
    {
        TOOL_ACTION* action;
        int          score;
        bool         enabled;
    };

    EDA_DRAW_FRAME*         m_frame;
    std::vector<ACTION_HIT> m_hits;
};


/**
 * Detects a quick press-release-press of Shift with nothing in between, anywhere in an
 * editor frame, and runs ACTIONS::searchEverywhere there.
 */
class DOUBLE_SHIFT_FILTER : public wxEventFilter
{
public:
    int FilterEvent( wxEvent& aEvent ) override
    {
        wxEventType type = aEvent.GetEventType();

        if( type == wxEVT_KEY_DOWN )
        {
            wxKeyEvent& keyEvent = static_cast<wxKeyEvent&>( aEvent );

            if( keyEvent.GetKeyCode() != WXK_SHIFT )
            {
                m_armed = false;
                m_shiftDown = false;
                return Event_Skip;
            }

            if( keyEvent.IsAutoRepeat() || m_shiftDown )
                return Event_Skip;

            m_shiftDown = true;
            m_shiftUsed = false;

            wxLongLong now = wxGetUTCTimeMillis();
            m_shiftPressed = now;

            if( m_armed && now - m_lastRelease < 400 )
            {
                m_armed = false;
                trigger( aEvent.GetEventObject() );
            }
        }
        else if( type == wxEVT_KEY_UP )
        {
            wxKeyEvent& keyEvent = static_cast<wxKeyEvent&>( aEvent );

            if( keyEvent.GetKeyCode() == WXK_SHIFT && m_shiftDown )
            {
                wxLongLong now = wxGetUTCTimeMillis();

                // Only a quick tap counts; Shift held as a modifier (Shift+click, Shift+drag,
                // a long press) doesn't.
                m_shiftDown = false;
                m_armed = !m_shiftUsed && now - m_shiftPressed < 400;
                m_lastRelease = now;
            }
        }
        else if( type == wxEVT_LEFT_DOWN || type == wxEVT_RIGHT_DOWN
                 || type == wxEVT_MIDDLE_DOWN || type == wxEVT_MOUSEWHEEL
                 || type == wxEVT_LEFT_UP || type == wxEVT_RIGHT_UP || type == wxEVT_MIDDLE_UP
                 || type == wxEVT_LEFT_DCLICK )
        {
            m_armed = false;

            if( m_shiftDown )
                m_shiftUsed = true;
        }

        return Event_Skip;
    }

private:
    void trigger( wxObject* aSource )
    {
        wxWindow* window = wxDynamicCast( aSource, wxWindow );

        if( !window )
            return;

        EDA_DRAW_FRAME* frame = dynamic_cast<EDA_DRAW_FRAME*>( wxGetTopLevelParent( window ) );

        if( !frame || !frame->GetToolManager() || !frame->IsActive() )
            return;

        // Let the key event finish before opening a modal popup
        frame->CallAfter(
                [frame]()
                {
                    frame->GetToolManager()->RunAction( ACTIONS::searchEverywhere );
                } );
    }

    bool       m_armed = false;
    bool       m_shiftDown = false;
    bool       m_shiftUsed = false;      ///< Shift acted as a modifier while held
    wxLongLong m_shiftPressed = 0;
    wxLongLong m_lastRelease = 0;
};


DOUBLE_SHIFT_FILTER* g_doubleShiftFilter = nullptr;
int                  g_doubleShiftUsers = 0;

} // namespace


void SEARCH_EVERYWHERE_DIALOG::InstallDoubleShiftTrigger()
{
    if( g_doubleShiftUsers++ == 0 )
    {
        g_doubleShiftFilter = new DOUBLE_SHIFT_FILTER();
        wxEvtHandler::AddFilter( g_doubleShiftFilter );
    }
}


void SEARCH_EVERYWHERE_DIALOG::RemoveDoubleShiftTrigger()
{
    if( g_doubleShiftUsers > 0 && --g_doubleShiftUsers == 0 )
    {
        wxEvtHandler::RemoveFilter( g_doubleShiftFilter );
        delete g_doubleShiftFilter;
        g_doubleShiftFilter = nullptr;
    }
}


SEARCH_EVERYWHERE_DIALOG::SEARCH_EVERYWHERE_DIALOG(
        EDA_DRAW_FRAME* aFrame, std::vector<std::shared_ptr<SEARCH_HANDLER>> aHandlers,
        bool aActionsOnly ) :
        wxDialog( aFrame, wxID_ANY, _( "Search Everywhere" ), wxDefaultPosition, wxDefaultSize,
                  wxRESIZE_BORDER | wxBORDER_SIMPLE ),
        m_frame( aFrame ),
        m_tab( 0 ),
        m_debounce( this ),
        m_chosen( -1 ),
        m_closing( false ),
        m_outsideClickTimer( this ),
        m_mouseWasDown( true )
{
    m_handlers.push_back( std::make_shared<ACTION_SEARCH_HANDLER>( aFrame ) );

    for( std::shared_ptr<SEARCH_HANDLER>& handler : aHandlers )
        m_handlers.push_back( std::move( handler ) );

    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );
    wxBoxSizer* tabSizer = new wxBoxSizer( wxHORIZONTAL );

    auto addTab =
            [&]( const wxString& aLabel )
            {
                wxToggleButton* btn = new wxToggleButton( this, wxID_ANY, aLabel,
                                                          wxDefaultPosition, wxDefaultSize,
                                                          wxBU_EXACTFIT );
                int index = (int) m_tabButtons.size();

                btn->Bind( wxEVT_TOGGLEBUTTON,
                           [this, index]( wxCommandEvent& )
                           {
                               selectTab( index );
                               m_query->SetFocus();
                           } );
                btn->SetCanFocus( false );
                tabSizer->Add( btn, 0, wxRIGHT, 2 );
                m_tabButtons.push_back( btn );
            };

    addTab( _( "All" ) );

    // Object tabs first, Actions last (like IntelliJ)
    for( size_t ii = 1; ii < m_handlers.size(); ++ii )
        addTab( wxGetTranslation( m_handlers[ii]->GetName() ) );

    addTab( _( "Actions" ) );

    tabSizer->AddStretchSpacer();

    wxStaticText* hint = new wxStaticText( this, wxID_ANY, _( "Tab: next category" ) );
    hint->SetFont( KIUI::GetInfoFont( this ) );
    hint->SetForegroundColour( wxSystemSettings::GetColour( wxSYS_COLOUR_GRAYTEXT ) );
    tabSizer->Add( hint, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8 );

    mainSizer->Add( tabSizer, 0, wxEXPAND | wxALL, 6 );

    m_query = new wxTextCtrl( this, wxID_ANY, g_lastQuery, wxDefaultPosition, wxDefaultSize,
                              wxTE_PROCESS_ENTER );
    m_query->SetHint( _( "Type to search the design or the actions..." ) );
    mainSizer->Add( m_query, 0, wxEXPAND | wxLEFT | wxRIGHT, 6 );

    m_list = new wxListCtrl( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                             wxLC_REPORT | wxLC_NO_HEADER | wxLC_SINGLE_SEL );
    m_list->AppendColumn( wxEmptyString );
    m_list->AppendColumn( wxEmptyString );
    m_list->AppendColumn( wxEmptyString, wxLIST_FORMAT_RIGHT );
    mainSizer->Add( m_list, 1, wxEXPAND | wxALL, 6 );

    SetSizer( mainSizer );

    // Size and place like IntelliJ: wide, near the top of the editor
    wxRect frameRect = aFrame->GetScreenRect();
    int    width = std::clamp( frameRect.width * 6 / 10, FromDIP( 500 ), FromDIP( 900 ) );
    int    height = std::clamp( frameRect.height / 2, FromDIP( 300 ), FromDIP( 520 ) );

    SetSize( width, height );
    SetPosition( wxPoint( frameRect.x + ( frameRect.width - width ) / 2,
                          frameRect.y + frameRect.height / 7 ) );

    m_list->SetColumnWidth( 0, width * 45 / 100 );
    m_list->SetColumnWidth( 1, width * 37 / 100 );
    m_list->SetColumnWidth( 2, width * 15 / 100 );

    Bind( wxEVT_CHAR_HOOK, &SEARCH_EVERYWHERE_DIALOG::onCharHook, this );
    Bind( wxEVT_TIMER, &SEARCH_EVERYWHERE_DIALOG::onTimer, this, m_debounce.GetId() );
    Bind( wxEVT_ACTIVATE, &SEARCH_EVERYWHERE_DIALOG::onActivate, this );
    Bind( wxEVT_TIMER, &SEARCH_EVERYWHERE_DIALOG::onOutsideClickTimer, this,
          m_outsideClickTimer.GetId() );
    m_outsideClickTimer.Start( 50 );
    m_query->Bind( wxEVT_TEXT, &SEARCH_EVERYWHERE_DIALOG::onText, this );
    m_list->Bind( wxEVT_LIST_ITEM_ACTIVATED, &SEARCH_EVERYWHERE_DIALOG::onItemActivated, this );

    selectTab( aActionsOnly ? (int) m_tabButtons.size() - 1 : 0 );

    m_query->SetFocus();
    m_query->SelectAll();
}


SEARCH_EVERYWHERE_DIALOG::~SEARCH_EVERYWHERE_DIALOG()
{
    m_debounce.Stop();
    m_outsideClickTimer.Stop();
    g_lastQuery = m_query->GetValue();
}


void SEARCH_EVERYWHERE_DIALOG::selectTab( int aTab )
{
    int count = (int) m_tabButtons.size();
    m_tab = ( aTab % count + count ) % count;

    for( int ii = 0; ii < count; ++ii )
        m_tabButtons[ii]->SetValue( ii == m_tab );

    refresh();
}


void SEARCH_EVERYWHERE_DIALOG::refresh()
{
    m_debounce.Stop();

    wxString query = m_query->GetValue().Trim().Trim( false );
    int      lastTab = (int) m_tabButtons.size() - 1;

    std::vector<SEARCH_HANDLER*> sources;

    if( m_tab == 0 )
    {
        // All: objects only once something is typed; recent actions always
        if( !query.IsEmpty() )
        {
            for( size_t ii = 1; ii < m_handlers.size(); ++ii )
                sources.push_back( m_handlers[ii].get() );
        }

        sources.push_back( m_handlers[0].get() );
    }
    else if( m_tab == lastTab )
    {
        sources.push_back( m_handlers[0].get() );
    }
    else
    {
        sources.push_back( m_handlers[m_tab].get() );
    }

    m_hits.clear();

    const size_t perSourceCap = m_tab == 0 ? 8 : 500;

    for( SEARCH_HANDLER* handler : sources )
    {
        auto* actions = dynamic_cast<ACTION_SEARCH_HANDLER*>( handler );
        int   count = handler->Search( query );
        int   columns = (int) handler->GetColumns().size();

        std::vector<HIT> hits;

        for( long row = 0; row < count; ++row )
        {
            HIT hit;
            hit.handler = handler;
            hit.row = row;
            hit.title = handler->GetResultCell( row, 0 );
            hit.enabled = actions ? actions->IsEnabled( row ) : true;

            if( actions )
            {
                hit.detail = handler->GetResultCell( row, 1 );
                hit.kind = handler->GetResultCell( row, 2 );
                hit.score = actions->Score( row );
            }
            else
            {
                // Handlers whose first column is the object type ("Local", "Text box", ...)
                // carry the name in the second one.
                int titleCol = 0;

                if( columns > 1 && std::get<0>( handler->GetColumns()[0] ) == wxS( "Type" ) )
                    titleCol = 1;

                hit.title = handler->GetResultCell( row, titleCol );

                for( int col = 0; col < std::min( columns, 3 ); ++col )
                {
                    if( col == titleCol )
                        continue;

                    wxString cell = handler->GetResultCell( row, col );

                    if( cell.IsEmpty() )
                        continue;

                    if( !hit.detail.IsEmpty() )
                        hit.detail << wxS( "  ·  " );

                    hit.detail << cell;
                }

                hit.kind = wxGetTranslation( handler->GetName() );

                // The handler already matched (permissively, on any field); rank on the title.
                hit.score = std::max( 50, matchScore( hit.title, query ) );
            }

            hits.push_back( hit );
        }

        if( !actions )
        {
            std::stable_sort( hits.begin(), hits.end(),
                              []( const HIT& a, const HIT& b )
                              {
                                  if( a.score != b.score )
                                      return a.score > b.score;

                                  return StrNumCmp( a.title, b.title, true ) < 0;
                              } );
        }

        if( hits.size() > perSourceCap )
            hits.resize( perSourceCap );

        m_hits.insert( m_hits.end(), hits.begin(), hits.end() );
    }

    wxWindowUpdateLocker lock( m_list );
    m_list->DeleteAllItems();

    wxColour disabled = wxSystemSettings::GetColour( wxSYS_COLOUR_GRAYTEXT );

    for( size_t ii = 0; ii < m_hits.size(); ++ii )
    {
        const HIT& hit = m_hits[ii];
        long       item = m_list->InsertItem( (long) ii, hit.title );

        m_list->SetItem( item, 1, hit.detail );
        m_list->SetItem( item, 2, hit.kind );

        if( !hit.enabled )
            m_list->SetItemTextColour( item, disabled );
    }

    if( !m_hits.empty() )
    {
        m_list->SetItemState( 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                              wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED );
    }
}


void SEARCH_EVERYWHERE_DIALOG::moveSelection( int aDelta )
{
    int count = m_list->GetItemCount();

    if( count == 0 )
        return;

    long current = m_list->GetNextItem( -1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED );
    long next = std::clamp<long>( current + aDelta, 0, count - 1 );

    m_list->SetItemState( next, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                          wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED );
    m_list->EnsureVisible( next );
}


void SEARCH_EVERYWHERE_DIALOG::onCharHook( wxKeyEvent& aEvent )
{
    int  page = std::max( 1, m_list->GetCountPerPage() - 1 );

    switch( aEvent.GetKeyCode() )
    {
    case WXK_ESCAPE:
        m_closing = true;
        EndModal( wxID_CANCEL );
        return;

    case WXK_TAB:
        selectTab( m_tab + ( aEvent.ShiftDown() ? -1 : 1 ) );
        m_query->SetFocus();
        return;

    case WXK_UP:            moveSelection( -1 );    return;
    case WXK_DOWN:          moveSelection( 1 );     return;
    case WXK_PAGEUP:        moveSelection( -page ); return;
    case WXK_PAGEDOWN:      moveSelection( page );  return;

    case WXK_RETURN:
    case WXK_NUMPAD_ENTER:
        accept();
        return;

    default:
        aEvent.Skip();
    }
}


void SEARCH_EVERYWHERE_DIALOG::onText( wxCommandEvent& aEvent )
{
    m_debounce.StartOnce( 120 );
}


void SEARCH_EVERYWHERE_DIALOG::onTimer( wxTimerEvent& aEvent )
{
    refresh();
}


void SEARCH_EVERYWHERE_DIALOG::onActivate( wxActivateEvent& aEvent )
{
    aEvent.Skip();

    // Behave like a popup: clicking elsewhere dismisses it.
    if( !aEvent.GetActive() && !m_closing && IsModal() )
    {
        m_closing = true;
        CallAfter(
                [this]()
                {
                    if( IsModal() )
                        EndModal( wxID_CANCEL );
                } );
    }
}


void SEARCH_EVERYWHERE_DIALOG::onOutsideClickTimer( wxTimerEvent& aEvent )
{
    wxMouseState state = wxGetMouseState();
    bool         down = state.LeftIsDown() || state.RightIsDown() || state.MiddleIsDown();
    bool         fresh = down && !m_mouseWasDown;

#ifdef __WXMSW__
    // A click shorter than the polling interval is over before we look.  The low bit of
    // GetAsyncKeyState() reports a press since the previous call, so quick (and synthesized)
    // clicks are caught too.
    bool pressedSinceLastPoll = ( ::GetAsyncKeyState( VK_LBUTTON ) & 1 )
                                | ( ::GetAsyncKeyState( VK_RBUTTON ) & 1 )
                                | ( ::GetAsyncKeyState( VK_MBUTTON ) & 1 );

    if( m_primed && pressedSinceLastPoll )
        fresh = true;

    m_primed = true;     // the first poll only clears presses from before the popup opened
#endif

    // Only a fresh press counts (not a button still held from before the popup opened).
    if( fresh && !m_closing && IsModal()
            && !GetScreenRect().Contains( state.GetPosition() ) )
    {
        m_closing = true;
        m_outsideClickTimer.Stop();
        EndModal( wxID_CANCEL );
    }

    m_mouseWasDown = down;
}


void SEARCH_EVERYWHERE_DIALOG::onItemActivated( wxListEvent& aEvent )
{
    accept();
}


void SEARCH_EVERYWHERE_DIALOG::accept()
{
    if( m_debounce.IsRunning() )
        refresh();

    long current = m_list->GetNextItem( -1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED );

    if( current < 0 || current >= (long) m_hits.size() || !m_hits[current].enabled )
    {
        wxBell();
        return;
    }

    m_chosen = (int) current;
    m_closing = true;
    EndModal( wxID_OK );
}


void SEARCH_EVERYWHERE_DIALOG::Execute()
{
    if( m_chosen < 0 || m_chosen >= (int) m_hits.size() )
        return;

    const HIT&        hit = m_hits[m_chosen];
    std::vector<long> rows = { hit.row };

    hit.handler->SelectItems( rows );
}
