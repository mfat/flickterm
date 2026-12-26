/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-application.h"
#include "flick-shortcuts.h"

static gsize
n_defaults (void)
{
  gsize n;
  flick_shortcuts_table (&n);
  return n;
}

/* @accels as this system has them. Interned. */
static const char *
here (const char *action, const char *accels)
{
#ifdef __APPLE__
  g_autofree char *mac = flick_shortcuts_for_macos (action, accels != NULL ? accels : "");
  return g_intern_string (mac);
#else
  return g_intern_string (accels != NULL ? accels : "");
#endif
}

/* The table with the plugins' actions after it. Those stay in place when
 * their plugin goes (@users is 0 then), so an index is good for as long as
 * flickterm runs. */
static GArray *table;
static GArray *users;    /* guint: how many windows have the action */

static GArray *
shortcuts (void)
{
  if (table == NULL)
    {
      guint one = 1;
      gsize n;
      const FlickShortcut *defaults = flick_shortcuts_table (&n);
      table = g_array_new (FALSE, TRUE, sizeof (FlickShortcut));
      users = g_array_new (FALSE, TRUE, sizeof (guint));
      g_array_append_vals (table, defaults, n);
      for (gsize i = 0; i < n; i++)
        {
          FlickShortcut *entry = &g_array_index (table, FlickShortcut, i);
          entry->accels = here (entry->action, entry->accels);
          g_array_append_val (users, one);
        }
    }
  return table;
}

#define ENTRY(i) (&g_array_index (shortcuts (), FlickShortcut, (i)))

const FlickShortcut *
flick_shortcuts_get_defaults (gsize *n_shortcuts)
{
  *n_shortcuts = shortcuts ()->len;
  return (const FlickShortcut *) (gpointer) shortcuts ()->data;
}

gboolean
flick_shortcuts_is_used (gsize index)
{
  return index < shortcuts ()->len && g_array_index (users, guint, index) > 0;
}

static void refill (void);

void
flick_shortcuts_add (const char *action,
                     const char *accels,
                     const char *title)
{
  FlickShortcut entry;
  guint one = 1;

  for (gsize i = n_defaults (); i < shortcuts ()->len; i++)
    if (g_str_equal (ENTRY (i)->action, action))
      {
        if (g_array_index (users, guint, i)++ > 0)
          return;
        ENTRY (i)->accels = here (action, accels);
        ENTRY (i)->title = g_intern_string (title);
        refill ();
        return;
      }
  entry.action = g_intern_string (action);
  entry.accels = here (action, accels);
  entry.title = g_intern_string (title);
  g_array_append_val (table, entry);
  g_array_append_val (users, one);
  refill ();
}

void
flick_shortcuts_remove (const char *action)
{
  for (gsize i = n_defaults (); i < shortcuts ()->len; i++)
    if (g_str_equal (ENTRY (i)->action, action) && g_array_index (users, guint, i) > 0)
      {
        if (--g_array_index (users, guint, i) == 0)
          refill ();
        return;
      }
}

static GSettings *
settings (void)
{
  GApplication *app = g_application_get_default ();
  return FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
}

/* The keys of one trigger string, normalised, for comparing. */
static gboolean
accels_overlap (const char *a, const char *b)
{
  g_auto (GStrv) left = g_strsplit (a, "|", -1);
  g_auto (GStrv) right = g_strsplit (b, "|", -1);

  for (char **x = left; *x != NULL; x++)
    for (char **y = right; *y != NULL; y++)
      {
        guint kx = 0, ky = 0;
        GdkModifierType mx = 0, my = 0;
        if (gtk_accelerator_parse (*x, &kx, &mx) && gtk_accelerator_parse (*y, &ky, &my)
            && kx != 0 && gdk_keyval_to_lower (kx) == gdk_keyval_to_lower (ky) && mx == my)
          return TRUE;
      }
  return FALSE;
}

char *
flick_shortcuts_get_accels (gsize index)
{
  GSettings *s = settings ();
  g_autoptr (GVariant) map = s != NULL ? g_settings_get_value (s, "shortcuts") : NULL;
  const char *custom = NULL;

  g_return_val_if_fail (index < shortcuts ()->len, NULL);
  if (map != NULL && g_variant_lookup (map, ENTRY (index)->action, "&s", &custom))
    return g_strdup (custom);
  /* What a plugin asks for does not take keys that are in use before it. */
  for (gsize i = 0; index >= n_defaults () && *ENTRY (index)->accels != '\0' && i < index; i++)
    {
      g_autofree char *theirs = flick_shortcuts_is_used (i) ? flick_shortcuts_get_accels (i) : NULL;
      if (theirs != NULL && accels_overlap (theirs, ENTRY (index)->accels))
        return g_strdup ("");
    }
  return g_strdup (ENTRY (index)->accels);
}

char *
flick_shortcuts_get_first_accel (const char *action)
{
  for (gsize i = 0; i < shortcuts ()->len; i++)
    if (flick_shortcuts_is_used (i) && g_strcmp0 (ENTRY (i)->action, action) == 0)
      {
        g_autofree char *accels = flick_shortcuts_get_accels (i);
        g_auto (GStrv) each = g_strsplit (accels != NULL ? accels : "", "|", 2);
        return each[0] != NULL && *each[0] != '\0' ? g_strdup (each[0]) : NULL;
      }
  return NULL;
}

