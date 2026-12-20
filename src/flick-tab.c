/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-tab.h"

struct _FlickTab
{
  AdwBin parent_instance;

  FlickPane *active;   /* not a reference: the tree holds the panes */
  FlickPane *zoomed;   /* shown alone, or NULL */
};

G_DEFINE_FINAL_TYPE (FlickTab, flick_tab, ADW_TYPE_BIN)

enum { PROP_0, PROP_TITLE, N_PROPS };
static GParamSpec *properties[N_PROPS];

enum { SIGNAL_EMPTY, N_SIGNALS };
static guint signals[N_SIGNALS];

/* Tree helpers. A node is a FlickPane (leaf) or a GtkPaned (split). */

static FlickPane *
first_pane (GtkWidget *node)
{
  while (GTK_IS_PANED (node))
    node = gtk_paned_get_start_child (GTK_PANED (node));
  return FLICK_IS_PANE (node) ? FLICK_PANE (node) : NULL;
}

static guint
count_panes (GtkWidget *node)
{
  if (GTK_IS_PANED (node))
    return count_panes (gtk_paned_get_start_child (GTK_PANED (node)))
           + count_panes (gtk_paned_get_end_child (GTK_PANED (node)));
  return FLICK_IS_PANE (node) ? 1 : 0;
}

static void
collect_panes (GtkWidget *node, GList **panes)
{
  if (GTK_IS_PANED (node))
    {
      collect_panes (gtk_paned_get_start_child (GTK_PANED (node)), panes);
      collect_panes (gtk_paned_get_end_child (GTK_PANED (node)), panes);
    }
  else if (FLICK_IS_PANE (node))
    *panes = g_list_append (*panes, node);
}

static void
show_all (GtkWidget *node)
{
  gtk_widget_set_visible (node, TRUE);
  if (GTK_IS_PANED (node))
    {
      show_all (gtk_paned_get_start_child (GTK_PANED (node)));
      show_all (gtk_paned_get_end_child (GTK_PANED (node)));
    }
}

/* Put @child where @old was: in a GtkPaned's slot or as the tab's root. */
static void
replace_node (FlickTab *self, GtkWidget *old, GtkWidget *child)
{
  GtkWidget *parent = gtk_widget_get_parent (old);

  if (parent == GTK_WIDGET (self))
    adw_bin_set_child (ADW_BIN (self), child);
  else if (gtk_paned_get_start_child (GTK_PANED (parent)) == old)
    gtk_paned_set_start_child (GTK_PANED (parent), child);
  else
    gtk_paned_set_end_child (GTK_PANED (parent), child);
}

static void
set_active (FlickTab *self, FlickPane *pane)
{
  if (self->active == pane)
    return;
  self->active = pane;
  g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
}

/* Pane signals. */

static void
on_pane_focus (FlickPane *pane, FlickTab *self)
{
  set_active (self, pane);
}

static void
on_pane_title (FlickPane *pane, GParamSpec *pspec, FlickTab *self)
{
  if (pane == self->active)
    g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
}

static void
on_pane_exited (FlickPane *pane, int status, FlickTab *self)
{
  flick_tab_remove_pane (self, pane);
}

static void
adopt (FlickTab *self, FlickPane *pane)
{
  g_signal_connect (pane, "focus-entered", G_CALLBACK (on_pane_focus), self);
  g_signal_connect (pane, "notify::title", G_CALLBACK (on_pane_title), self);
  g_signal_connect (pane, "exited", G_CALLBACK (on_pane_exited), self);
}

/* A new split starts at half: GtkPaned would size it by the children's
 * natural sizes. Set once its size is known. */
static void
on_max_position (GtkPaned *paned, GParamSpec *pspec, gpointer data)
{
  int max = 0;

  g_object_get (paned, "max-position", &max, NULL);
  if (max <= 0)
    return;
  g_signal_handlers_disconnect_by_func (paned, on_max_position, data);
  gtk_paned_set_position (paned, max / 2);
}

static GtkWidget *
new_split (GtkOrientation orientation)
{
  GtkWidget *paned = gtk_paned_new (orientation);

  gtk_paned_set_resize_start_child (GTK_PANED (paned), TRUE);
  gtk_paned_set_resize_end_child (GTK_PANED (paned), TRUE);
  gtk_paned_set_shrink_start_child (GTK_PANED (paned), FALSE);
  gtk_paned_set_shrink_end_child (GTK_PANED (paned), FALSE);
  g_signal_connect (paned, "notify::max-position", G_CALLBACK (on_max_position), NULL);
  return paned;
}

/* GObject. */

