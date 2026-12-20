/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

#include "flick-application.h"

G_BEGIN_DECLS

#define FLICK_TYPE_WINDOW (flick_window_get_type ())
G_DECLARE_FINAL_TYPE (FlickWindow, flick_window, FLICK, WINDOW, AdwApplicationWindow)

/* A window running @command (NULL: the user's shell) in @cwd with @envp. */
FlickWindow *flick_window_new (FlickApplication   *app,
                               const char * const *command,
                               const char * const *envp,
                               const char         *cwd);

/* Keep @cmdline open until the window's program exits, and hand back its
 * exit status: the launching process waits for the command. */
void         flick_window_hold_command_line (FlickWindow             *self,
                                             GApplicationCommandLine *cmdline);

G_END_DECLS
