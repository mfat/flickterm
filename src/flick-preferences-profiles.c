/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Preferences > Profiles: the default profile, and one expander row per
 * profile with its name, command, directory, font and themes. Every edit is
 * saved at once ("profiles" setting). */
#include <glib/gi18n.h>

#include "flick-preferences.h"
#include "flick-profile.h"
#include "flick-theme.h"

typedef struct {
  GSettings *settings;
  GPtrArray *profiles;          /* FlickProfile, as last loaded or saved */
  AdwPreferencesGroup *list;
  GPtrArray *rows;              /* the rows in @list, to take them out again */
  AdwComboRow *default_row;
  GStrv themes;
  gboolean saving;              /* our own change: no rebuild */
} Page;

static void rebuild (Page *page);

static void
page_free (Page *page)
{
  g_signal_handlers_disconnect_by_data (page->settings, page);
  g_ptr_array_unref (page->profiles);
  g_ptr_array_unref (page->rows);
  g_strfreev (page->themes);
  g_free (page);
}

static void
save (Page *page)
{
  page->saving = TRUE;
  flick_profiles_save (page->settings, page->profiles);
  page->saving = FALSE;
}

static FlickProfile *
find (Page *page, const char *id)
{
  for (guint i = 0; i < page->profiles->len; i++)
    if (g_str_equal (((FlickProfile *) page->profiles->pdata[i])->id, id))
      return page->profiles->pdata[i];
  return NULL;
}

/* Text fields: which one is in the row's data. */
static void
on_entry_changed (AdwEntryRow *row, GParamSpec *pspec, Page *page)
{
  FlickProfile *p = find (page, g_object_get_data (G_OBJECT (row), "flick-profile"));
  const char *field = g_object_get_data (G_OBJECT (row), "flick-field");
  const char *text = gtk_editable_get_text (GTK_EDITABLE (row));
  char **slot;

  if (p == NULL)
    return;
  slot = g_str_equal (field, "name") ? &p->name : g_str_equal (field, "command") ? &p->command
         : g_str_equal (field, "directory") ? &p->directory : &p->font;
  g_free (*slot);
  *slot = g_strdup (text);
  if (g_str_equal (field, "name"))
    {
      GtkWidget *expander = gtk_widget_get_ancestor (GTK_WIDGET (row), ADW_TYPE_EXPANDER_ROW);
      if (expander != NULL)
        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (expander), *text != '\0' ? text : _("Unnamed"));
    }
  save (page);
}

static GtkWidget *
entry_row (Page *page, FlickProfile *p, const char *field, const char *title, const char *value)
{
  GtkWidget *row = adw_entry_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  gtk_editable_set_text (GTK_EDITABLE (row), value);
  g_object_set_data_full (G_OBJECT (row), "flick-profile", g_strdup (p->id), g_free);
  g_object_set_data (G_OBJECT (row), "flick-field", (gpointer) field);
  g_signal_connect (row, "notify::text", G_CALLBACK (on_entry_changed), page);
  return row;
}

#ifndef G_OS_WIN32
static void
on_login_shell_changed (AdwSwitchRow *row, GParamSpec *pspec, Page *page)
{
  FlickProfile *p = find (page, g_object_get_data (G_OBJECT (row), "flick-profile"));

  if (p == NULL)
    return;
  p->login_shell = adw_switch_row_get_active (row);
  save (page);
}

static GtkWidget *
login_shell_row (Page *page, FlickProfile *p)
{
  GtkWidget *row = adw_switch_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Use Login Shell"));
  adw_switch_row_set_active (ADW_SWITCH_ROW (row), p->login_shell);
  g_object_set_data_full (G_OBJECT (row), "flick-profile", g_strdup (p->id), g_free);
  g_signal_connect (row, "notify::active", G_CALLBACK (on_login_shell_changed), page);
  return row;
}
#endif

