/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-application.h"
#include "flick-shortcuts.h"
#ifdef __APPLE__
# include "flick-macos.h"
#endif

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

/* ---------------------------------------------- layouts without Latin letters */

/* GTK finds a shortcut's letter in the active keyboard layout, and in the
 * others only partly: not with Shift held (gdk_key_event_matches() wants the
 * letter at the event's level), and on macOS not at all, where its keymap has
 * the active layout alone. With a Persian or Russian layout on, Ctrl+Shift+V
 * and Command+V then did nothing (mfat/sshpilot#1249 and #1497). So what GTK
 * does not match is looked up once more, by the Latin letter on the key. */

static gboolean
is_ascii (guint keyval)
{
  guint32 character = gdk_keyval_to_unicode (keyval);
  return character > 0x20 && character < 0x7f;
}

guint
flick_shortcuts_latin_keyval (GdkDisplay *display,
                              guint       keyval,
                              guint       keycode)
{
#ifdef __APPLE__
  /* Any key: Hebrew has signs of ASCII where Q and W are, and Option changes
   * what a key types. Not the keypad's: its digits are not the others. */
  (void) display;
  if (keyval >= GDK_KEY_KP_Space && keyval <= GDK_KEY_KP_9)
    return 0;
  return flick_macos_latin_keyval (keycode);
#else
  g_autofree GdkKeymapKey *keys = NULL;
  g_autofree guint *keyvals = NULL;
  int n = 0, group = G_MAXINT;
  guint found = 0;

  if (gdk_keyval_to_unicode (keyval) == 0 || is_ascii (keyval)
      || !gdk_display_map_keycode (display, keycode, &keys, &keyvals, &n))
    return 0;
  for (int i = 0; i < n; i++)
    if (keys[i].level == 0 && keys[i].group < group && is_ascii (keyvals[i]))
      {
        group = keys[i].group;
        found = keyvals[i];
      }
  return found;
#endif
}

guint
flick_shortcuts_recorded_keyval (GdkDisplay *display,
                                 guint       keyval,
                                 guint       keycode)
{
  guint latin = is_ascii (keyval) ? 0 : flick_shortcuts_latin_keyval (display, keyval, keycode);
  return gdk_keyval_to_lower (latin != 0 ? latin : keyval);
}

static gboolean
trigger_has (GtkShortcutTrigger *trigger, guint keyval, GdkModifierType mods)
{
  if (GTK_IS_ALTERNATIVE_TRIGGER (trigger))
    return trigger_has (gtk_alternative_trigger_get_first (GTK_ALTERNATIVE_TRIGGER (trigger)), keyval, mods)
           || trigger_has (gtk_alternative_trigger_get_second (GTK_ALTERNATIVE_TRIGGER (trigger)), keyval, mods);
  return GTK_IS_KEYVAL_TRIGGER (trigger)
         && gdk_keyval_to_lower (gtk_keyval_trigger_get_keyval (GTK_KEYVAL_TRIGGER (trigger))) == keyval
         && gtk_keyval_trigger_get_modifiers (GTK_KEYVAL_TRIGGER (trigger)) == mods;
}

static gboolean
on_key_by_place (GtkEventControllerKey *keys, guint keyval, guint keycode, GdkModifierType state, GListModel *shortcuts)
{
  GtkWidget *widget = gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (keys));
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (keys));
  GdkModifierType mods = state & gtk_accelerator_get_default_mod_mask ();
  guint latin = 0;
  g_autoptr (GtkShortcut) match = NULL;

  if (event != NULL && (mods & ~GDK_SHIFT_MASK) != 0)   /* not typing */
    latin = gdk_keyval_to_lower (flick_shortcuts_latin_keyval (gtk_widget_get_display (widget), keyval, keycode));
  if (latin == 0)
    return GDK_EVENT_PROPAGATE;
  for (guint i = 0; i < g_list_model_get_n_items (shortcuts); i++)
    {
      g_autoptr (GtkShortcut) shortcut = g_list_model_get_item (shortcuts, i);
      GtkShortcutTrigger *trigger = gtk_shortcut_get_trigger (shortcut);

      if (gtk_shortcut_trigger_trigger (trigger, event, FALSE) != GDK_KEY_MATCH_NONE)
        return GDK_EVENT_PROPAGATE;   /* GTK's to run */
      if (match == NULL && trigger_has (trigger, latin, mods))
        match = g_object_ref (shortcut);
    }
  if (match == NULL)
    return GDK_EVENT_PROPAGATE;
  g_debug ("shortcut by the key's place: %s", gdk_keyval_name (latin));
  return gtk_shortcut_action_activate (gtk_shortcut_get_action (match), 0, widget, gtk_shortcut_get_arguments (match));
}

static void
update_phase (GtkEventController *controller)
{
  gboolean widget_first = g_object_get_data (G_OBJECT (controller), "flick-widget-first") != NULL;
  GtkPropagationPhase phase = paused ? GTK_PHASE_NONE : widget_first ? GTK_PHASE_BUBBLE : GTK_PHASE_CAPTURE;

  gtk_event_controller_set_propagation_phase (controller, phase);
  gtk_event_controller_set_propagation_phase (g_object_get_data (G_OBJECT (controller), "flick-by-place"), phase);
}

GtkEventController *
flick_shortcuts_add_controller (GtkWidget *widget)
{
  GtkEventController *controller = gtk_shortcut_controller_new ();
  GtkEventController *by_place = gtk_event_controller_key_new ();
  static gboolean connected;

  g_signal_connect_object (by_place, "key-pressed", G_CALLBACK (on_key_by_place), controller, 0);
  g_object_set_data_full (G_OBJECT (controller), "flick-by-place", g_object_ref (by_place), g_object_unref);
  update_phase (controller);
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
  gtk_widget_add_controller (widget, controller);
  gtk_widget_add_controller (widget, by_place);
  return controller;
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