static void
flick_tab_get_property (GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
  switch (prop_id)
    {
    case PROP_TITLE: g_value_set_string (value, flick_tab_get_title (FLICK_TAB (object))); break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static gboolean
flick_tab_grab_focus (GtkWidget *widget)
{
  FlickTab *self = FLICK_TAB (widget);
  return self->active != NULL && gtk_widget_grab_focus (GTK_WIDGET (self->active));
}

static void
flick_tab_class_init (FlickTabClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->get_property = flick_tab_get_property;
  widget_class->grab_focus = flick_tab_grab_focus;

  properties[PROP_TITLE] = g_param_spec_string ("title", NULL, NULL, NULL,
                                                G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  g_object_class_install_properties (object_class, N_PROPS, properties);

  signals[SIGNAL_EMPTY] = g_signal_new ("empty", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  gtk_widget_class_set_css_name (widget_class, "flick-tab");
}

static void
flick_tab_init (FlickTab *self)
{
}

FlickTab *
flick_tab_new (FlickPane *first)
{
  FlickTab *self = g_object_new (FLICK_TYPE_TAB, NULL);

  adopt (self, first);
  adw_bin_set_child (ADW_BIN (self), GTK_WIDGET (first));
  self->active = first;
  return self;
}

FlickPane *
flick_tab_get_active (FlickTab *self)
{
  return self->active;
}

const char *
flick_tab_get_title (FlickTab *self)
{
  const char *title = self->active != NULL ? flick_pane_get_title (self->active) : NULL;
  return title != NULL ? title : "flickterm";
}

GList *
flick_tab_get_panes (FlickTab *self)
{
  GList *panes = NULL;
  collect_panes (adw_bin_get_child (ADW_BIN (self)), &panes);
  return panes;
}

gboolean
flick_tab_get_zoomed (FlickTab *self)
{
  return self->zoomed != NULL;
}

void
flick_tab_toggle_zoom (FlickTab *self)
{
  GtkWidget *root = adw_bin_get_child (ADW_BIN (self));

  if (self->zoomed != NULL)
    {
      self->zoomed = NULL;
      if (root != NULL)
        show_all (root);
    }
  else if (self->active != NULL && GTK_IS_PANED (root))
    {
      /* Hide the other side at every split above the pane: a GtkPaned with
       * one child hidden gives the other all the room. */
      self->zoomed = self->active;
      for (GtkWidget *node = GTK_WIDGET (self->active); node != root;)
        {
          GtkWidget *parent = gtk_widget_get_parent (node);
          GtkWidget *start = gtk_paned_get_start_child (GTK_PANED (parent));
          gtk_widget_set_visible (start == node ? gtk_paned_get_end_child (GTK_PANED (parent)) : start, FALSE);
          node = parent;
        }
    }
  if (self->active != NULL)
    gtk_widget_grab_focus (GTK_WIDGET (self->active));
}

void
flick_tab_split (FlickTab   *self,
                 FlickPane  *pane,
                 FlickSplit  split)
{
  GtkWidget *target = GTK_WIDGET (self->active);
  GtkOrientation orientation;

  g_return_if_fail (target != NULL);
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);

  if (split == FLICK_SPLIT_AUTO)
    split = gtk_widget_get_width (target) >= gtk_widget_get_height (target) ? FLICK_SPLIT_RIGHT
                                                                             : FLICK_SPLIT_DOWN;
  orientation = split == FLICK_SPLIT_RIGHT ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;

  GtkWidget *paned = new_split (orientation);
  g_object_ref (target);
  replace_node (self, target, paned);
  gtk_paned_set_start_child (GTK_PANED (paned), target);
  gtk_paned_set_end_child (GTK_PANED (paned), GTK_WIDGET (pane));
  g_object_unref (target);

  adopt (self, pane);
  set_active (self, pane);
  gtk_widget_grab_focus (GTK_WIDGET (pane));
}

void
flick_tab_remove_pane (FlickTab  *self,
                       FlickPane *pane)
{
  GtkWidget *node = GTK_WIDGET (pane);
  GtkWidget *parent = gtk_widget_get_parent (node);
  FlickPane *next = NULL;

  g_return_if_fail (parent != NULL);
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  g_signal_handlers_disconnect_by_data (pane, self);

  if (parent == GTK_WIDGET (self))
    adw_bin_set_child (ADW_BIN (self), NULL);
  else
    {
      /* The split collapses: the other side takes its place. */
      GtkPaned *split = GTK_PANED (parent);
      GtkWidget *sibling = gtk_paned_get_start_child (split) == node ? gtk_paned_get_end_child (split)
                                                                     : gtk_paned_get_start_child (split);
      g_object_ref (sibling);
      gtk_paned_set_start_child (split, NULL);
      gtk_paned_set_end_child (split, NULL);
      replace_node (self, parent, sibling);
      next = first_pane (sibling);
      g_object_unref (sibling);
    }

  if (self->active == pane || self->active == NULL)
    set_active (self, next);
  if (self->active == NULL)
    g_signal_emit (self, signals[SIGNAL_EMPTY], 0);
  else
    gtk_widget_grab_focus (GTK_WIDGET (self->active));
}

/* Directional focus: the nearest pane on that side that overlaps the active
 * one across the other axis, measured between centres. */
void
flick_tab_focus_direction (FlickTab        *self,
                           GtkDirectionType direction)
{
  g_autoptr (GList) panes = flick_tab_get_panes (self);
  graphene_rect_t from;
  FlickPane *best = NULL;
  float best_distance = G_MAXFLOAT;

  if (self->active == NULL || self->zoomed != NULL
      || !gtk_widget_compute_bounds (GTK_WIDGET (self->active), GTK_WIDGET (self), &from))
    return;

  for (GList *l = panes; l != NULL; l = l->next)
    {
      graphene_rect_t to;
      gboolean horizontal = direction == GTK_DIR_LEFT || direction == GTK_DIR_RIGHT;
      float along, across;

      if (l->data == self->active || !gtk_widget_compute_bounds (l->data, GTK_WIDGET (self), &to))
        continue;
      switch (direction)
        {
        case GTK_DIR_LEFT:  if (to.origin.x + to.size.width > from.origin.x + 1) continue; break;
        case GTK_DIR_RIGHT: if (to.origin.x < from.origin.x + from.size.width - 1) continue; break;
        case GTK_DIR_UP:    if (to.origin.y + to.size.height > from.origin.y + 1) continue; break;
        case GTK_DIR_DOWN:  if (to.origin.y < from.origin.y + from.size.height - 1) continue; break;
        default: return;
        }
      if (horizontal ? (to.origin.y >= from.origin.y + from.size.height || to.origin.y + to.size.height <= from.origin.y)
                     : (to.origin.x >= from.origin.x + from.size.width || to.origin.x + to.size.width <= from.origin.x))
        continue;   /* no overlap across */
      along = horizontal ? ABS ((to.origin.x + to.size.width / 2) - (from.origin.x + from.size.width / 2))
                         : ABS ((to.origin.y + to.size.height / 2) - (from.origin.y + from.size.height / 2));
      across = horizontal ? ABS ((to.origin.y + to.size.height / 2) - (from.origin.y + from.size.height / 2))
                          : ABS ((to.origin.x + to.size.width / 2) - (from.origin.x + from.size.width / 2));
      if (along + across / 4 < best_distance)
        {
          best_distance = along + across / 4;
          best = l->data;
        }
    }
  if (best != NULL)
    gtk_widget_grab_focus (GTK_WIDGET (best));
}

/* Move the divider of the nearest split across that direction. */
void
flick_tab_resize (FlickTab        *self,
                  GtkDirectionType direction)
{
  GtkOrientation orientation = direction == GTK_DIR_LEFT || direction == GTK_DIR_RIGHT
                               ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;
  int sign = direction == GTK_DIR_RIGHT || direction == GTK_DIR_DOWN ? 1 : -1;

  if (self->active == NULL || self->zoomed != NULL)
    return;
  for (GtkWidget *node = gtk_widget_get_parent (GTK_WIDGET (self->active));
       node != NULL && node != GTK_WIDGET (self); node = gtk_widget_get_parent (node))
    {
      if (!GTK_IS_PANED (node) || gtk_orientable_get_orientation (GTK_ORIENTABLE (node)) != orientation)
        continue;
      int size = orientation == GTK_ORIENTATION_HORIZONTAL ? gtk_widget_get_width (node)
                                                           : gtk_widget_get_height (node);
      int step = MAX (16, size / 20);
      gtk_paned_set_position (GTK_PANED (node), gtk_paned_get_position (GTK_PANED (node)) + sign * step);
      return;
    }
}

/* Every pane the same share of its split's room, counting panes so that a
 * side split again gets room for each of them. Sizes are worked out top-down
 * from the root's: inner splits are not reallocated yet when this runs. */
static void
equalize (GtkWidget *node, int width, int height, int handle)
{
  if (!GTK_IS_PANED (node))
    return;

  GtkPaned *split = GTK_PANED (node);
  gboolean horizontal = gtk_orientable_get_orientation (GTK_ORIENTABLE (node)) == GTK_ORIENTATION_HORIZONTAL;
  guint start = count_panes (gtk_paned_get_start_child (split));
  guint total = start + count_panes (gtk_paned_get_end_child (split));
  int room = (horizontal ? width : height) - handle;
  int position = total > 0 ? (int) ((gint64) room * start / total) : room / 2;

  gtk_paned_set_position (split, position);
  if (horizontal)
    {
      equalize (gtk_paned_get_start_child (split), position, height, handle);
      equalize (gtk_paned_get_end_child (split), room - position, height, handle);
    }
  else
    {
      equalize (gtk_paned_get_start_child (split), width, position, handle);
      equalize (gtk_paned_get_end_child (split), width, room - position, handle);
    }
}

void
flick_tab_equalize (FlickTab *self)
{
  GtkWidget *root = adw_bin_get_child (ADW_BIN (self));
  int width, height, max = 0;

  if (!GTK_IS_PANED (root))
    return;
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  width = gtk_widget_get_width (root);
  height = gtk_widget_get_height (root);
  g_object_get (root, "max-position", &max, NULL);
  int handle = (gtk_orientable_get_orientation (GTK_ORIENTABLE (root)) == GTK_ORIENTATION_HORIZONTAL
                ? width : height) - max;
  equalize (root, width, height, MAX (handle, 0));
}
