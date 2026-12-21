/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The dropdown terminal's global hotkey: the GlobalShortcuts portal on
 * Wayland (the desktop asks the user to confirm it), a key grab on X11,
 * RegisterHotKey on Windows. Not on macOS yet: bind `flickterm --dropdown`
 * in the system's shortcut settings. */
#pragma once

#include "flick-application.h"

G_BEGIN_DECLS

/* Start listening for @accelerator (GTK syntax); FALSE if this platform
 * or key cannot. */
gboolean flick_hotkey_start (FlickApplication *app,
                             const char       *accelerator);
void     flick_hotkey_stop  (void);

/* Remove the desktop file an uninstalled copy added to the user's
 * applications once it would hide an installed one, or its program is gone. */
void     flick_hotkey_tidy_desktop_file (void);

G_END_DECLS
