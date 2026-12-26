/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-tab.h"

struct _FlickTab
{
  AdwBin parent_instance;

  FlickPane *active;   /* not a reference: the tree holds the panes */
  FlickGuest *guest;   /* had the keyboard last, or NULL: a pane did */
  GtkWidget *zoomed;   /* the pane or guest shown alone, or NULL */
};

G_DEFINE_FINAL_TYPE (FlickTab, flick_tab, ADW_TYPE_BIN)

enum { PROP_0, PROP_TITLE, PROP_WORKING, N_PROPS };
static GParamSpec *properties[N_PROPS];

enum { SIGNAL_EMPTY, SIGNAL_TYPED, SIGNAL_COMMAND_DONE, SIGNAL_NOTIFY, SIGNAL_ACTIVE, SIGNAL_PANES, N_SIGNALS };
static guint signals[N_SIGNALS];

/* Tree helpers. A node is a FlickPane or FlickGuest (leaf) or a GtkPaned
 * (split). */

static FlickPane *
first_pane (GtkWidget *node)
{
  if (GTK_IS_PANED (node))
    {
      FlickPane *pane = first_pane (gtk_paned_get_start_child (GTK_PANED (node)));
      return pane != NULL ? pane : first_pane (gtk_paned_get_end_child (GTK_PANED (node)));
    }
  return FLICK_IS_PANE (node) ? FLICK_PANE (node) : NULL;
}

static guint
count_panes (GtkWidget *node)
{
  if (GTK_IS_PANED (node))
    return count_panes (gtk_paned_get_start_child (GTK_PANED (node)))
           + count_panes (gtk_paned_get_end_child (GTK_PANED (node)));
  return node != NULL ? 1 : 0;
}

static void
collect (GtkWidget *node, GType type, GList **found)
{
  if (GTK_IS_PANED (node))
    {
      collect (gtk_paned_get_start_child (GTK_PANED (node)), type, found);
      collect (gtk_paned_get_end_child (GTK_PANED (node)), type, found);
    }
  else if (node != NULL && G_TYPE_CHECK_INSTANCE_TYPE (node, type))
    *found = g_list_append (*found, node);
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

/* What has the keyboard when the tab has it. */
static GtkWidget *
current_leaf (FlickTab *self)
{
  return self->guest != NULL ? GTK_WIDGET (self->guest) : GTK_WIDGET (self->active);
}

/* Headers while split, dimming for the inactive panes, the zoom icon. */
static void
update_panes (FlickTab *self)
{
  g_autoptr (GList) panes = flick_tab_get_panes (self);
  g_autoptr (GList) guests = flick_tab_get_guests (self);
  gboolean split = flick_tab_count_parts (self) > 1;

  for (GList *l = panes; l != NULL; l = l->next)
    flick_pane_set_split_state (l->data, split, l->data == current_leaf (self),
                                self->zoomed != NULL && l->data == self->zoomed);
  for (GList *l = guests; l != NULL; l = l->next)
    flick_guest_set_state (l->data, l->data == self->guest, l->data == self->zoomed);
}

/* Widgets that hold the keyboard focus must not be moved between splits:
 * GtkPaned loses track of its focus child and warns. Drop the focus while
 * the tree changes; the active pane takes it back afterwards. */
static void
drop_focus_within (GtkWidget *node)
{
  GtkRoot *root = gtk_widget_get_root (node);
  GtkWidget *focus = root != NULL ? gtk_root_get_focus (root) : NULL;

  if (focus != NULL && (focus == node || gtk_widget_is_ancestor (focus, node)))
    gtk_root_set_focus (root, NULL);
}

static void
set_active (FlickTab *self, FlickPane *pane)
{
  if (self->active == pane)
    return;
  self->active = pane;
  update_panes (self);
  g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
  g_signal_emit (self, signals[SIGNAL_ACTIVE], 0);
}

/* Pane signals. */

static void
on_guest_focus (FlickGuest *guest, FlickTab *self)
{
  if (self->guest == guest)
    return;
  self->guest = guest;
  update_panes (self);
}

static void
on_pane_focus (FlickPane *pane, FlickTab *self)
{
  if (self->guest != NULL)
    {
      self->guest = NULL;
      update_panes (self);
    }
  set_active (self, pane);
}

static void
on_pane_title (FlickPane *pane, GParamSpec *pspec, FlickTab *self)
{
  if (pane == self->active)
    g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
}

static void
on_pane_working (FlickPane *pane, GParamSpec *pspec, FlickTab *self)
{
  g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_WORKING]);
}

