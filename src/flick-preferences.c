/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-appearance.h"
#include "flick-fonts.h"
#include "flick-plugins.h"
#include "flick-preferences.h"
#include "flick-shortcuts.h"
#include "flick-theme.h"
#include "flick-theme-preview.h"

/* A combo row over a string setting with fixed choices. */
typedef struct {
  GSettings *settings;
  const char *key;
  const char * const *values;
} Choice;

static void
on_choice_selected (AdwComboRow *row, GParamSpec *pspec, Choice *choice)
{
  guint selected = adw_combo_row_get_selected (row);
  if (selected != GTK_INVALID_LIST_POSITION && choice->values[selected] != NULL)
    g_settings_set_string (choice->settings, choice->key, choice->values[selected]);
}

static void
select_value (AdwComboRow *row, Choice *choice)
{
  g_autofree char *value = g_settings_get_string (choice->settings, choice->key);
  for (guint i = 0; choice->values[i] != NULL; i++)
    if (g_str_equal (choice->values[i], value))
      adw_combo_row_set_selected (row, i);
}

static void
on_choice_setting (GSettings *settings, const char *key, AdwComboRow *row)
{
  Choice *choice = g_object_get_data (G_OBJECT (row), "flick-choice");
  g_signal_handlers_block_by_func (row, on_choice_selected, choice);
  select_value (row, choice);
  g_signal_handlers_unblock_by_func (row, on_choice_selected, choice);
}

static GtkWidget *
choice_row (GSettings *settings, const char *key, const char *title,
            const char * const *values, const char * const *labels, gboolean search)
{
  GtkWidget *row = adw_combo_row_new ();
  Choice *choice = g_new0 (Choice, 1);
  g_autofree char *signal = g_strconcat ("changed::", key, NULL);

  choice->settings = settings;
  choice->key = key;
  choice->values = values;
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  adw_combo_row_set_model (ADW_COMBO_ROW (row), G_LIST_MODEL (gtk_string_list_new (labels)));
  adw_combo_row_set_enable_search (ADW_COMBO_ROW (row), search);
  if (search)
    adw_combo_row_set_expression (ADW_COMBO_ROW (row),
                                  gtk_property_expression_new (GTK_TYPE_STRING_OBJECT, NULL, "string"));
  g_object_set_data_full (G_OBJECT (row), "flick-choice", choice, g_free);
  select_value (ADW_COMBO_ROW (row), choice);
  g_signal_connect (row, "notify::selected", G_CALLBACK (on_choice_selected), choice);
  g_signal_connect_object (settings, signal, G_CALLBACK (on_choice_setting), row, 0);
  return row;
}

/* The font: a Pango description string, "" for the platform's default. */

static gboolean
font_to_button (GValue *value, GVariant *variant, gpointer data)
{
  const char *text = g_variant_get_string (variant, NULL);
  PangoFontDescription *desc = pango_font_description_from_string (*text != '\0' ? text : "JetBrains Mono 11");
  g_value_take_boxed (value, desc);
  return TRUE;
}

static GVariant *
font_from_button (const GValue *value, const GVariantType *type, gpointer data)
{
  const PangoFontDescription *desc = g_value_get_boxed (value);
  g_autofree char *text = desc != NULL ? pango_font_description_to_string (desc) : g_strdup ("");
  return g_variant_new_string (text);
}

/* Monospace only. The dialog passes families and faces. */
static gboolean
is_monospace (gpointer item, gpointer data)
{
  if (PANGO_IS_FONT_FACE (item))
    item = pango_font_face_get_family (PANGO_FONT_FACE (item));
  return PANGO_IS_FONT_FAMILY (item) && pango_font_family_is_monospace (PANGO_FONT_FAMILY (item));
}

static void
on_font_reset (GtkButton *button, GSettings *settings)
{
  g_settings_reset (settings, "font");
}

