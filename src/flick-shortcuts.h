/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct {
  const char *action;     /* detailed action name, e.g. "win.select-tab(3)" */
  const char *accels;     /* GtkShortcutTrigger syntax, "|" between alternatives */
  const char *title;      /* for the shortcuts page (translatable) */
} FlickShortcut;

/* Every default shortcut, in one table: the window installs them, and the
 * preferences page will list and rebind them. */
const FlickShortcut *flick_shortcuts_get_defaults (gsize *n_shortcuts);

/* The defaults alone, with the keys of systems other than a Mac. */
const FlickShortcut *flick_shortcuts_table         (gsize      *n_shortcuts);

/* A Mac's keys for @action, which has @accels elsewhere. On every system, for
 * the tests. */
char                *flick_shortcuts_for_macos      (const char *action,
                                                     const char *accels);

/* What Ctrl is for with the mouse and in the app's own windows. */
#ifdef __APPLE__
# define FLICK_PRIMARY_MASK GDK_META_MASK
#else
# define FLICK_PRIMARY_MASK GDK_CONTROL_MASK
#endif

/* A controller that runs the shortcuts in the capture phase, before the
 * terminal (which takes every key it is given) sees them, added to @widget.
 * It follows the user's changes ("shortcuts" setting). */
GtkEventController  *flick_shortcuts_add_controller (GtkWidget  *widget);

/* The Latin letter, digit or sign on the key at @keycode, for a @keyval from
 * a layout without it (Persian, Russian); 0 when there is none to look for. */
guint                flick_shortcuts_latin_keyval   (GdkDisplay *display,
                                                     guint       keyval,
                                                     guint       keycode);
/* The keyval to save for a combination the user presses to record it. */
guint                flick_shortcuts_recorded_keyval (GdkDisplay *display,
                                                      guint       keyval,
                                                      guint       keycode);

/* The keys for the shortcut at @index of the table: the user's (from the
 * "shortcuts" setting, a{ss} of action to keys, "" for none) or the
 * default. */
char                *flick_shortcuts_get_accels     (gsize       index);
/* The first of the keys for @action ("win.copy"), for showing in a menu;
 * NULL when it has none. */
char                *flick_shortcuts_get_first_accel (const char *action);
/* Set the user's keys for @index ("" for none, NULL for the default); a
 * shortcut already using @accels loses it. Returns that one's title, or
 * NULL. */
const char          *flick_shortcuts_set_accels     (gsize       index,
                                                     const char *accels);
void                 flick_shortcuts_reset_all      (void);

/* A plugin's action: after the table, once for each window that has it, and
 * out again as often. Its keys give way to those in use before it. */
void                 flick_shortcuts_add            (const char *action,
                                                     const char *accels,
                                                     const char *title);
void                 flick_shortcuts_remove         (const char *action);
/* Whether the action at @index is there now (a plugin's can be gone). */
gboolean             flick_shortcuts_is_used        (gsize       index);

/* Whether the widget with the focus gets the keys before the shortcuts of
 * @controller: a plugin's does, a terminal does not. */
void                 flick_shortcuts_set_widget_first (GtkEventController *controller,
                                                       gboolean            widget_first);

/* While a new key combination is being recorded: no window runs its
 * shortcuts. */
void                 flick_shortcuts_set_paused     (gboolean    paused);

G_END_DECLS
