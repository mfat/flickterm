/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Programs on the host, from a Flatpak sandbox: a terminal there runs the
 * user's shell on the host, not the runtime's /bin/sh. As Kwi does it:
 * Flatpak's HostCommand D-Bus call directly (no flatpak-spawn process),
 * with a pseudo terminal opened in the sandbox and its terminal side as the
 * program's standard input, output and error; resizing stays local. */
#pragma once

#include <gtkghostty.h>

G_BEGIN_DECLS

/* Running in a Flatpak sandbox. */
gboolean       flick_host_is_sandboxed (void);

/* Start @argv (NULL: the user's login shell, as the host's passwd says) on
 * the host in @cwd, with @env (NULL-terminated "KEY=VALUE") added to the
 * host session's environment. Exit and status come as for a spawned
 * program (GtkGhosttyPty::exited). */
GtkGhosttyPty *flick_host_spawn        (const char * const *argv,
                                        const char * const *env,
                                        const char         *cwd,
                                        guint               columns,
                                        guint               rows,
                                        GError            **error);

/* Hang up on a host program's process group (SIGHUP), as closing does. */
void           flick_host_terminate    (GtkGhosttyPty      *pty);

/* Ask the host about a host program's terminal (the sandbox cannot see
 * host processes): whether a program other than the idle shell is in the
 * foreground, its name, and the foreground job's working directory. Runs a
 * short script on the host; gives up after a second. FALSE if the host
 * could not tell. */
gboolean       flick_host_inspect      (GtkGhosttyPty      *pty,
                                        gboolean           *busy,
                                        char              **program,
                                        char              **cwd);

/* A pty from flick_host_spawn(). */
gboolean       flick_host_owns         (GtkGhosttyPty      *pty);

G_END_DECLS
