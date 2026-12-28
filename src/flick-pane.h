/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>
#include <gtkghostty.h>

#include "flick-application.h"
#include "flick-profile.h"

G_BEGIN_DECLS

#define FLICK_TYPE_PANE (flick_pane_get_type ())
G_DECLARE_FINAL_TYPE (FlickPane, flick_pane, FLICK, PANE, AdwBin)

/* One terminal running @command (NULL: the user's shell) in @cwd with @envp.
 *
 * Signals: "exited" (int status) once its program has ended, so its tab can
 * remove it; "focus-entered" when the terminal gets keyboard focus;
 * "typed" when the user types into it; "command-done" (command, has exit
 * code, exit code, duration in ms) when a command finishes (shell
 * integration); "notify-request" (title, body) when its program asks for a
 * desktop notification.
 * Property "title": the title the terminal's program set, else the command
 * the pane was started with, else the user, host and directory. */
FlickPane          *flick_pane_new               (const char * const *command,
                                                  const char * const *envp,
                                                  const char         *cwd);

/* With a profile (flick-profile.h); flick_pane_new() uses the default
 * profile, if any. */
FlickPane          *flick_pane_new_with_profile  (const char * const *command,
                                                  const char * const *envp,
                                                  const char         *cwd,
                                                  const FlickProfile *profile);
const char         *flick_pane_get_profile_id    (FlickPane          *self);
/* Its program reports progress, and no failure: also "notify::working". */
gboolean            flick_pane_get_working       (FlickPane          *self);

GtkGhosttyTerminal *flick_pane_get_terminal      (FlickPane          *self);
const char         *flick_pane_get_title         (FlickPane          *self);

/* Where a new terminal next to this one should start: the directory the
 * shell reported (OSC 7), else the one the system knows, else NULL. */
char               *flick_pane_get_directory     (FlickPane          *self);

/* For plugins: @text to the program as a paste, without the question about
 * risky ones, and Enter after it if @run. FALSE if no program runs. */
gboolean            flick_pane_send_text         (FlickPane          *self,
                                                  const char         *text,
                                                  gboolean            run);

/* As the user's own paste: a risky one is asked about first. */
gboolean            flick_pane_paste             (FlickPane          *self,
                                                  const char         *text);
gboolean            flick_pane_send_input        (FlickPane          *self,
                                                  GBytes             *data);
/* Has its shell go to @directory. FALSE, and nothing typed, while a program
 * runs in it, or when it was not started with a shell that is known. */
gboolean            flick_pane_change_directory  (FlickPane          *self,
                                                  const char         *directory);
/* The program's side: its "output" signal; NULL if it did not start. */
GtkGhosttyPty      *flick_pane_get_pty           (FlickPane          *self);
/* How the program of @terminal ended, also once the pane is gone. */
gboolean            flick_pane_get_exit_status   (GtkGhosttyTerminal *terminal,
                                                  int                *status);

/* A program other than the idle shell is running; *program its name. */
gboolean            flick_pane_is_busy           (FlickPane          *self,
                                                  char              **program);

/* Its program runs on another machine (ssh and the like), so that the files
 * it names are not here. */
gboolean            flick_pane_is_elsewhere      (FlickPane          *self);

/* Erase the screen and the history / reset the terminal in full; a shell
 * at its prompt draws it again. */
void                flick_pane_clear             (FlickPane          *self);
void                flick_pane_reset             (FlickPane          *self);

/* Hang up on the program (it gets SIGHUP), as closing a terminal does. */
void                flick_pane_terminate         (FlickPane          *self);

/* Keep @cmdline open until the program exits and hand back its status (129
 * if the pane goes away first): the launching process waits for it. */
void                flick_pane_hold_command_line (FlickPane               *self,
                                                  GApplicationCommandLine *cmdline,
                                                  FlickApplication        *app);

/* Find: show the find box (with the selection, if one line), find @text
 * towards older (@backwards) or newer output, or end the search. */
void                flick_pane_find_start        (FlickPane          *self);
gboolean            flick_pane_find              (FlickPane          *self,
                                                  const char         *text,
                                                  gboolean            backwards);
/* On to the next hit of the last search, or start one. */
void                flick_pane_find_again        (FlickPane          *self,
                                                  gboolean            backwards);
void                flick_pane_find_stop         (FlickPane          *self);

/* Scroll to the top or bottom, or a page up or down. */
void                flick_pane_scroll            (FlickPane          *self,
                                                  GtkScrollType       scroll);
/* Scroll by shell prompts (negative: older). Needs shell integration. */
void                flick_pane_scroll_to_prompt  (FlickPane          *self,
                                                  int                 prompts);

/* How the pane shows itself in its tab: the header (title, maximize, move,
 * close) only while the tab is split; dimmed while another pane is active. */
void                flick_pane_set_split_state   (FlickPane          *self,
                                                  gboolean            split,
                                                  gboolean            active,
                                                  gboolean            zoomed);

G_END_DECLS