static GtkWidget *
font_row (GSettings *settings)
{
  GtkWidget *row = adw_action_row_new ();
  GtkFontDialog *dialog = gtk_font_dialog_new ();
  GtkWidget *button = gtk_font_dialog_button_new (dialog);
  GtkWidget *reset = gtk_button_new_from_icon_name ("edit-undo-symbolic");

  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Font"));
  gtk_font_dialog_set_title (dialog, _("Terminal Font"));
  gtk_font_dialog_set_filter (dialog, GTK_FILTER (gtk_custom_filter_new (is_monospace, NULL, NULL)));
  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  g_settings_bind_with_mapping (settings, "font", button, "font-desc", G_SETTINGS_BIND_DEFAULT,
                                font_to_button, font_from_button, NULL, NULL);

  gtk_widget_set_tooltip_text (reset, _("Use the Default Font"));
  gtk_widget_set_valign (reset, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (reset, "flat");
  g_signal_connect (reset, "clicked", G_CALLBACK (on_font_reset), settings);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), reset);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
  return row;
}

static GtkWidget *
switch_row (GSettings *settings, const char *key, const char *title, const char *subtitle)
{
  GtkWidget *row = adw_switch_row_new ();

  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  if (subtitle != NULL)
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);
  g_settings_bind (settings, key, row, "active", G_SETTINGS_BIND_DEFAULT);
  return row;
}

static GtkWidget *
group (const char *title, ...)
{
  GtkWidget *group = adw_preferences_group_new ();
  va_list rows;

  adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), title);
  va_start (rows, title);
  for (GtkWidget *row = va_arg (rows, GtkWidget *); row != NULL; row = va_arg (rows, GtkWidget *))
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
  va_end (rows);
  return group;
}

/* The dropdown's hotkey: shown as keys, recorded by pressing them (as on
 * the Shortcuts page), with a way back to F12. */
typedef struct {
  GSettings *settings;
  GtkWidget *row;
  AdwDialog *dialog;
} HotkeyRecording;

static void
update_hotkey_row (GSettings *settings, const char *key, GtkWidget *row)
{
  g_autofree char *accel = g_settings_get_string (settings, "dropdown-shortcut");
  g_autoptr (GVariant) fallback = g_settings_get_default_value (settings, "dropdown-shortcut");

  gtk_shortcut_label_set_accelerator (g_object_get_data (G_OBJECT (row), "flick-label"), accel);
  gtk_widget_set_visible (g_object_get_data (G_OBJECT (row), "flick-reset"),
                          g_strcmp0 (accel, g_variant_get_string (fallback, NULL)) != 0);
}

static void
on_hotkey_recording_closed (AdwDialog *dialog, HotkeyRecording *recording)
{
  flick_shortcuts_set_paused (FALSE);
  flick_application_pause_hotkey (FLICK_APPLICATION (g_application_get_default ()), FALSE);
  g_free (recording);
}

static gboolean
on_hotkey_key (GtkEventControllerKey *controller, guint keyval, guint keycode,
               GdkModifierType state, HotkeyRecording *recording)
{
  GdkModifierType mods = state & gtk_accelerator_get_default_mod_mask ();
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (controller));

  if (event != NULL && gdk_key_event_is_modifier (event))
    return GDK_EVENT_STOP;   /* wait for the key that comes with them */
  if (!(keyval == GDK_KEY_Escape && mods == 0))
    {
      GdkDisplay *display = gtk_widget_get_display (gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (controller)));
      g_autofree char *accel = gtk_accelerator_name (flick_shortcuts_recorded_keyval (display, keyval, keycode), mods);
      g_settings_set_string (recording->settings, "dropdown-shortcut", accel);
      g_debug ("dropdown hotkey recorded: %s", accel);
    }
  adw_dialog_close (recording->dialog);
  return GDK_EVENT_STOP;
}

