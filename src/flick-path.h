/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* The Windows form of a folder as a shell there names it: "C:/x",
 * "/c/x" (Git Bash, MSYS2), "/cygdrive/c/x", "/mnt/c/x" (WSL), with either
 * slash, as "C:\x". NULL for one that is on no drive. */
char *flick_path_to_windows (const char *path);

G_END_DECLS