const char *
flick_shortcuts_set_accels (gsize       index,
                            const char *accels)
{
  GSettings *s = settings ();
  g_autoptr (GVariant) old_map = NULL;
  g_autoptr (GHashTable) map = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
  const char *displaced = NULL;
  GVariantIter iter;
  const char *key, *value;
  GVariantBuilder builder;

  g_return_val_if_fail (index < shortcuts ()->len, NULL);
  if (s == NULL)
    return NULL;

  /* The setting is a{ss}: built as such (GVariantDict would make a{sv}). */
  old_map = g_settings_get_value (s, "shortcuts");
  g_variant_iter_init (&iter, old_map);
  while (g_variant_iter_next (&iter, "{&s&s}", &key, &value))
    g_hash_table_insert (map, g_strdup (key), g_strdup (value));

  if (accels == NULL)
    g_hash_table_remove (map, ENTRY (index)->action);
  else
    {
      /* One combination, one action: whoever had it loses it. */
      for (gsize i = 0; i < shortcuts ()->len && *accels != '\0'; i++)
        {
          g_autofree char *current = NULL;
          if (i == index || !flick_shortcuts_is_used (i))
            continue;
          current = flick_shortcuts_get_accels (i);
          if (accels_overlap (current, accels))
            {
              g_hash_table_insert (map, g_strdup (ENTRY (i)->action), g_strdup (""));
              displaced = ENTRY (i)->title;
            }
        }
      g_hash_table_insert (map, g_strdup (ENTRY (index)->action), g_strdup (accels));
    }

  g_variant_builder_init (&builder, G_VARIANT_TYPE ("a{ss}"));
  GHashTableIter entries;
  gpointer k, v;
  g_hash_table_iter_init (&entries, map);
  while (g_hash_table_iter_next (&entries, &k, &v))
    g_variant_builder_add (&builder, "{ss}", k, v);
  g_settings_set_value (s, "shortcuts", g_variant_builder_end (&builder));
  return displaced;
}

void
flick_shortcuts_reset_all (void)
{
  GSettings *s = settings ();
  if (s != NULL)
    g_settings_reset (s, "shortcuts");
}

static GPtrArray *controllers;   /* weak: every window's */
static gboolean paused;

static void
fill (GtkShortcutController *controller)
{
  GListModel *model = G_LIST_MODEL (controller);

  while (g_list_model_get_n_items (model) > 0)
    {
      g_autoptr (GtkShortcut) shortcut = g_list_model_get_item (model, 0);
      gtk_shortcut_controller_remove_shortcut (controller, shortcut);
    }
  for (gsize i = 0; i < shortcuts ()->len; i++)
    {
      if (!flick_shortcuts_is_used (i))
        continue;
      g_autofree char *name = NULL;
      g_autofree char *accels = flick_shortcuts_get_accels (i);
      g_autoptr (GVariant) target = NULL;
      g_autoptr (GError) error = NULL;
      GtkShortcutTrigger *trigger;

      if (accels == NULL || *accels == '\0')
        continue;   /* turned off */
      if (!g_action_parse_detailed_name (ENTRY (i)->action, &name, &target, &error))
        {
          g_critical ("shortcut %s: %s", ENTRY (i)->action, error->message);
          continue;
        }
      trigger = gtk_shortcut_trigger_parse_string (accels);
      if (trigger == NULL)
        continue;   /* a setting that does not parse */
      GtkShortcut *shortcut = gtk_shortcut_new (trigger, gtk_named_action_new (name));
      if (target != NULL)
        gtk_shortcut_set_arguments (shortcut, target);
      gtk_shortcut_controller_add_shortcut (controller, shortcut);
    }
}

static void
refill (void)
{
  for (guint i = 0; controllers != NULL && i < controllers->len; i++)
    fill (controllers->pdata[i]);
}

static void
on_shortcuts_changed (GSettings *s, const char *key, gpointer data)
{
  refill ();
}

static void
on_controller_gone (gpointer data, GObject *where_it_was)
{
  g_ptr_array_remove (controllers, where_it_was);
}

GtkEventController *
flick_shortcuts_new_controller (void)
{
  GtkEventController *controller = gtk_shortcut_controller_new ();
  static gboolean connected;

  gtk_event_controller_set_propagation_phase (controller, paused ? GTK_PHASE_NONE : GTK_PHASE_CAPTURE);
  gtk_shortcut_controller_set_scope (GTK_SHORTCUT_CONTROLLER (controller), GTK_SHORTCUT_SCOPE_MANAGED);
  fill (GTK_SHORTCUT_CONTROLLER (controller));
  if (controllers == NULL)
    controllers = g_ptr_array_new ();
  g_ptr_array_add (controllers, controller);
  g_object_weak_ref (G_OBJECT (controller), on_controller_gone, NULL);
  if (!connected && settings () != NULL)
    {
      connected = TRUE;
      g_signal_connect (settings (), "changed::shortcuts", G_CALLBACK (on_shortcuts_changed), NULL);
    }
  return controller;
}

static void
update_phase (GtkEventController *controller)
{
  gboolean widget_first = g_object_get_data (G_OBJECT (controller), "flick-widget-first") != NULL;
  gtk_event_controller_set_propagation_phase (controller, paused ? GTK_PHASE_NONE
                                              : widget_first ? GTK_PHASE_BUBBLE : GTK_PHASE_CAPTURE);
}

void
flick_shortcuts_set_paused (gboolean pause)
{
  paused = pause;
  for (guint i = 0; controllers != NULL && i < controllers->len; i++)
    update_phase (controllers->pdata[i]);
}

void
flick_shortcuts_set_widget_first (GtkEventController *controller,
                                  gboolean            widget_first)
{
  g_object_set_data (G_OBJECT (controller), "flick-widget-first", GINT_TO_POINTER (widget_first));
  update_phase (controller);
}