static void
on_hotkey_record (GtkWidget *widget, GSettings *settings)
{
  HotkeyRecording *recording = g_new0 (HotkeyRecording, 1);
  AdwDialog *dialog = adw_alert_dialog_new (_("New Dropdown Hotkey"),
                                            _("Press the new shortcut, or Escape to cancel."));
  GtkEventController *keys = gtk_event_controller_key_new ();

  recording->settings = settings;
  recording->dialog = dialog;
  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "cancel", _("_Cancel"));
  gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_hotkey_key), recording);
  gtk_widget_add_controller (GTK_WIDGET (dialog), keys);
  g_signal_connect (dialog, "closed", G_CALLBACK (on_hotkey_recording_closed), recording);
  /* Neither flickterm's shortcuts nor the old hotkey may take the keys. */
  flick_shortcuts_set_paused (TRUE);
  flick_application_pause_hotkey (FLICK_APPLICATION (g_application_get_default ()), TRUE);
  adw_dialog_present (dialog, widget);
}

static void
on_hotkey_reset (GtkButton *button, GSettings *settings)
{
  g_settings_reset (settings, "dropdown-shortcut");
}

static GtkWidget *
hotkey_row (GSettings *settings)
{
  GtkWidget *row = adw_action_row_new ();
  GtkWidget *label = gtk_shortcut_label_new ("");
  GtkWidget *reset = gtk_button_new_from_icon_name ("edit-undo-symbolic");

  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Hotkey"));
  gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
  gtk_widget_set_valign (reset, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (label, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (reset, "flat");
  gtk_widget_set_tooltip_text (reset, _("Reset"));
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), label);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), reset);
  g_object_set_data (G_OBJECT (row), "flick-label", label);
  g_object_set_data (G_OBJECT (row), "flick-reset", reset);
  g_signal_connect (row, "activated", G_CALLBACK (on_hotkey_record), settings);
  g_signal_connect (reset, "clicked", G_CALLBACK (on_hotkey_reset), settings);
  g_signal_connect_object (settings, "changed::dropdown-shortcut", G_CALLBACK (update_hotkey_row), row, 0);
  update_hotkey_row (settings, "dropdown-shortcut", row);
  return row;
}

/* One theme for both styles: one row, called just "Theme". */
static void
on_theme_same (GSettings *settings, const char *key, GtkWidget *light)
{
  gboolean same = g_settings_get_boolean (settings, "theme-same");
  gtk_widget_set_visible (g_object_get_data (G_OBJECT (light), "flick-dark-row"), !same);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (light), same ? _("Theme") : _("Light Theme"));
}

static GtkWidget *
appearance_page (GSettings *settings)
{
  static const char * const schemes[] = { "default", "light", "dark", NULL };
  const char *scheme_labels[] = { _("Follow System"), _("Light"), _("Dark"), NULL };
  static const char * const shapes[] = { "block", "ibeam", "underline", NULL };
  const char *shape_labels[] = { _("Block"), _("I-Beam"), _("Underline"), NULL };
  /* The list of names is both the values and the labels; kept alive by
   * the rows (their Choice points into it). */
  GStrv themes = flick_theme_list ();
  GtkWidget *page = adw_preferences_page_new ();
  GtkWidget *light = choice_row (settings, "theme-light", _("Light Theme"),
                                 (const char * const *) themes, (const char * const *) themes, TRUE);
  GtkWidget *dark = choice_row (settings, "theme-dark", _("Dark Theme"),
                                (const char * const *) themes, (const char * const *) themes, TRUE);

  g_object_set_data_full (G_OBJECT (page), "flick-themes", themes, (GDestroyNotify) g_strfreev);
  /* Each theme in the lists with a swatch of its colors. */
  for (GtkWidget **row = (GtkWidget *[]) { light, dark, NULL }; *row != NULL; row++)
    {
      g_autoptr (GtkListItemFactory) swatches = flick_theme_swatch_factory_new ();
      adw_combo_row_set_list_factory (ADW_COMBO_ROW (*row), swatches);
    }
  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (page), _("Appearance"));
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (page), "applications-graphics-symbolic");
  GtkWidget *same = switch_row (settings, "theme-same", _("Same Theme in Light and Dark"), NULL);
  g_signal_connect_object (settings, "changed::theme-same", G_CALLBACK (on_theme_same), light, 0);
  g_object_set_data (G_OBJECT (light), "flick-dark-row", dark);
  on_theme_same (settings, "theme-same", light);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Colors"),
    choice_row (settings, "color-scheme", _("Style"), schemes, scheme_labels, FALSE),
    same, light, dark,
    switch_row (settings, "window-follows-theme", _("Color the Window to Match"), NULL),
    NULL)));
  {
    GtkWidget *previews = adw_preferences_group_new ();
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (previews), flick_theme_preview_new (settings));
    adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (previews));
  }
  GtkWidget *padding = adw_spin_row_new_with_range (0, 40, 1);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (padding), _("Padding"));
  g_settings_bind (settings, "padding", padding, "value", G_SETTINGS_BIND_DEFAULT);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Text"),
    font_row (settings), padding,
    choice_row (settings, "cursor-shape", _("Cursor Shape"), shapes, shape_labels, FALSE),
    switch_row (settings, "cursor-blink", _("Blinking Cursor"), NULL),
    NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Tabs"),
    switch_row (settings, "always-show-tab-bar", _("Always Show Tab Bar"), NULL),
    NULL)));
  return page;
}

