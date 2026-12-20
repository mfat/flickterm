/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define FLICK_TYPE_APPLICATION (flick_application_get_type ())
G_DECLARE_FINAL_TYPE (FlickApplication, flick_application, FLICK, APPLICATION, AdwApplication)

FlickApplication *flick_application_new (void);

/* Startup timing: call once at the top of main(); with FLICKTERM_STARTUP_TIME
 * set, the first window prints how long it took to its first painted frame. */
void    flick_startup_mark    (void);
gint64  flick_startup_elapsed (void);

G_END_DECLS
