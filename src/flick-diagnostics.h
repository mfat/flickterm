/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A record of what went wrong, for the user to share: crashes, freezes,
 * warnings, and runs that ended without closing. It is a small file in the
 * user's state directory, written as things happen, so that it survives the
 * application being killed. Never in it: what terminals show, commands. */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* First thing in main(): warnings are kept from here on. Writes nothing yet. */
void   flick_diagnostics_init     (void);
/* This process is the one with the windows: open the record. */
void   flick_diagnostics_start    (const char *version);
/* Watch for freezes, while there are windows. */
void   flick_diagnostics_watch    (gboolean on);
/* The application closes as it should. */
void   flick_diagnostics_stop     (void);

/* The record as text to read, newest last, up to @max bytes. */
char  *flick_diagnostics_events   (gsize max);

/* The three below are apart for tests/test-units.c. */

/* How often to look, and how long without an answer is a freeze. */
void   flick_diagnostics_set_patience (guint each_ms,
                                       guint most_ms);

/* @record with times to read, and a line for each run that ended without
 * closing. @alive says whether a process still runs. */
char  *flick_diagnostics_describe (const char *record,
                                   gboolean  (*alive) (int pid));
/* @text without the user's home folder, name and computer's name. */
char  *flick_diagnostics_redact   (const char *text,
                                   const char *home,
                                   const char *user,
                                   const char *host);

/* The report, and the dialog that shows it (flick-diagnostics-report.c). */
char  *flick_diagnostics_report   (GtkApplication *app);
void   flick_diagnostics_present  (GtkApplication *app);

G_END_DECLS