static GtkWidget *
behaviour_page (GSettings *settings)
{
  GtkWidget *page = adw_preferences_page_new ();
  GtkWidget *scrollback = adw_spin_row_new_with_range (0, 1000000, 1000);

  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (scrollback), _("Lines of Scrollback"));
  g_settings_bind (settings, "scrollback-lines", scrollback, "value", G_SETTINGS_BIND_DEFAULT);

  GtkWidget *wheel = adw_spin_row_new_with_range (1, 20, 1);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (wheel), _("Lines per Mouse Wheel Step"));
  g_settings_bind (settings, "wheel-scroll-lines", wheel, "value", G_SETTINGS_BIND_DEFAULT);
  GtkWidget *touchpad = adw_spin_row_new_with_range (10, 500, 10);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (touchpad), _("Touchpad Speed (%)"));
  g_settings_bind (settings, "touchpad-scroll-speed", touchpad, "value", G_SETTINGS_BIND_DEFAULT);

  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (page), _("Behavior"));
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (page), "preferences-system-symbolic");
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Terminals"),
    switch_row (settings, "confirm-close-running", _("Ask Before Closing"),
                _("When a program is still running")),
    scrollback, NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Scrolling"),
    wheel, touchpad,
    switch_row (settings, "scroll-on-keystroke", _("Scroll on Keystroke"), NULL),
    switch_row (settings, "scroll-on-output", _("Scroll on Output"), NULL),
    NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Copy and Paste"),
    switch_row (settings, "copy-on-select", _("Copy Selected Text Automatically"), NULL),
    switch_row (settings, "right-click-paste", _("Paste with Right-Click"),
                _("Hold Shift and right-click to open the menu")),
    switch_row (settings, "confirm-unsafe-paste", _("Ask Before Risky Pastes"),
                _("When pasted text could run commands right away")),
    NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Bell"),
    switch_row (settings, "audible-bell", _("Audible Bell"), NULL),
    switch_row (settings, "visual-bell", _("Visual Bell"), NULL),
    NULL)));
  static const char * const erase_values[] = { "auto", "ascii-backspace", "ascii-delete", "delete-sequence", NULL };
  const char * const erase_labels[] = { _("Automatic"), _("Control-H"), _("ASCII DEL"), _("Escape Sequence"), NULL };
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Keys"),
    choice_row (settings, "backspace-binding", _("Backspace Key"), erase_values, erase_labels, FALSE),
    choice_row (settings, "delete-binding", _("Delete Key"), erase_values, erase_labels, FALSE),
    NULL)));
  GtkWidget *columns = adw_spin_row_new_with_range (20, 500, 1);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (columns), _("Columns"));
  g_settings_bind (settings, "default-columns", columns, "value", G_SETTINGS_BIND_DEFAULT);
  GtkWidget *rows = adw_spin_row_new_with_range (5, 200, 1);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (rows), _("Rows"));
  g_settings_bind (settings, "default-rows", rows, "value", G_SETTINGS_BIND_DEFAULT);
  /* As in Ptyxis: the switch on, the last size; off, the set size, shown. */
  GtkWidget *window_size = adw_expander_row_new ();
  GtkWidget *restore_size = gtk_switch_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (window_size), _("Restore Window Size"));
  adw_expander_row_set_subtitle (ADW_EXPANDER_ROW (window_size),
                                 _("Open new windows at the last used size"));
  gtk_widget_set_valign (restore_size, GTK_ALIGN_CENTER);
  adw_expander_row_add_suffix (ADW_EXPANDER_ROW (window_size), restore_size);
  g_settings_bind (settings, "restore-window-size", restore_size, "active", G_SETTINGS_BIND_DEFAULT);
  g_object_bind_property (restore_size, "active", window_size, "expanded",
                          G_BINDING_SYNC_CREATE | G_BINDING_INVERT_BOOLEAN | G_BINDING_BIDIRECTIONAL);
  adw_expander_row_add_row (ADW_EXPANDER_ROW (window_size), columns);
  adw_expander_row_add_row (ADW_EXPANDER_ROW (window_size), rows);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Shell Integration"),
    switch_row (settings, "shell-integration", _("Shell Integration"),
                _("Needed for command notifications and opening tabs in the same folder")),
    switch_row (settings, "notify-command-finished", _("Notify When a Long Command Finishes"),
                _("When a command takes longer than 10 seconds and you are not looking")),
    NULL)));
  GtkWidget *height = adw_spin_row_new_with_range (20, 100, 5);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (height), _("Height (% of the Screen)"));
  g_settings_bind (settings, "dropdown-height", height, "value", G_SETTINGS_BIND_DEFAULT);
  GtkWidget *keys = hotkey_row (settings);
  static const char * const placement_values[] = { "overlay", "xwayland", NULL };
  const char * const placement_labels[] = { _("Overlay"), _("Window"), NULL };
  GtkWidget *placement = choice_row (settings, "dropdown-wayland-placement", _("Position on GNOME"),
                                     placement_values, placement_labels, FALSE);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Dropdown Terminal"),
    switch_row (settings, "dropdown-hotkey", _("Global Hotkey"),
                _("Show and hide a terminal at the top of the screen")),
    keys, height, placement, NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Startup"),
    switch_row (settings, "restore-session", _("Restore Windows and Tabs"),
                NULL),
    window_size,
    switch_row (settings, "run-in-background", _("Run in Background"),
                _("Start at login so new windows open instantly")),
    switch_row (settings, "separate-processes", _("Separate Process for Each Window"),
                _("Windows open more slowly, but a crash only affects one window")),
    NULL)));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group (_("Updates"),
    switch_row (settings, "notify-updates", _("Notify About New Versions"),
                _("Checks GitHub once a day")),
    NULL)));
  return page;
}

GtkWindow *
flick_preferences_new (GSettings *settings)
{
  FlickPreferences *window = g_object_new (FLICK_TYPE_PREFERENCES, NULL);

  flick_preferences_add_page (window, appearance_page (settings));
  flick_preferences_add_page (window, behaviour_page (settings));
  flick_preferences_add_page (window, flick_preferences_profiles_page (settings));
  flick_preferences_add_page (window, flick_preferences_shortcuts_page (settings, window));
  GtkWidget *plugins = flick_preferences_plugins_page (FLICK_APPLICATION (g_application_get_default ()), window);
  if (plugins != NULL)
    flick_preferences_add_page (window, plugins);
  return GTK_WINDOW (window);
}
