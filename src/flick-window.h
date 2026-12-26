/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

#include "flick-application.h"
#include "flick-guest.h"
#include "flick-pane.h"
#include "flickterm-plugin.h"

G_BEGIN_DECLS

#define FLICK_TYPE_WINDOW (flick_window_get_type ())
G_DECLARE_FINAL_TYPE (FlickWindow, flick_window, FLICK, WINDOW, AdwApplicationWindow)

/* A window without tabs. Its terminals get @envp, and start in @cwd unless
 * they open next to another terminal (then they take its directory). The
 * window closes with its last tab. */
FlickWindow *flick_window_new     (FlickApplication   *app,
                                   const char * const *envp,
                                   const char         *cwd);

/* Open a tab running @command (NULL: the user's shell) in @cwd (NULL: the
 * window's), and select it. */
FlickPane   *flick_window_new_tab (FlickWindow        *self,
                                   const char * const *command,
                                   const char         *cwd);

/* A window made ahead of time (background mode's spare) is being asked for
 * now: FLICKTERM_STARTUP_TIME measures from here. */
void         flick_window_note_request (FlickWindow *self);

/* A tab with @profile (NULL: none, not even the default). */
FlickPane   *flick_window_new_tab_with_profile (FlickWindow        *self,
                                                const char * const *command,
                                                const char         *cwd,
                                                const FlickProfile *profile);

/* Session restore: the window's tabs, splits, directories and size, and
 * a window rebuilt from them. */
GVariant    *flick_window_save           (FlickWindow        *self);
FlickWindow *flick_window_new_from_saved (FlickApplication   *app,
                                          GVariant           *saved,
                                          const char * const *envp);

/* Bring @pane into view: its tab selected, the window raised, focus. */
void         flick_window_show_pane    (FlickWindow *self,
                                        FlickPane   *pane);

/* For plugins (flickterm-plugin.h): panels and widget tabs. */
void         flick_window_set_program_controls (FlickWindow *self, const char *title, GMenuModel *menu,
                                                GtkWidget *buttons);
void         flick_window_add_controls   (FlickWindow *self, GtkWidget *button, GtkWidget *bar,
                                          const char *id, const char *title, gboolean start);
void         flick_window_add_bar        (FlickWindow *self, GtkWidget *bar);
/* A line above the terminals for something the user should know: hidden
 * until there is. */
AdwBanner   *flick_window_get_banner     (FlickWindow *self);
void         flick_window_remove_control (FlickWindow *self, GtkWidget *widget);
void         flick_window_show_control   (FlickWindow *self, GtkWidget *button, gboolean show);
gboolean     flick_window_run_with_header (FlickWindow *self, const char *action);
void         flick_window_add_panel      (FlickWindow            *self,
                                          GtkWidget              *widget,
                                          const char             *title,
                                          const char             *icon_name,
                                          FlicktermPanelPosition  position);
void         flick_window_remove_panel   (FlickWindow            *self,
                                          GtkWidget              *widget);
void         flick_window_add_widget_tab (FlickWindow            *self,
                                          GtkWidget              *widget,
                                          const char             *title);
/* Bring a panel into view, or hide the panels in its place. */
void         flick_window_show_panel     (FlickWindow            *self,
                                          GtkWidget              *widget,
                                          gboolean                show);
/* The plugins' items in the window's main menu or its terminals'. */
GMenu       *flick_window_get_plugin_menu (FlickWindow           *self,
                                           FlicktermMenu          menu);
/* A terminal at @place, made active: @command (NULL: the shell, or what
 * @profile says) in @cwd (NULL: the active terminal's), with the strings of
 * @env ("NAME=value") on top of the window's environment. */
FlickPane   *flick_window_open_pane      (FlickWindow            *self,
                                          FlicktermPlace          place,
                                          const char * const     *command,
                                          const char             *cwd,
                                          const char * const     *env,
                                          const FlickProfile     *profile);
/* Close the tab of a widget given to flick_window_add_widget_tab(), in
 * whichever window it is now. FALSE if it is in none. */
/* The same beside or under the active terminal; a tab if there is none.
 * flick_window_remove_widget_tab() is for both. */
void         flick_window_add_widget_split  (FlickWindow         *self,
                                             GtkWidget           *widget,
                                             const char          *title,
                                             FlicktermPlace       place);
gboolean     flick_window_remove_widget_tab (GtkWidget           *widget);
GList       *flick_window_get_panes      (FlickWindow            *self);   /* (transfer container) */
/* Signals: "panes-changed" when a pane has come or gone, and with it or not
 * "active-pane-changed": it may be another pane now, or none. Comes
 * in the middle of changes to the tabs: act on it later. */
FlickPane   *flick_window_get_active_pane (FlickWindow           *self);
AdwTabView  *flick_window_get_tab_view    (FlickWindow           *self);

/* The dropdown terminal: its place and size are set, so no minimize and
 * maximize buttons and no full screen. */
void         flick_window_set_dropdown    (FlickWindow           *self);
/* The dropdown's overlay mode: maximized, see-through, terminals in the
 * top @height pixels, clicks below pass through (flick-dropdown.c). */
void         flick_window_set_overlay     (FlickWindow           *self,
                                           int                    height);
/* A see-through window's content can slide in from the top edge, at its
 * full size (flick-slide.c): @part of it shows, 0 to 1. An overlay can;
 * another window once allowed to. */
void         flick_window_allow_slide     (FlickWindow           *self);
gboolean     flick_window_can_slide       (FlickWindow           *self);
void         flick_window_set_slide       (FlickWindow           *self,
                                           double                 part);

/* For a pane's own header buttons. */
void         flick_window_close_guest (FlickWindow *self,
                                       FlickGuest  *guest);
void         flick_window_zoom_guest  (FlickWindow *self,
                                       FlickGuest  *guest);
void         flick_window_close_pane (FlickWindow *self,
                                      FlickPane   *pane);
void         flick_window_zoom_pane  (FlickWindow *self,
                                      FlickPane   *pane);
void         flick_window_move_pane  (FlickWindow *self,
                                      FlickPane   *pane,
                                      gboolean     new_window);

/* The focus to @target, also if @button (whose menu closed, or a tab) gets
 * it right after. */
void       flick_window_keep_focus         (FlickWindow            *self,
                                            GtkWidget              *button,
                                            GtkWidget              *target);

G_END_DECLS
