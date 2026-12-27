/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Whether flickterm came through loading its plugins the last time. A plugin
 * that crashes or freezes it there would do so at each start, and Preferences,
 * where it is turned off, could never be reached.
 *
 * A small file in the user's state directory says that plugins are being
 * loaded. If it still does at the next start, and no other flickterm is at it
 * now (it holds a lock), that one did not get through. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* TRUE if the last flickterm to load plugins did not get through. Stays so,
 * also for later starts, until flick_plugins_guard_begin() or _reset(). */
gboolean flick_plugins_guard_tripped (void);
/* Plugins are about to be loaded; again while they are is fine. */
void     flick_plugins_guard_begin   (void);
/* They are, and flickterm runs, or ends as it should. */
void     flick_plugins_guard_end     (void);
/* No plugin is on: what happened before no longer matters. */
void     flick_plugins_guard_reset   (void);

G_END_DECLS
