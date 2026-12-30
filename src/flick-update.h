/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Says when there is a newer Flickterm: a bar at the top of a window, until
 * the user closes it. Asks GitHub which release is the latest, once a day,
 * and nothing at all while the "notify-updates" setting is off. It downloads
 * nothing: the bar's button opens the release's page. */
#pragma once

#include "flick-application.h"

G_BEGIN_DECLS

void flick_update_start (FlickApplication *app);
void flick_update_stop  (void);

/* The menu's Check for Updates, whose @action this is: at once, whatever the
 * setting, with a dialog that says what came of it. */
void flick_update_check_now (GSimpleAction *action);

G_END_DECLS
