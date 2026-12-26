/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-application.h"
#include "flick-shortcuts.h"

/* Splits follow Ghostty's defaults (same core, familiar keys); tabs follow
 * GNOME Terminal and Console. Ctrl+Shift for anything a shell could want
 * plain Ctrl for. */
static const FlickShortcut defaults[] = {
  { "win.copy",            "<Control><Shift>c",                         N_("Copy") },
  { "win.paste",           "<Control><Shift>v",                         N_("Paste") },
  { "win.select-all",      "<Control><Shift>a",                         N_("Select All") },
  { "win.find",            "<Control><Shift>f",                         N_("Find") },
  { "win.find-previous",   "",                                          N_("Find Previous") },
  { "win.find-next",       "",                                          N_("Find Next") },
  { "win.scroll-top",      "",                                          N_("Scroll to Top") },
  { "win.scroll-bottom",   "",                                          N_("Scroll to Bottom") },
  { "win.scroll-page-up",  "",                                          N_("Scroll Up One Page") },
  { "win.scroll-page-down", "",                                         N_("Scroll Down One Page") },
  { "win.clear",           "<Control><Shift>k",                         N_("Clear") },
  { "win.reset",           "",                                          N_("Reset") },
  { "win.context-menu",    "Menu|<Shift>F10",                           N_("Open Menu") },
  { "win.prompt-previous", "<Control><Shift>Up",                        N_("Previous Prompt") },
  { "win.prompt-next",     "<Control><Shift>Down",                      N_("Next Prompt") },
  { "win.zoom-in",         "<Control>plus|<Control>equal|<Control>KP_Add", N_("Zoom In") },
  { "win.zoom-out",        "<Control>minus|<Control>KP_Subtract",       N_("Zoom Out") },
  { "win.zoom-reset",      "<Control>0|<Control>KP_0",                  N_("Reset Zoom") },

  { "win.new-tab",         "<Control><Shift>t",                         N_("New Tab") },
  { "win.next-tab",        "<Control>Page_Down",                        N_("Next Tab") },
  { "win.previous-tab",    "<Control>Page_Up",                          N_("Previous Tab") },
  { "win.move-tab-right",  "<Control><Shift>Page_Down",                 N_("Move Tab Right") },
  { "win.move-tab-left",   "<Control><Shift>Page_Up",                   N_("Move Tab Left") },
  { "win.select-tab(1)",   "<Alt>1",                                    N_("Switch to Tab 1") },
  { "win.select-tab(2)",   "<Alt>2",                                    N_("Switch to Tab 2") },
  { "win.select-tab(3)",   "<Alt>3",                                    N_("Switch to Tab 3") },
  { "win.select-tab(4)",   "<Alt>4",                                    N_("Switch to Tab 4") },
  { "win.select-tab(5)",   "<Alt>5",                                    N_("Switch to Tab 5") },
  { "win.select-tab(6)",   "<Alt>6",                                    N_("Switch to Tab 6") },
  { "win.select-tab(7)",   "<Alt>7",                                    N_("Switch to Tab 7") },
  { "win.select-tab(8)",   "<Alt>8",                                    N_("Switch to Tab 8") },
  { "win.select-tab(0)",   "<Alt>9",                                    N_("Switch to Last Tab") },

  { "win.split-left",      "",                                          N_("Split Left") },
  { "win.split-right",     "<Control><Shift>o",                         N_("Split Right") },
  { "win.split-up",        "",                                          N_("Split Up") },
  { "win.split-down",      "<Control><Shift>e",                         N_("Split Down") },
  { "win.close-pane",      "<Control><Shift>w",                         N_("Close Terminal") },
  { "win.zoom-pane",       "<Control><Shift>Return",                    N_("Maximize Terminal") },
  { "win.move-pane-to-tab", "<Control><Alt><Shift>t",                   N_("Move Terminal to New Tab") },
  { "win.move-pane-to-window", "<Control><Alt><Shift>n",                N_("Move Terminal to New Window") },
  { "win.equalize",        "<Control><Alt><Shift>equal",                N_("Equalize Splits") },
  { "win.focus('left')",   "<Control><Alt>Left",                        N_("Focus Terminal on the Left") },
  { "win.focus('right')",  "<Control><Alt>Right",                       N_("Focus Terminal on the Right") },
  { "win.focus('up')",     "<Control><Alt>Up",                          N_("Focus Terminal Above") },
  { "win.focus('down')",   "<Control><Alt>Down",                        N_("Focus Terminal Below") },
  { "win.move-split('left')", "",                                       N_("Move Split Left") },
  { "win.move-split('right')", "",                                      N_("Move Split Right") },
  { "win.move-split('up')", "",                                         N_("Move Split Up") },
  { "win.move-split('down')", "",                                       N_("Move Split Down") },
  { "win.resize('left')",  "<Control><Alt><Shift>Left",                 N_("Move Divider Left") },
  { "win.resize('right')", "<Control><Alt><Shift>Right",                N_("Move Divider Right") },
  { "win.resize('up')",    "<Control><Alt><Shift>Up",                   N_("Move Divider Up") },
  { "win.resize('down')",  "<Control><Alt><Shift>Down",                 N_("Move Divider Down") },

  { "win.toggle-fullscreen", "F11",                                     N_("Fullscreen") },
  { "win.command-palette", "<Control><Shift>p",                         N_("Command Palette") },
  { "app.preferences",     "<Control>comma",                            N_("Preferences") },
  { "app.new-window",      "<Control><Shift>n",                         N_("New Window") },
  { "app.quit",            "<Control><Shift>q",                         N_("Quit") },
};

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
      table = g_array_new (FALSE, TRUE, sizeof (FlickShortcut));
      users = g_array_new (FALSE, TRUE, sizeof (guint));
      g_array_append_vals (table, defaults, G_N_ELEMENTS (defaults));
      for (gsize i = 0; i < G_N_ELEMENTS (defaults); i++)
        g_array_append_val (users, one);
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

  for (gsize i = G_N_ELEMENTS (defaults); i < shortcuts ()->len; i++)
    if (g_str_equal (ENTRY (i)->action, action))
      {
        if (g_array_index (users, guint, i)++ > 0)
          return;
        ENTRY (i)->accels = g_intern_string (accels != NULL ? accels : "");
        ENTRY (i)->title = g_intern_string (title);
        refill ();
        return;
      }
  entry.action = g_intern_string (action);
  entry.accels = g_intern_string (accels != NULL ? accels : "");
  entry.title = g_intern_string (title);
  g_array_append_val (table, entry);
  g_array_append_val (users, one);
  refill ();
}

void
flick_shortcuts_remove (const char *action)
{
  for (gsize i = G_N_ELEMENTS (defaults); i < shortcuts ()->len; i++)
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
  for (gsize i = 0; index >= G_N_ELEMENTS (defaults) && *ENTRY (index)->accels != '\0' && i < index; i++)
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