static void
on_pane_exited (FlickPane *pane, int status, FlickTab *self)
{
  flick_tab_remove_pane (self, pane);
}

static void
on_pane_typed (FlickPane *pane, FlickTab *self)
{
  g_signal_emit (self, signals[SIGNAL_TYPED], 0);
}

static void
on_pane_command_done (FlickPane *pane, const char *command, gboolean known, int code, gint64 duration_ms,
                      FlickTab *self)
{
  g_signal_emit (self, signals[SIGNAL_COMMAND_DONE], 0, pane, command, known, code, duration_ms);
}

static void
on_pane_notify (FlickPane *pane, const char *title, const char *body, FlickTab *self)
{
  g_signal_emit (self, signals[SIGNAL_NOTIFY], 0, pane, title, body);
}

static void
adopt (FlickTab *self, FlickPane *pane)
{
  g_signal_connect (pane, "typed", G_CALLBACK (on_pane_typed), self);
  g_signal_connect (pane, "command-done", G_CALLBACK (on_pane_command_done), self);
  g_signal_connect (pane, "notify-request", G_CALLBACK (on_pane_notify), self);
  g_signal_connect (pane, "focus-entered", G_CALLBACK (on_pane_focus), self);
  g_signal_connect (pane, "notify::title", G_CALLBACK (on_pane_title), self);
  g_signal_connect (pane, "notify::working", G_CALLBACK (on_pane_working), self);
  g_signal_connect (pane, "exited", G_CALLBACK (on_pane_exited), self);
}

/* Splits keep their proportion (a ratio, as in Ghostty), not a pixel
 * position: GtkPaned would move the divider by half of any change in size,
 * so panes drift as the window is resized. The ratio is applied whenever
 * the room changes, and taken from the divider when the user drags it. It is
 * of the whole split: "max-position" leaves out what the end child needs at
 * least, which for a guest can be half the tab. */
#define RATIO "flick-ratio"
#define LAST_MAX "flick-last-max"

static double
get_ratio (GtkWidget *paned)
{
  double *ratio = g_object_get_data (G_OBJECT (paned), RATIO);
  return ratio != NULL ? *ratio : 0.5;
}

static int
split_size (GtkPaned *paned)
{
  return gtk_orientable_get_orientation (GTK_ORIENTABLE (paned)) == GTK_ORIENTATION_HORIZONTAL
         ? gtk_widget_get_width (GTK_WIDGET (paned)) : gtk_widget_get_height (GTK_WIDGET (paned));
}

/* Where the ratio puts the divider, as far as the children's minimum sizes
 * let it; -1 before there is any room. */
static int
ratio_position (GtkPaned *paned)
{
  int min = 0, max = 0, size = split_size (paned);

  g_object_get (paned, "min-position", &min, "max-position", &max, NULL);
  if (size <= 0 || max <= 0)
    return -1;
  return MAX (min, MIN (max, (int) (get_ratio (GTK_WIDGET (paned)) * size + 0.5)));
}

static void
apply_ratio (GtkPaned *paned)
{
  int position = ratio_position (paned);

  if (position >= 0)
    gtk_paned_set_position (paned, position);
}

