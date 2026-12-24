/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <gdk/gdk.h>

G_BEGIN_DECLS

/* Write the compiled-in files @names (paths under @prefix in flickterm's
 * GResource) to a directory of the user's cache named after @kind and
 * their contents, once, and return it (NULL on failure). For what other
 * programs or libraries read from disk: shell scripts, fonts. In Flatpak
 * the cache is under ~/.var/app, which the host sees too. */
char *flick_resources_extract (const char         *prefix,
                               const char * const *names,
                               const char         *kind);

/* Flickterm's own icons (data/icons/actions), for @display. */
void  flick_resources_add_icons (GdkDisplay *display);

G_END_DECLS
