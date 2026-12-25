/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* The Windows form of a folder as a shell there names it: "C:/x",
 * "/c/x" (Git Bash, MSYS2), "/cygdrive/c/x", "/mnt/c/x" (WSL), with either
 * slash, as "C:\x". NULL for one that is on no drive. */
char *flick_path_to_windows (const char *path);

/* What to type into the interactive shell started as @argv for it to go to
 * the folder @path: clears the line first, ends with Enter. NULL when that
 * is not known: another program, a shell that runs a script, or a name that
 * cannot be typed there. */
char *flick_path_cd_input (const char * const *argv,
                           const char         *path);

/* @path as one word for a command line: as it is, or in quotes if it needs
 * them. NULL if it cannot be typed as text. */
char *flick_path_as_word (const char *path);

G_END_DECLS