static void
set_ratio (GtkWidget *paned, double ratio)
{
  double *stored = g_object_get_data (G_OBJECT (paned), RATIO);

  *stored = CLAMP (ratio, 0.05, 0.95);
  apply_ratio (GTK_PANED (paned));
}

static void
on_max_position (GtkPaned *paned, GParamSpec *pspec, gpointer data)
{
  int max = 0;

  g_object_get (paned, "max-position", &max, NULL);
  g_object_set_data (G_OBJECT (paned), LAST_MAX, GINT_TO_POINTER (max));
  apply_ratio (paned);
}

static void
on_position (GtkPaned *paned, GParamSpec *pspec, gpointer data)
{
  int max = 0;
  double *ratio = g_object_get_data (G_OBJECT (paned), RATIO);

  g_object_get (paned, "max-position", &max, NULL);
  /* Same room as when the ratio was last applied, and not where that put it:
   * the user moved it. */
  if (max > 0 && split_size (paned) > 0 && gtk_paned_get_position (paned) != ratio_position (paned)
      && max == GPOINTER_TO_INT (g_object_get_data (G_OBJECT (paned), LAST_MAX)))
    *ratio = CLAMP ((double) gtk_paned_get_position (paned) / split_size (paned), 0.05, 0.95);
}

static GtkWidget *
new_split (GtkOrientation orientation)
{
  GtkWidget *paned = gtk_paned_new (orientation);
  double *ratio = g_new (double, 1);

  *ratio = 0.5;
  g_object_set_data_full (G_OBJECT (paned), RATIO, ratio, g_free);
  gtk_paned_set_resize_start_child (GTK_PANED (paned), TRUE);
  gtk_paned_set_resize_end_child (GTK_PANED (paned), TRUE);
  gtk_paned_set_shrink_start_child (GTK_PANED (paned), FALSE);
  gtk_paned_set_shrink_end_child (GTK_PANED (paned), FALSE);
  g_signal_connect (paned, "notify::max-position", G_CALLBACK (on_max_position), NULL);
  g_signal_connect (paned, "notify::position", G_CALLBACK (on_position), NULL);
  return paned;
}

/* GObject. */

