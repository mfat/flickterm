/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Single instance without D-Bus (macOS has no session bus): a per-user Unix
 * socket. The first instance listens; a later launch sends its command line
 * (arguments, options, working directory, environment), waits until the
 * running instance is done with it, and exits with its exit status, as
 * GApplication's D-Bus handoff does. */
#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

/* Whether flickterm uses the socket instead of D-Bus: on macOS, or anywhere
 * with FLICKTERM_SINGLE_INSTANCE=socket (so it is tested on every CI). */
gboolean        flick_instance_use_socket (void);

/* Hand a launch to the running instance of @app_id. Returns FALSE when none
 * is running (the caller becomes it); else TRUE once the instance is done,
 * with its exit status in *exit_status. */
gboolean        flick_instance_forward    (const char *app_id,
                                           GVariant   *arguments,      /* aay */
                                           GVariant   *options,        /* a{sv} */
                                           GVariant   *platform_data,  /* a{sv} */
                                           int        *exit_status);

/* Become the running instance of @app_id: launches arrive as calls to
 * @command_line with a GApplicationCommandLine that reports to the waiting
 * process when released. NULL if another instance won the race. */
typedef int (*FlickInstanceCommandLineFunc) (GApplication *app, GApplicationCommandLine *cmdline);

GSocketService *flick_instance_listen     (const char                  *app_id,
                                           GApplication                *app,
                                           FlickInstanceCommandLineFunc command_line);

/* Stop listening and remove the socket. */
void            flick_instance_unlisten   (GSocketService *service,
                                           const char     *app_id);

G_END_DECLS