/* Theme rows: the first entry is "the global one" (""). */
static void
on_theme_selected (AdwComboRow *row, GParamSpec *pspec, Page *page)
{
  FlickProfile *p = find (page, g_object_get_data (G_OBJECT (row), "flick-profile"));
  gboolean dark = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (row), "flick-dark"));
  guint selected = adw_combo_row_get_selected (row);
  char **slot;

  if (p == NULL || selected == GTK_INVALID_LIST_POSITION)
    return;
  slot = dark ? &p->theme_dark : &p->theme_light;
  g_free (*slot);
  *slot = g_strdup (selected == 0 ? "" : page->themes[selected - 1]);
  save (page);
}

static GtkWidget *
theme_row (Page *page, FlickProfile *p, gboolean dark)
{
  GtkWidget *row = adw_combo_row_new ();
  GtkStringList *model = gtk_string_list_new (NULL);
  const char *current = dark ? p->theme_dark : p->theme_light;

  gtk_string_list_append (model, _("Default"));
  for (guint i = 0; page->themes[i] != NULL; i++)
    gtk_string_list_append (model, page->themes[i]);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), dark ? _("Dark Theme") : _("Light Theme"));
  adw_combo_row_set_model (ADW_COMBO_ROW (row), G_LIST_MODEL (model));
  adw_combo_row_set_enable_search (ADW_COMBO_ROW (row), TRUE);
  adw_combo_row_set_expression (ADW_COMBO_ROW (row),
                                gtk_property_expression_new (GTK_TYPE_STRING_OBJECT, NULL, "string"));
  for (guint i = 0; page->themes[i] != NULL; i++)
    if (g_str_equal (page->themes[i], current))
      adw_combo_row_set_selected (ADW_COMBO_ROW (row), i + 1);
  g_object_unref (model);
  g_object_set_data_full (G_OBJECT (row), "flick-profile", g_strdup (p->id), g_free);
  g_object_set_data (G_OBJECT (row), "flick-dark", GINT_TO_POINTER (dark));
  g_signal_connect (row, "notify::selected", G_CALLBACK (on_theme_selected), page);
  return row;
}

static void
on_remove (GtkButton *button, Page *page)
{
  const char *id = g_object_get_data (G_OBJECT (button), "flick-profile");
  g_autofree char *default_id = g_settings_get_string (page->settings, "default-profile");

  for (guint i = 0; i < page->profiles->len; i++)
    if (g_str_equal (((FlickProfile *) page->profiles->pdata[i])->id, id))
      {
        g_ptr_array_remove_index (page->profiles, i);
        break;
      }
  if (g_strcmp0 (default_id, id) == 0)
    g_settings_reset (page->settings, "default-profile");
  save (page);
  rebuild (page);
}

static void
on_add (GtkButton *button, Page *page)
{
  g_autofree char *name = g_strdup_printf (_("Profile %u"), page->profiles->len + 1);
  g_ptr_array_add (page->profiles, flick_profile_new (name));
  save (page);
  rebuild (page);
}

static void
on_default_selected (AdwComboRow *row, GParamSpec *pspec, Page *page)
{
  guint selected = adw_combo_row_get_selected (row);
  if (selected == GTK_INVALID_LIST_POSITION)
    return;
  g_settings_set_string (page->settings, "default-profile",
                         selected == 0 ? "" : ((FlickProfile *) page->profiles->pdata[selected - 1])->id);
}

