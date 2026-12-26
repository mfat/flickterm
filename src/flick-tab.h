/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

#include "flick-guest.h"
#include "flick-pane.h"

G_BEGIN_DECLS

#define FLICK_TYPE_TAB (flick_tab_get_type ())
G_DECLARE_FINAL_TYPE (FlickTab, flick_tab, FLICK, TAB, AdwBin)

typedef enum {
  FLICK_SPLIT_RIGHT,   /* where the new one goes */
  FLICK_SPLIT_DOWN,
  FLICK_SPLIT_LEFT,
  FLICK_SPLIT_UP,
  FLICK_SPLIT_AUTO,    /* along the active pane's longer side */
} FlickSplit;

/* A tab: panes in a binary tree of GtkPaned, the widget tree being the split
 * tree. Plugins' widgets can be among them (FlickGuest). The active pane
 * stays the active one while the keyboard is in a guest: it is what the
 * terminal commands act on. "empty" can leave guests behind, to take out. A pane whose program exits is removed; the tab emits "empty" when
 * its last pane is gone, "typed" when the user types into any of them,
 * "active-changed" when another pane (or none) is the active one,
 * "panes-changed" when one has come or gone.
 * Property "title": the active pane's title. */
FlickTab   *flick_tab_new              (FlickPane       *first);

FlickPane  *flick_tab_get_active       (FlickTab        *self);
const char *flick_tab_get_title        (FlickTab        *self);
/* One of its terminals reports progress: also "notify::working". */
gboolean    flick_tab_get_working      (FlickTab        *self);
GList      *flick_tab_get_panes        (FlickTab        *self);   /* (transfer container) */

/* Put @pane next to the active one, and make it active. */
void        flick_tab_split            (FlickTab        *self,
                                        FlickPane       *pane,
                                        FlickSplit       split);
/* Take @pane out of the tree (its program is hung up on when it goes). */
void        flick_tab_remove_pane      (FlickTab        *self,
                                        FlickPane       *pane);

/* The same with a plugin's widget: next to the active pane, with the
 * keyboard in it. */
void        flick_tab_add_guest        (FlickTab        *self,
                                        FlickGuest      *guest,
                                        FlickSplit       split);
void        flick_tab_remove_guest     (FlickTab        *self,
                                        FlickGuest      *guest);
GList      *flick_tab_get_guests       (FlickTab        *self);   /* (transfer container) */
/* The guest that had the keyboard last, or NULL if a pane did. */
FlickGuest *flick_tab_get_current_guest (FlickTab       *self);
/* Panes and guests. */
guint       flick_tab_count_parts      (FlickTab        *self);

void        flick_tab_focus_direction  (FlickTab        *self,
                                        GtkDirectionType direction);
/* Move a pane or guest to a side of another, in the same tab. What runs in it
 * goes on, and for plugins no terminal has come or gone. */
void        flick_tab_move_split       (FlickTab        *self,
                                        GtkWidget       *leaf,
                                        GtkWidget       *target,
                                        FlickSplit       side);
/* The one with the keyboard, past its neighbour on that side. */
void        flick_tab_move_direction   (FlickTab        *self,
                                        GtkDirectionType direction);
void        flick_tab_resize           (FlickTab        *self,
                                        GtkDirectionType direction);
void        flick_tab_equalize         (FlickTab        *self);
/* Show the active pane alone, or every pane again. */
void        flick_tab_toggle_zoom      (FlickTab        *self);
/* Maximize @pane (making it active), or restore if one is maximized. */
void        flick_tab_zoom_pane        (FlickTab        *self,
                                        FlickPane       *pane);
void        flick_tab_zoom_guest       (FlickTab        *self,
                                        FlickGuest      *guest);
/* Take @pane out of the tree with its program still running, to put it
 * elsewhere. (transfer full) */
FlickPane  *flick_tab_take_pane        (FlickTab        *self,
                                        FlickPane       *pane);
gboolean    flick_tab_get_zoomed       (FlickTab        *self);

/* Session restore: the split tree with each pane's directory, and a tab
 * rebuilt from it (each pane a new shell in its directory). */
GVariant   *flick_tab_save             (FlickTab           *self);
FlickTab   *flick_tab_new_from_saved   (GVariant           *saved,
                                        const char * const *env,
                                        const char         *fallback_cwd);

G_END_DECLS
