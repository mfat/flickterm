/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Preferences > Shortcuts: every action of the shortcut table with its keys,
 * a button to record new ones and one to go back to the default. */
#include <glib/gi18n.h>

#include "flick-preferences.h"
#include "flick-shortcuts.h"

typedef struct {
  GSettings *settings;
  FlickPreferences *window;
  GPtrArray *rows;      /* AdwActionRow, in table order */
} Page;

static const char *
category (const char *action)
{
  if (g_str_has_prefix (action, "win.plugin."))
    return N_("Plugins");
  if (g_str_has_prefix (action, "app."))
    return N_("Application");
  if (strstr (action, "tab") != NULL)
    return N_("Tabs");
  if (strstr (action, "split") != NULL || strstr (action, "focus(") != NULL || strstr (action, "resize(") != NULL
      || strstr (action, "pane") != NULL || strstr (action, "equalize") != NULL)
    return N_("Splits");
  return N_("Terminal");
}

static void
update_row (Page *page, gsize index)
{
  gsize n = 0;
  const FlickShortcut *table = flick_shortcuts_get_defaults (&n);
  AdwActionRow *row = page->rows->pdata[index];

  if (row == NULL)
    return;   /* a plugin's, without a title or gone */
  GtkWidget *label = g_object_get_data (G_OBJECT (row), "flick-label");
  GtkWidget *reset = g_object_get_data (G_OBJECT (row), "flick-reset");
  g_autofree char *accels = flick_shortcuts_get_accels (index);
  g_auto (GStrv) alternatives = g_strsplit (accels, "|", -1);

  /* The first alternative is the one shown. */
  gtk_shortcut_label_set_accelerator (GTK_SHORTCUT_LABEL (label), alternatives[0] != NULL ? alternatives[0] : "");
  gtk_shortcut_label_set_disabled_text (GTK_SHORTCUT_LABEL (label), _("None"));
  gtk_widget_set_visible (reset, g_strcmp0 (accels, table[index].accels) != 0);
}

static void
on_changed (GSettings *settings, const char *key, Page *page)
{
  for (gsize i = 0; i < page->rows->len; i++)
    update_row (page, i);
}

/* Recording. */

typedef struct {
  Page *page;
  gsize index;
  AdwDialog *dialog;
} Recording;

static void
on_recording_closed (AdwDialog *dialog, Recording *recording)
{
  flick_shortcuts_set_paused (FALSE);
  g_free (recording);
}

static gboolean
on_record_key (GtkEventControllerKey *controller, guint keyval, guint keycode,
               GdkModifierType state, Recording *recording)
{
  GdkModifierType mods = state & gtk_accelerator_get_default_mod_mask ();
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (controller));
  const char *displaced = NULL;

  g_debug ("record: keyval %s, modifiers %x", gdk_keyval_name (keyval), mods);
  if (event != NULL && gdk_key_event_is_modifier (event))
    return GDK_EVENT_STOP;   /* wait for the key that comes with them */
  if (keyval == GDK_KEY_Escape && mods == 0)
    {
      adw_dialog_close (recording->dialog);
      return GDK_EVENT_STOP;
    }
  if (keyval == GDK_KEY_BackSpace && mods == 0)
    flick_shortcuts_set_accels (recording->index, "");
  else
    {
      GdkDisplay *display = gtk_widget_get_display (gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (controller)));
      g_autofree char *accel = gtk_accelerator_name (flick_shortcuts_recorded_keyval (display, keyval, keycode), mods);
      displaced = flick_shortcuts_set_accels (recording->index, accel);
    }
  if (displaced != NULL)
    {
      g_autofree char *message = g_strdup_printf (_("“%s” no longer has a shortcut"), _(displaced));
      flick_preferences_add_toast (recording->page->window, adw_toast_new (message));
    }
  adw_dialog_close (recording->dialog);
  return GDK_EVENT_STOP;
}

static void
on_edit (GtkButton *button, Page *page)
{
  gsize index = GPOINTER_TO_SIZE (g_object_get_data (G_OBJECT (button), "flick-index"));
  gsize n = 0;
  const FlickShortcut *table = flick_shortcuts_get_defaults (&n);
  Recording *recording = g_new0 (Recording, 1);
  g_autofree char *heading = g_strdup_printf (_("New Shortcut for “%s”"), _(table[index].title));
  AdwDialog *dialog = adw_alert_dialog_new (heading, _("Press the new shortcut. Backspace removes it, Escape cancels."));
  GtkEventController *keys = gtk_event_controller_key_new ();

  recording->page = page;
  recording->index = index;
  recording->dialog = dialog;
  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "cancel", _("_Cancel"));
  gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_record_key), recording);
  gtk_widget_add_controller (GTK_WIDGET (dialog), keys);
  g_signal_connect (dialog, "closed", G_CALLBACK (on_recording_closed), recording);
  flick_shortcuts_set_paused (TRUE);   /* or Ctrl+Shift+T would open a tab, not be recorded */
  adw_dialog_present (dialog, GTK_WIDGET (page->window));
}

