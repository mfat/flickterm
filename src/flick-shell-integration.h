/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Shell integration: bash, zsh and fish started by flickterm mark their
 * prompts and report each command and its status (OSC 133) and their
 * working directory (OSC 7), through scripts in data/shell-integration/
 * that also read the user's own startup files. Injected as Ghostty does:
 * bash --posix with ENV, zsh through ZDOTDIR, fish through XDG_DATA_DIRS. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Where the scripts are on disk (written from the compiled-in copies on
 * first use, in a directory named after their contents), or NULL. In the
 * user's cache directory: in Flatpak that is under ~/.var/app, which the
 * host sees too. */
const char *flick_shell_integration_dir   (void);

/* Set up @argv (the shell, alone) and @env for the integration of the
 * shell @argv[0] is, if it is one flickterm knows. TRUE if it did. */
gboolean    flick_shell_integration_apply (GStrv *argv,
                                           GStrv *env);

G_END_DECLS
