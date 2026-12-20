/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Start flickterm at login, in the background (flickterm --background), so
 * that even the first window after login opens in a running instance.
 * Linux: an XDG autostart entry. Windows: the user's Run key. macOS: a
 * LaunchAgent. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Add (@enabled) or remove the login item for @app_id. */
gboolean flick_autostart_set (const char *app_id,
                              gboolean    enabled,
                              GError    **error);

/* The running program's path, or NULL if the platform cannot tell. */
char    *flick_autostart_program_path (void);

G_END_DECLS
