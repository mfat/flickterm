/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What only macOS has (flick-macos.m). For the dropdown terminal: the global
 * hotkey with RegisterEventHotKey (no Accessibility permission), and placement
 * of its window along the top of the screen, over full-screen apps, on every
 * Space. For shortcuts: keys by their Latin letter. */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

gboolean flick_macos_hotkey_start   (guint            keyval,
                                     GdkModifierType  mods,
                                     void           (*fire) (void));
void     flick_macos_hotkey_stop    (void);
void     flick_macos_place_dropdown (GdkSurface      *surface,
                                     int              height_percent);
/* What the key @keycode types without modifiers in the Latin keyboard layout
 * the user had last, 0 when that is no character of ASCII. */
guint    flick_macos_latin_keyval   (guint            keycode);
/* A font file for this process only (Pango's CoreText backend cannot add one). */
gboolean flick_macos_register_font  (const char      *path);

G_END_DECLS