static void
flick_tab_get_property (GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
  switch (prop_id)
    {
    case PROP_TITLE: g_value_set_string (value, flick_tab_get_title (FLICK_TAB (object))); break;
    case PROP_WORKING: g_value_set_boolean (value, flick_tab_get_working (FLICK_TAB (object))); break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static gboolean
flick_tab_grab_focus (GtkWidget *widget)
{
  FlickTab *self = FLICK_TAB (widget);
  return current_leaf (self) != NULL && gtk_widget_grab_focus (current_leaf (self));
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
  properties[PROP_WORKING] = g_param_spec_boolean ("working", NULL, NULL, FALSE,
                                                   G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  g_object_class_install_properties (object_class, N_PROPS, properties);

  signals[SIGNAL_EMPTY] = g_signal_new ("empty", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_TYPED] = g_signal_new ("typed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_COMMAND_DONE] = g_signal_new ("command-done", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                               0, NULL, NULL, NULL, G_TYPE_NONE, 5, FLICK_TYPE_PANE,
                                               G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_INT, G_TYPE_INT64);
  signals[SIGNAL_NOTIFY] = g_signal_new ("notify-request", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL, G_TYPE_NONE, 3, FLICK_TYPE_PANE,
                                         G_TYPE_STRING, G_TYPE_STRING);
  signals[SIGNAL_ACTIVE] = g_signal_new ("active-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_PANES] = g_signal_new ("panes-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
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
  return title != NULL ? title : "Flickterm";
}

gboolean
flick_tab_get_working (FlickTab *self)
{
  g_autoptr (GList) panes = flick_tab_get_panes (self);

  for (GList *l = panes; l != NULL; l = l->next)
    if (flick_pane_get_working (l->data))
      return TRUE;
  return FALSE;
}

GList *
flick_tab_get_panes (FlickTab *self)
{
  GList *panes = NULL;
  collect (adw_bin_get_child (ADW_BIN (self)), FLICK_TYPE_PANE, &panes);
  return panes;
}

GList *
flick_tab_get_guests (FlickTab *self)
{
  GList *guests = NULL;
  collect (adw_bin_get_child (ADW_BIN (self)), FLICK_TYPE_GUEST, &guests);
  return guests;
}

FlickGuest *
flick_tab_get_current_guest (FlickTab *self)
{
  return self->guest;
}

guint
flick_tab_count_parts (FlickTab *self)
{
  return count_panes (adw_bin_get_child (ADW_BIN (self)));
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
  else if (current_leaf (self) != NULL && GTK_IS_PANED (root))
    {
      /* Hide the other side at every split above the pane: a GtkPaned with
       * one child hidden gives the other all the room. */
      self->zoomed = current_leaf (self);
      for (GtkWidget *node = self->zoomed; node != root;)
        {
          GtkWidget *parent = gtk_widget_get_parent (node);
          GtkWidget *start = gtk_paned_get_start_child (GTK_PANED (parent));
          gtk_widget_set_visible (start == node ? gtk_paned_get_end_child (GTK_PANED (parent)) : start, FALSE);
          node = parent;
        }
    }
  update_panes (self);
  if (current_leaf (self) != NULL)
    gtk_widget_grab_focus (current_leaf (self));
}

void
flick_tab_zoom_pane (FlickTab  *self,
                     FlickPane *pane)
{
  if (self->zoomed == NULL)
    {
      self->guest = NULL;
      set_active (self, pane);
    }
  flick_tab_toggle_zoom (self);
}

void
flick_tab_zoom_guest (FlickTab   *self,
                      FlickGuest *guest)
{
  if (self->zoomed == NULL)
    self->guest = guest;
  flick_tab_toggle_zoom (self);
}

/* Put @leaf next to @target, on that side. */
static void
insert_beside (FlickTab *self, GtkWidget *target, GtkWidget *leaf, FlickSplit split)
{
  GtkOrientation orientation;

  if (split == FLICK_SPLIT_AUTO)
    split = gtk_widget_get_width (target) >= gtk_widget_get_height (target) ? FLICK_SPLIT_RIGHT
                                                                             : FLICK_SPLIT_DOWN;
  orientation = split == FLICK_SPLIT_RIGHT || split == FLICK_SPLIT_LEFT ? GTK_ORIENTATION_HORIZONTAL
                                                                        : GTK_ORIENTATION_VERTICAL;
  gboolean before = split == FLICK_SPLIT_LEFT || split == FLICK_SPLIT_UP;

  GtkWidget *paned = new_split (orientation);
  drop_focus_within (target);
  g_object_ref (target);
  replace_node (self, target, paned);
  gtk_paned_set_start_child (GTK_PANED (paned), before ? leaf : target);
  gtk_paned_set_end_child (GTK_PANED (paned), before ? target : leaf);
  g_object_unref (target);
}

/* The same next to the active pane. */
static void
insert_leaf (FlickTab *self, GtkWidget *leaf, FlickSplit split)
{
  g_return_if_fail (self->active != NULL);
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  insert_beside (self, GTK_WIDGET (self->active), leaf, split);
}

void
flick_tab_add_guest (FlickTab   *self,
                     FlickGuest *guest,
                     FlickSplit  split)
{
  g_return_if_fail (self->active != NULL);
  insert_leaf (self, GTK_WIDGET (guest), split);
  g_signal_connect (guest, "focus-entered", G_CALLBACK (on_guest_focus), self);
  self->guest = guest;
  update_panes (self);
  gtk_widget_grab_focus (GTK_WIDGET (guest));
}

void
flick_tab_split (FlickTab   *self,
                 FlickPane  *pane,
                 FlickSplit  split)
{
  g_return_if_fail (self->active != NULL);
  insert_leaf (self, GTK_WIDGET (pane), split);
  self->guest = NULL;
  adopt (self, pane);
  g_signal_emit (self, signals[SIGNAL_PANES], 0);
  set_active (self, pane);
  update_panes (self);
  gtk_widget_grab_focus (GTK_WIDGET (pane));
}

/* Take @node out of the tree. Returns a pane to go on with: from the other
 * side of its split if there is one there. */
static FlickPane *
remove_leaf (FlickTab *self, GtkWidget *node)
{
  GtkWidget *parent = gtk_widget_get_parent (node);
  FlickPane *next = NULL;

  if (parent == GTK_WIDGET (self))
    adw_bin_set_child (ADW_BIN (self), NULL);
  else
    {
      /* The split collapses: the other side takes its place. */
      GtkPaned *split = GTK_PANED (parent);
      GtkWidget *sibling = gtk_paned_get_start_child (split) == node ? gtk_paned_get_end_child (split)
                                                                     : gtk_paned_get_start_child (split);
      drop_focus_within (parent);
      g_object_ref (sibling);
      gtk_paned_set_start_child (split, NULL);
      gtk_paned_set_end_child (split, NULL);
      replace_node (self, parent, sibling);
      next = first_pane (sibling);
      g_object_unref (sibling);
    }
  return next != NULL ? next : first_pane (adw_bin_get_child (ADW_BIN (self)));
}

void
flick_tab_remove_guest (FlickTab   *self,
                        FlickGuest *guest)
{
  g_return_if_fail (gtk_widget_get_parent (GTK_WIDGET (guest)) != NULL);
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  g_signal_handlers_disconnect_by_data (guest, self);
  remove_leaf (self, GTK_WIDGET (guest));
  if (self->guest == guest)
    self->guest = NULL;
  update_panes (self);
  if (current_leaf (self) != NULL)
    gtk_widget_grab_focus (current_leaf (self));
}

void
flick_tab_remove_pane (FlickTab  *self,
                       FlickPane *pane)
{
  FlickPane *next;

  g_return_if_fail (gtk_widget_get_parent (GTK_WIDGET (pane)) != NULL);
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  g_signal_handlers_disconnect_by_data (pane, self);
  g_signal_emit (self, signals[SIGNAL_PANES], 0);
  next = remove_leaf (self, GTK_WIDGET (pane));

  if (self->active == pane || self->active == NULL)
    set_active (self, next);
  update_panes (self);
  if (self->active == NULL)
    g_signal_emit (self, signals[SIGNAL_EMPTY], 0);
  else
    gtk_widget_grab_focus (current_leaf (self));
}

FlickPane *
flick_tab_take_pane (FlickTab  *self,
                     FlickPane *pane)
{
  g_object_ref (pane);
  flick_tab_remove_pane (self, pane);
  flick_pane_set_split_state (pane, FALSE, TRUE, FALSE);
  return pane;
}

/* @leaf is on that side of @target already, with nothing else in their split. */
static gboolean
is_beside (GtkWidget *target, GtkWidget *leaf, FlickSplit side)
{
  GtkWidget *split = gtk_widget_get_parent (target);
  gboolean before = side == FLICK_SPLIT_LEFT || side == FLICK_SPLIT_UP;

  return GTK_IS_PANED (split) && gtk_widget_get_parent (leaf) == split
         && (gtk_orientable_get_orientation (GTK_ORIENTABLE (split)) == GTK_ORIENTATION_HORIZONTAL)
            == (side == FLICK_SPLIT_LEFT || side == FLICK_SPLIT_RIGHT)
         && (gtk_paned_get_start_child (GTK_PANED (split)) == leaf) == before;
}

void
flick_tab_move_split (FlickTab  *self,
                      GtkWidget *leaf,
                      GtkWidget *target,
                      FlickSplit side)
{
  g_return_if_fail (gtk_widget_is_ancestor (leaf, GTK_WIDGET (self)));
  g_return_if_fail (gtk_widget_is_ancestor (target, GTK_WIDGET (self)));
  if (leaf == target)
    return;
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  if (!is_beside (target, leaf, side))
    {
      g_object_ref (leaf);
      remove_leaf (self, leaf);
      insert_beside (self, target, leaf, side);
      g_object_unref (leaf);
    }
  self->guest = FLICK_IS_GUEST (leaf) ? FLICK_GUEST (leaf) : NULL;
  if (FLICK_IS_PANE (leaf))
    set_active (self, FLICK_PANE (leaf));
  update_panes (self);
  gtk_widget_grab_focus (leaf);
  g_debug ("split moved");
}

/* Each pane's place in the tab as a rectangle within the unit square,
 * worked out from the split tree (orientations and ratios), not from
 * allocations: those lag behind a change (and stop while the window is
 * covered and not redrawn), so the answer would depend on timing. */
static void
layout (GtkWidget *node, graphene_rect_t area, GHashTable *rects)
{
  if (GTK_IS_PANED (node))
    {
      GtkPaned *split = GTK_PANED (node);
      double ratio = get_ratio (node);
      graphene_rect_t start = area, end = area;

      if (gtk_orientable_get_orientation (GTK_ORIENTABLE (node)) == GTK_ORIENTATION_HORIZONTAL)
        {
          start.size.width = area.size.width * ratio;
          end.origin.x = area.origin.x + start.size.width;
          end.size.width = area.size.width - start.size.width;
        }
      else
        {
          start.size.height = area.size.height * ratio;
          end.origin.y = area.origin.y + start.size.height;
          end.size.height = area.size.height - start.size.height;
        }
      layout (gtk_paned_get_start_child (split), start, rects);
      layout (gtk_paned_get_end_child (split), end, rects);
    }
  else if (node != NULL)
    g_hash_table_insert (rects, node, g_memdup2 (&area, sizeof area));
}

/* The nearest pane or guest on that side that overlaps the active one across
 * the other axis, measured between centres (as Kwi does), or NULL. */
static GtkWidget *
neighbour (FlickTab        *self,
           GtkDirectionType direction)
{
  g_autoptr (GHashTable) rects = g_hash_table_new_full (NULL, NULL, NULL, g_free);
  const float eps = 1e-4f;
  graphene_rect_t *from;
  GtkWidget *best = NULL;
  float best_distance = G_MAXFLOAT;
  GHashTableIter iter;
  gpointer key, value;

  if (self->active == NULL || self->zoomed != NULL)
    return NULL;
  layout (adw_bin_get_child (ADW_BIN (self)), GRAPHENE_RECT_INIT (0, 0, 1, 1), rects);
  from = g_hash_table_lookup (rects, current_leaf (self));
  if (from == NULL)
    return NULL;

  g_hash_table_iter_init (&iter, rects);
  while (g_hash_table_iter_next (&iter, &key, &value))
    {
      const graphene_rect_t *to = value;
      gboolean horizontal = direction == GTK_DIR_LEFT || direction == GTK_DIR_RIGHT;
      float along, across;

      if (key == current_leaf (self))
        continue;
      switch (direction)
        {
        case GTK_DIR_LEFT:  if (to->origin.x + to->size.width > from->origin.x + eps) continue; break;
        case GTK_DIR_RIGHT: if (to->origin.x < from->origin.x + from->size.width - eps) continue; break;
        case GTK_DIR_UP:    if (to->origin.y + to->size.height > from->origin.y + eps) continue; break;
        case GTK_DIR_DOWN:  if (to->origin.y < from->origin.y + from->size.height - eps) continue; break;
        default: return NULL;
        }
      if (horizontal ? (to->origin.y >= from->origin.y + from->size.height - eps
                        || to->origin.y + to->size.height <= from->origin.y + eps)
                     : (to->origin.x >= from->origin.x + from->size.width - eps
                        || to->origin.x + to->size.width <= from->origin.x + eps))
        continue;   /* no overlap across */
      along = horizontal ? ABS ((to->origin.x + to->size.width / 2) - (from->origin.x + from->size.width / 2))
                         : ABS ((to->origin.y + to->size.height / 2) - (from->origin.y + from->size.height / 2));
      across = horizontal ? ABS ((to->origin.y + to->size.height / 2) - (from->origin.y + from->size.height / 2))
                          : ABS ((to->origin.x + to->size.width / 2) - (from->origin.x + from->size.width / 2));
      if (along + across / 4 < best_distance)
        {
          best_distance = along + across / 4;
          best = key;
        }
    }
  return best;
}

void
flick_tab_focus_direction (FlickTab        *self,
                           GtkDirectionType direction)
{
  GtkWidget *next = neighbour (self, direction);

  if (next != NULL)
    gtk_widget_grab_focus (next);
}

void
flick_tab_move_direction (FlickTab        *self,
                          GtkDirectionType direction)
{
  GtkWidget *next = neighbour (self, direction);

  if (next != NULL)
    flick_tab_move_split (self, current_leaf (self), next,
                          direction == GTK_DIR_LEFT ? FLICK_SPLIT_LEFT : direction == GTK_DIR_RIGHT ? FLICK_SPLIT_RIGHT
                          : direction == GTK_DIR_UP ? FLICK_SPLIT_UP : FLICK_SPLIT_DOWN);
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
  for (GtkWidget *node = gtk_widget_get_parent (current_leaf (self));
       node != NULL && node != GTK_WIDGET (self); node = gtk_widget_get_parent (node))
    {
      if (!GTK_IS_PANED (node) || gtk_orientable_get_orientation (GTK_ORIENTABLE (node)) != orientation)
        continue;
      set_ratio (node, get_ratio (node) + sign * 0.05);
      return;
    }
}

/* Every pane the same share of its split's room, counting panes so that a
 * side split again gets room for each of them. Each split applies its ratio
 * when it is next allocated. */
static void
equalize (GtkWidget *node)
{
  if (!GTK_IS_PANED (node))
    return;

  GtkPaned *split = GTK_PANED (node);
  guint start = count_panes (gtk_paned_get_start_child (split));
  guint total = start + count_panes (gtk_paned_get_end_child (split));

  set_ratio (node, total > 0 ? (double) start / total : 0.5);
  equalize (gtk_paned_get_start_child (split));
  equalize (gtk_paned_get_end_child (split));
}

void
flick_tab_equalize (FlickTab *self)
{
  if (self->zoomed != NULL)
    flick_tab_toggle_zoom (self);
  equalize (adw_bin_get_child (ADW_BIN (self)));
}

/* Session restore. A node is a{sv}: a pane {"cwd": s}, or a split
 * {"orientation": "horizontal"|"vertical", "ratio": d, "start": v, "end": v}.
 * Guests are the plugins' and not saved: NULL. */

static GVariant *
save_node (GtkWidget *node)
{
  GVariantDict dict;

  g_variant_dict_init (&dict, NULL);
  if (GTK_IS_PANED (node))
    {
      GtkPaned *split = GTK_PANED (node);
      gboolean horizontal = gtk_orientable_get_orientation (GTK_ORIENTABLE (node)) == GTK_ORIENTATION_HORIZONTAL;
      GVariant *start = save_node (gtk_paned_get_start_child (split));
      GVariant *end = save_node (gtk_paned_get_end_child (split));

      if (start == NULL || end == NULL)
        {
          g_variant_dict_clear (&dict);
          return start != NULL ? start : end;
        }
      g_variant_dict_insert (&dict, "orientation", "s", horizontal ? "horizontal" : "vertical");
      g_variant_dict_insert (&dict, "ratio", "d", get_ratio (node));
      g_variant_dict_insert (&dict, "start", "v", start);
      g_variant_dict_insert (&dict, "end", "v", end);
    }
  else if (FLICK_IS_PANE (node))
    {
      g_autofree char *cwd = flick_pane_get_directory (FLICK_PANE (node));
      const char *profile = flick_pane_get_profile_id (FLICK_PANE (node));
      g_variant_dict_insert (&dict, "cwd", "s", cwd != NULL ? cwd : g_get_home_dir ());
      if (profile != NULL)
        g_variant_dict_insert (&dict, "profile", "s", profile);
    }
  else
    {
      g_variant_dict_clear (&dict);
      return NULL;
    }
  return g_variant_dict_end (&dict);
}

GVariant *
flick_tab_save (FlickTab *self)
{
  GtkWidget *root = adw_bin_get_child (ADW_BIN (self));
  return root != NULL ? save_node (root) : NULL;
}

/* Build the tree under @slot; returns the active pane candidate (first). */
static GtkWidget *
restore_node (FlickTab *self, GVariant *node, const char * const *env, const char *fallback, int depth)
{
  GVariantDict dict;
  const char *orientation = NULL, *cwd = NULL;
  GtkWidget *widget = NULL;

  g_variant_dict_init (&dict, node);
  if (depth < 32 && g_variant_dict_lookup (&dict, "orientation", "&s", &orientation))
    {
      g_autoptr (GVariant) start = g_variant_dict_lookup_value (&dict, "start", G_VARIANT_TYPE_VARIANT);
      g_autoptr (GVariant) end = g_variant_dict_lookup_value (&dict, "end", G_VARIANT_TYPE_VARIANT);
      double ratio = 0.5;

      g_variant_dict_lookup (&dict, "ratio", "d", &ratio);
      if (start != NULL && end != NULL)
        {
          g_autoptr (GVariant) start_node = g_variant_get_variant (start);
          g_autoptr (GVariant) end_node = g_variant_get_variant (end);
          if (g_variant_is_of_type (start_node, G_VARIANT_TYPE_VARDICT)
              && g_variant_is_of_type (end_node, G_VARIANT_TYPE_VARDICT))
            {
              widget = new_split (g_str_equal (orientation, "vertical") ? GTK_ORIENTATION_VERTICAL
                                                                         : GTK_ORIENTATION_HORIZONTAL);
              *(double *) g_object_get_data (G_OBJECT (widget), RATIO) = CLAMP (ratio, 0.05, 0.95);
              gtk_paned_set_start_child (GTK_PANED (widget), restore_node (self, start_node, env, fallback, depth + 1));
              gtk_paned_set_end_child (GTK_PANED (widget), restore_node (self, end_node, env, fallback, depth + 1));
            }
        }
    }
  if (widget == NULL)
    {
      FlickPane *pane;
      const char *profile_id = NULL;
      GApplication *app = g_application_get_default ();
      GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
      g_autoptr (FlickProfile) profile = NULL;

      if (!g_variant_dict_lookup (&dict, "cwd", "&s", &cwd))
        cwd = fallback;
      if (g_variant_dict_lookup (&dict, "profile", "&s", &profile_id))
        profile = flick_profiles_find (settings, profile_id);
      /* Its saved directory, not the profile's: where it was left. */
      if (profile != NULL)
        {
          g_free (profile->directory);
          profile->directory = g_strdup ("");
        }
      pane = flick_pane_new_with_profile (NULL, env, cwd, profile);
      adopt (self, pane);
      widget = GTK_WIDGET (pane);
    }
  g_variant_dict_clear (&dict);
  return widget;
}

FlickTab *
flick_tab_new_from_saved (GVariant           *saved,
                          const char * const *env,
                          const char         *fallback_cwd)
{
  FlickTab *self = g_object_new (FLICK_TYPE_TAB, NULL);
  GtkWidget *root = restore_node (self, saved, env, fallback_cwd, 0);

  adw_bin_set_child (ADW_BIN (self), root);
  self->active = first_pane (root);
  update_panes (self);
  return self;
}