static void
on_reset (GtkButton *button, Page *page)
{
  flick_shortcuts_set_accels (GPOINTER_TO_SIZE (g_object_get_data (G_OBJECT (button), "flick-index")), NULL);
}

static void
on_reset_all (GtkButton *button, Page *page)
{
  flick_shortcuts_reset_all ();
}

static void
page_free (Page *page)
{
  g_signal_handlers_disconnect_by_data (page->settings, page);
  g_ptr_array_unref (page->rows);
  g_free (page);
}

GtkWidget *
flick_preferences_shortcuts_page (GSettings        *settings,
                                  FlickPreferences *window)
{
  static const char * const order[] = { N_("Terminal"), N_("Tabs"), N_("Splits"), N_("Application"), N_("Plugins"), NULL };
  GtkWidget *prefs_page = adw_preferences_page_new ();
  Page *page = g_new0 (Page, 1);
  gsize n = 0;
  const FlickShortcut *table = flick_shortcuts_get_defaults (&n);
  GHashTable *groups = g_hash_table_new (g_str_hash, g_str_equal);

  page->settings = settings;
  page->window = window;
  page->rows = g_ptr_array_new ();
  g_object_set_data_full (G_OBJECT (prefs_page), "flick-shortcuts-page", page, (GDestroyNotify) page_free);
  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (prefs_page), _("Shortcuts"));
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (prefs_page), "preferences-desktop-keyboard-shortcuts-symbolic");

  gboolean plugins = FALSE;
  for (gsize i = 0; i < n; i++)
    plugins |= flick_shortcuts_is_used (i) && table[i].title != NULL && g_str_has_prefix (table[i].action, "win.plugin.");
  for (gsize i = 0; order[i] != NULL; i++)
    {
      if (order[i + 1] == NULL && !plugins)
        break;
      GtkWidget *group = adw_preferences_group_new ();
      adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _(order[i]));
      adw_preferences_page_add (ADW_PREFERENCES_PAGE (prefs_page), ADW_PREFERENCES_GROUP (group));
      g_hash_table_insert (groups, (gpointer) order[i], group);
    }

  for (gsize i = 0; i < n; i++)
    {
      if (!flick_shortcuts_is_used (i) || table[i].title == NULL)
        {
          g_ptr_array_add (page->rows, NULL);
          continue;
        }
      GtkWidget *row = adw_action_row_new ();
      GtkWidget *label = gtk_shortcut_label_new ("");
      GtkWidget *edit = gtk_button_new_from_icon_name ("document-edit-symbolic");
      GtkWidget *reset = gtk_button_new_from_icon_name ("edit-undo-symbolic");

      adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _(table[i].title));
      gtk_widget_set_valign (label, GTK_ALIGN_CENTER);
      for (GtkWidget *button = edit; button != NULL; button = button == edit ? reset : NULL)
        {
          gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
          gtk_widget_add_css_class (button, "flat");
          g_object_set_data (G_OBJECT (button), "flick-index", GSIZE_TO_POINTER (i));
        }
      gtk_widget_set_tooltip_text (edit, _("Change"));
      gtk_widget_set_tooltip_text (reset, _("Reset"));
      g_signal_connect (edit, "clicked", G_CALLBACK (on_edit), page);
      g_signal_connect (reset, "clicked", G_CALLBACK (on_reset), page);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), label);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), reset);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), edit);
      g_object_set_data (G_OBJECT (row), "flick-label", label);
      g_object_set_data (G_OBJECT (row), "flick-reset", reset);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (g_hash_table_lookup (groups, category (table[i].action))), row);
      g_ptr_array_add (page->rows, row);
      update_row (page, i);
    }

  GtkWidget *all = gtk_button_new_with_mnemonic (_("_Reset All Shortcuts"));
  GtkWidget *bottom = adw_preferences_group_new ();
  gtk_widget_set_halign (all, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (all, "pill");
  g_signal_connect (all, "clicked", G_CALLBACK (on_reset_all), page);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (bottom), all);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (prefs_page), ADW_PREFERENCES_GROUP (bottom));

  g_hash_table_unref (groups);
  g_signal_connect (settings, "changed::shortcuts", G_CALLBACK (on_changed), page);
  return prefs_page;
}
