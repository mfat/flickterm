/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What a terminal's program is doing, per platform: whether something other
 * than the idle shell is running in it, and its working directory. */
#pragma once

#include <glib.h>
#include <gtkghostty.h>

G_BEGIN_DECLS

/* TRUE when a program other than the idle shell runs in @pty. *@program
 * (optional) gets its name, when the platform can tell, else NULL.
 *
 * POSIX: the PTY's foreground process group is not the shell's own.
 * Windows: the shell has a child process (pseudo consoles have no
 * foreground process). */
gboolean flick_process_is_busy (GtkGhosttyPty *pty,
                                char         **program);

/* The working directory of @pty's program as the system sees it (the
 * foreground job's, if any), or NULL where the platform cannot tell.
 * Programs that report their directory with OSC 7 are better asked that
 * way: see gtk_ghostty_terminal_get_current_directory_uri(). */
char    *flick_process_get_cwd (GtkGhosttyPty *pty);

/* Local foreground group leader, including a directly launched program. */
int flick_process_foreground (GtkGhosttyPty *pty, char **name, guint64 *started);

G_END_DECLS
