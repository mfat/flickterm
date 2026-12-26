/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-split-drag.h"

#define PREVIEW 0.25   /* of the split's size, beside the pointer */

/* One drag at a time: what is dragged, the split below the pointer and the
 * side of it. */
static struct {
  GtkWidget *leaf;      /* (weak) */
  GtkWidget *over;      /* (weak) */
  FlickSplit side;
  gboolean dropped;
} drag;

static FlickTab *
tab_of (GtkWidget *leaf)
{
  GtkWidget *tab = gtk_widget_get_ancestor (leaf, FLICK_TYPE_TAB);
  return tab != NULL ? FLICK_TAB (tab) : NULL;
}

/* The side whose edge is nearest, as in Ghostty: four triangles. */
static FlickSplit
side_at (GtkWidget *leaf, double x, double y)
{
  double left = x / MAX (1, gtk_widget_get_width (leaf)), top = y / MAX (1, gtk_widget_get_height (leaf));
  double nearest = MIN (MIN (left, 1 - left), MIN (top, 1 - top));

  return nearest == left ? FLICK_SPLIT_LEFT : nearest == 1 - left ? FLICK_SPLIT_RIGHT
         : nearest == top ? FLICK_SPLIT_UP : FLICK_SPLIT_DOWN;
}

static void
set_over (GtkWidget *leaf, FlickSplit side)
{
  if (drag.over == leaf && drag.side == side)
    return;
  if (drag.over != NULL)
    gtk_widget_queue_draw (drag.over);
  g_set_weak_pointer (&drag.over, leaf);
  drag.side = side;
  if (leaf != NULL)
    gtk_widget_queue_draw (leaf);
}

/* The handle. */

static GdkContentProvider *
on_prepare (GtkDragSource *source, double x, double y, GtkWidget *leaf)
{
  FlickTab *tab = tab_of (leaf);

  if (tab == NULL || flick_tab_count_parts (tab) < 2 || flick_tab_get_zoomed (tab))
    return NULL;
  /* A type that nothing else takes: files and text go to terminals. */
  return gdk_content_provider_new_typed (GTK_TYPE_WIDGET, leaf);
}

static void
on_drag_begin (GtkDragSource *source, GdkDrag *gdk_drag, GtkWidget *leaf)
{
  g_autoptr (GdkPaintable) picture = gtk_widget_paintable_new (leaf);
  g_autoptr (GtkSnapshot) snapshot = gtk_snapshot_new ();
  int width = gtk_widget_get_width (leaf), height = gtk_widget_get_height (leaf);

  g_set_weak_pointer (&drag.leaf, leaf);
  drag.dropped = FALSE;
  gtk_snapshot_scale (snapshot, PREVIEW, PREVIEW);
  gdk_paintable_snapshot (picture, snapshot, width, height);
  g_autoptr (GdkPaintable) small = gtk_snapshot_to_paintable (snapshot, NULL);
  if (small != NULL)
    gtk_drag_source_set_icon (source, small, -12, -12);
  g_debug ("split drag begins");
}

/* The move is made here and not at the drop: it takes the split out of the
 * window for a moment, and the drag still needs it. */
static void
on_drag_end (GtkDragSource *source, GdkDrag *gdk_drag, gboolean delete_data, GtkWidget *leaf)
{
  g_autoptr (GtkWidget) target = drag.dropped && drag.over != NULL ? g_object_ref (drag.over) : NULL;
  FlickSplit side = drag.side;
  FlickTab *tab = tab_of (leaf);

  set_over (NULL, FLICK_SPLIT_RIGHT);
  g_clear_weak_pointer (&drag.leaf);
  drag.dropped = FALSE;
  if (target != NULL && tab != NULL && tab_of (target) == tab)
    flick_tab_move_split (tab, leaf, target, side);
  g_debug ("split drag ends%s", target != NULL ? ", moved" : "");
}

/* Where it can go. */

static gboolean
on_accept (GtkDropTarget *target, GdkDrop *drop, GtkWidget *leaf)
{
  return drag.leaf != NULL && drag.leaf != leaf && tab_of (leaf) == tab_of (drag.leaf)
         && gdk_content_formats_contain_gtype (gdk_drop_get_formats (drop), GTK_TYPE_WIDGET);
}

static GdkDragAction
on_motion (GtkDropTarget *target, double x, double y, GtkWidget *leaf)
{
  set_over (leaf, side_at (leaf, x, y));
  return GDK_ACTION_MOVE;
}

static void
on_leave (GtkDropTarget *target, GtkWidget *leaf)
{
  /* Also told at the drop. */
  if (drag.over == leaf && !drag.dropped)
    set_over (NULL, FLICK_SPLIT_RIGHT);
}

static gboolean
on_drop (GtkDropTarget *target, const GValue *value, double x, double y, GtkWidget *leaf)
{
  set_over (leaf, side_at (leaf, x, y));
  drag.dropped = TRUE;
  return TRUE;
}

void
flick_split_drag_setup (GtkWidget *leaf,
                        GtkWidget *handle)
{
  GtkDragSource *source = gtk_drag_source_new ();
  GtkDropTarget *target = gtk_drop_target_new (GTK_TYPE_WIDGET, GDK_ACTION_MOVE);

  gtk_drag_source_set_actions (source, GDK_ACTION_MOVE);
  g_signal_connect (source, "prepare", G_CALLBACK (on_prepare), leaf);
  g_signal_connect (source, "drag-begin", G_CALLBACK (on_drag_begin), leaf);
  g_signal_connect (source, "drag-end", G_CALLBACK (on_drag_end), leaf);
  gtk_widget_add_controller (handle, GTK_EVENT_CONTROLLER (source));
  gtk_widget_set_cursor_from_name (handle, "grab");

  g_signal_connect (target, "accept", G_CALLBACK (on_accept), leaf);
  g_signal_connect (target, "enter", G_CALLBACK (on_motion), leaf);
  g_signal_connect (target, "motion", G_CALLBACK (on_motion), leaf);
  g_signal_connect (target, "leave", G_CALLBACK (on_leave), leaf);
  g_signal_connect (target, "drop", G_CALLBACK (on_drop), leaf);
  gtk_widget_add_controller (leaf, GTK_EVENT_CONTROLLER (target));
}

void
flick_split_drag_snapshot (GtkWidget   *leaf,
                           GtkSnapshot *snapshot)
{
  if (drag.over != leaf || drag.leaf == NULL)
    return;

  float width = gtk_widget_get_width (leaf), height = gtk_widget_get_height (leaf);
  graphene_rect_t half = GRAPHENE_RECT_INIT (0, 0, width, height);
  GdkRGBA *color = adw_style_manager_get_accent_color_rgba (adw_style_manager_get_default ());

  if (drag.side == FLICK_SPLIT_LEFT || drag.side == FLICK_SPLIT_RIGHT)
    half.size.width = width / 2;
  else
    half.size.height = height / 2;
  if (drag.side == FLICK_SPLIT_RIGHT)
    half.origin.x = width / 2;
  else if (drag.side == FLICK_SPLIT_DOWN)
    half.origin.y = height / 2;
  color->alpha = 0.3f;
  gtk_snapshot_append_color (snapshot, color, &half);
  gdk_rgba_free (color);
}
