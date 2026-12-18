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

#ifndef SEARCH_EVERYWHERE_H
#define SEARCH_EVERYWHERE_H

#include <memory>
#include <vector>

#include <wx/dialog.h>
#include <wx/timer.h>

class EDA_DRAW_FRAME;
class SEARCH_HANDLER;
class TOOL_ACTION;
class wxListCtrl;
class wxListEvent;
class wxTextCtrl;
class wxToggleButton;


/**
 * IntelliJ-style "Search Everywhere" popup (double-Shift).
 *
 * The frame's search handlers (the same ones that back the Search panel) provide the
 * object tabs; an extra "Actions" tab lists every command of the editor (the command palette).
 * The popup is modeless and dismisses itself when it loses activation (a click elsewhere);
 * the chosen hit is acted upon by Execute() once it has been hidden.
 */
class SEARCH_EVERYWHERE_DIALOG : public wxDialog
{
public:
    SEARCH_EVERYWHERE_DIALOG( EDA_DRAW_FRAME* aFrame,
                              std::vector<std::shared_ptr<SEARCH_HANDLER>> aHandlers,
                              bool aActionsOnly );
    ~SEARCH_EVERYWHERE_DIALOG() override;

    /// Show the popup (modeless).  It destroys itself when dismissed or after acting on the
    /// chosen hit.
    void Popup();

    /// Act on the chosen hit.
    void Execute();

    /// Install/remove the application-wide double-Shift detector (reference counted).
    static void InstallDoubleShiftTrigger();
    static void RemoveDoubleShiftTrigger();

private:
    struct HIT
    {
        SEARCH_HANDLER* handler;
        long            row;
        wxString        title;
        wxString        detail;
        wxString        kind;
        int             score;
        bool            enabled;
    };

    void buildTabs();
    void selectTab( int aTab );
    void refresh();
    void moveSelection( int aDelta );
    void onCharHook( wxKeyEvent& aEvent );
    void onText( wxCommandEvent& aEvent );
    void onTimer( wxTimerEvent& aEvent );
    void onActivate( wxActivateEvent& aEvent );

    /// Hide, then (after the current event) run the chosen hit if \a aAccept, and destroy.
    void finish( bool aAccept );
    void onItemActivated( wxListEvent& aEvent );
    void accept();

    EDA_DRAW_FRAME*                              m_frame;
    std::vector<std::shared_ptr<SEARCH_HANDLER>> m_handlers;   // [0] is the actions handler
    std::vector<wxToggleButton*>                 m_tabButtons; // [0] is "All"
    int                                          m_tab;
    wxTextCtrl*                                  m_query;
    wxListCtrl*                                  m_list;
    wxTimer                                      m_debounce;
    std::vector<HIT>                             m_hits;
    int                                          m_chosen;
    bool                                         m_closing;
    bool                                         m_wasActive = false;
};

#endif // SEARCH_EVERYWHERE_H