static void
rebuild (Page *page)
{
  g_autofree char *default_id = g_settings_get_string (page->settings, "default-profile");
  GtkStringList *names = gtk_string_list_new (NULL);
  guint default_index = 0;

  for (guint i = 0; i < page->rows->len; i++)
    adw_preferences_group_remove (page->list, page->rows->pdata[i]);
  g_ptr_array_set_size (page->rows, 0);

  gtk_string_list_append (names, _("None"));
  for (guint i = 0; i < page->profiles->len; i++)
    {
      FlickProfile *p = page->profiles->pdata[i];
      GtkWidget *expander = adw_expander_row_new ();
      GtkWidget *remove = gtk_button_new_from_icon_name ("user-trash-symbolic");

      gtk_string_list_append (names, p->name);
      if (g_str_equal (p->id, default_id))
        default_index = i + 1;
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (expander), *p->name != '\0' ? p->name : _("Unnamed"));
      gtk_widget_set_tooltip_text (remove, _("Remove Profile"));
      gtk_widget_set_valign (remove, GTK_ALIGN_CENTER);
      gtk_widget_add_css_class (remove, "flat");
      g_object_set_data_full (G_OBJECT (remove), "flick-profile", g_strdup (p->id), g_free);
      g_signal_connect (remove, "clicked", G_CALLBACK (on_remove), page);
      adw_expander_row_add_suffix (ADW_EXPANDER_ROW (expander), remove);

      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander), entry_row (page, p, "name", _("Name"), p->name));
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander),
                                entry_row (page, p, "command", _("Command"), p->command));
#ifndef G_OS_WIN32
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander), login_shell_row (page, p));
#endif
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander),
                                entry_row (page, p, "directory", _("Folder"), p->directory));
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander),
                                entry_row (page, p, "font", _("Font"),
                                           p->font));
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander), theme_row (page, p, FALSE));
      adw_expander_row_add_row (ADW_EXPANDER_ROW (expander), theme_row (page, p, TRUE));
      adw_preferences_group_add (page->list, expander);
      g_ptr_array_add (page->rows, expander);
    }

  g_signal_handlers_block_by_func (page->default_row, on_default_selected, page);
  adw_combo_row_set_model (page->default_row, G_LIST_MODEL (names));
  adw_combo_row_set_selected (page->default_row, default_index);
  g_signal_handlers_unblock_by_func (page->default_row, on_default_selected, page);
  g_object_unref (names);
}

static void
on_profiles_changed (GSettings *settings, const char *key, Page *page)
{
  if (page->saving)
    return;
  g_ptr_array_unref (page->profiles);
  page->profiles = flick_profiles_load (settings);
  rebuild (page);
}

GtkWidget *
flick_preferences_profiles_page (GSettings *settings)
{
  Page *page = g_new0 (Page, 1);
  GtkWidget *prefs_page = adw_preferences_page_new ();
  GtkWidget *defaults = adw_preferences_group_new ();
  GtkWidget *add = gtk_button_new_from_icon_name ("list-add-symbolic");

  page->settings = settings;
  page->profiles = flick_profiles_load (settings);
  page->rows = g_ptr_array_new ();
  page->themes = flick_theme_list ();
  g_object_set_data_full (G_OBJECT (prefs_page), "flick-profiles-page", page, (GDestroyNotify) page_free);

  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (prefs_page), _("Profiles"));
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (prefs_page), "system-users-symbolic");

  page->default_row = ADW_COMBO_ROW (adw_combo_row_new ());
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (page->default_row), _("Default Profile"));
  adw_action_row_set_subtitle (ADW_ACTION_ROW (page->default_row), _("For new windows and tabs"));
  g_signal_connect (page->default_row, "notify::selected", G_CALLBACK (on_default_selected), page);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (defaults), GTK_WIDGET (page->default_row));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (prefs_page), ADW_PREFERENCES_GROUP (defaults));

  page->list = ADW_PREFERENCES_GROUP (adw_preferences_group_new ());
  adw_preferences_group_set_title (page->list, _("Profiles"));
  gtk_widget_set_tooltip_text (add, _("Add Profile"));
  gtk_widget_add_css_class (add, "flat");
  g_signal_connect (add, "clicked", G_CALLBACK (on_add), page);
  adw_preferences_group_set_header_suffix (page->list, add);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (prefs_page), page->list);

  rebuild (page);
  g_signal_connect (settings, "changed::profiles", G_CALLBACK (on_profiles_changed), page);
  g_signal_connect (settings, "changed::default-profile", G_CALLBACK (on_profiles_changed), page);
  return prefs_page;
}
