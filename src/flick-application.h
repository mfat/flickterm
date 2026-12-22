/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define FLICK_TYPE_APPLICATION (flick_application_get_type ())
G_DECLARE_FINAL_TYPE (FlickApplication, flick_application, FLICK, APPLICATION, AdwApplication)

FlickApplication *flick_application_new (void);

typedef struct _FlickPane FlickPane;
typedef struct _FlickWindow FlickWindow;

/* @window is about to close: if it is the last, its layout is saved for
 * session restore (when that is on). */
void       flick_application_window_closing (FlickApplication *self,
                                             FlickWindow      *window);

/* Whether @window is the one background mode keeps ready. */
gboolean   flick_application_is_spare     (FlickApplication *self,
                                           FlickWindow      *window);

/* A desktop notification about @pane; clicking it shows that terminal. */
void       flick_application_notify       (FlickApplication *self,
                                           FlickPane        *pane,
                                           const char       *title,
                                           const char       *body);

/* The settings, or NULL when the schema is not installed (defaults apply). */
GSettings *flick_application_get_settings (FlickApplication *self);

/* This process's own command (-e) exit status, which main() returns: a
 * primary instance's GApplicationCommandLine always reports 0 while it has
 * windows open. */
void flick_application_set_exit_status (FlickApplication *self,
                                        int               status);
int  flick_application_get_exit_status (FlickApplication *self);

/* Startup timing: call once at the top of main(); with FLICKTERM_STARTUP_TIME
 * set, the first window prints how long it took to its first painted frame. */
void    flick_startup_mark    (void);
gint64  flick_startup_elapsed (void);
/* With FLICKTERM_STARTUP_TIME set: print the time since main() and @step. */
void    flick_startup_step    (const char *step);

/* A second display (the dropdown through XWayland) gets flickterm's styles. */
void flick_application_style_display (GdkDisplay *display);

/* Stop the dropdown's global hotkey while one is recorded; FALSE restarts it. */
void flick_application_pause_hotkey (FlickApplication *self,
                                     gboolean          paused);

G_END_DECLS
