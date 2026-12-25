/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define FLICK_TYPE_GUEST (flick_guest_get_type ())
G_DECLARE_FINAL_TYPE (FlickGuest, flick_guest, FLICK, GUEST, AdwBin)

/* A plugin's widget among a tab's terminals (FlickTab), under a header like
 * theirs. It emits "focus-entered" when the keyboard comes to it. */
FlickGuest *flick_guest_new         (GtkWidget  *widget,
                                     const char *title);
GtkWidget  *flick_guest_get_widget  (FlickGuest *self);
const char *flick_guest_get_title   (FlickGuest *self);
/* Let go of the widget, to put it elsewhere. (transfer full) */
GtkWidget  *flick_guest_take_widget (FlickGuest *self);
/* The guest @widget is in, or NULL. */
FlickGuest *flick_guest_of          (GtkWidget  *widget);

void        flick_guest_set_state   (FlickGuest *self,
                                     gboolean    active,
                                     gboolean    zoomed);

G_END_DECLS
