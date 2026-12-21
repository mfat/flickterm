/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

/* The preferences dialog over @settings: Appearance (style, light and dark
 * themes, font, cursor) and Behavior (closing, scrollback, startup). */
AdwDialog *flick_preferences_new (GSettings *settings);

G_END_DECLS
