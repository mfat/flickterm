/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The frame of the preferences: the pages listed in a sidebar with the
 * selected one beside it, one after the other in a narrow window, and a
 * search over every setting's title. As in sshPilot. (AdwPreferencesDialog
 * has its pages in a bar at the top or bottom, and no sidebar; and no
 * AdwDialog can be resized.) */
#include <glib/gi18n.h>

#include "flick-preferences.h"
#include "flick-shortcuts.h"

struct _FlickPreferences
{
  AdwWindow parent_instance;

  AdwToastOverlay *toasts;
  AdwNavigationSplitView *split;
  AdwNavigationPage *content;   /* titled as the page it shows */
  GtkStack *pages;              /* AdwPreferencesPage */
  GtkListBox *sidebar;          /* a row for each, in order */
  GtkStack *sidebar_stack;      /* "pages", "results", "empty" */
  GtkSearchBar *search_bar;
  GtkEditable *search_entry;
  GtkListBox *results;
  GtkWidget *highlighted;       /* the setting search led to, for a moment (weak) */
  guint reveal_id, highlight_id;
};

G_DEFINE_FINAL_TYPE (FlickPreferences, flick_preferences, ADW_TYPE_WINDOW)

#define PAGE "flick-page"       /* on sidebar and result rows: AdwPreferencesPage */
#define SETTING "flick-setting" /* on result rows: AdwPreferencesRow, or unset for a page */

static GtkWidget *
icon_and_labels (const char *icon, const char *title, const char *subtitle)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *labels = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
  const char * const texts[] = { title, subtitle };

  gtk_widget_set_margin_top (box, 6);
  gtk_widget_set_margin_bottom (box, 6);
  gtk_box_append (GTK_BOX (box), gtk_image_new_from_icon_name (icon));
  gtk_widget_set_valign (labels, GTK_ALIGN_CENTER);
  for (guint i = 0; i < G_N_ELEMENTS (texts); i++)
    if (texts[i] != NULL)
      {
        GtkWidget *label = gtk_label_new (texts[i]);
        gtk_label_set_xalign (GTK_LABEL (label), 0);
        gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
        if (i > 0)
          {
            gtk_widget_add_css_class (label, "caption");
            gtk_widget_add_css_class (label, "dim-label");
          }
        gtk_box_append (GTK_BOX (labels), label);
      }
  gtk_box_append (GTK_BOX (box), labels);
  return box;
}

static void
select_page (FlickPreferences *self, GtkWidget *page)
{
  GtkListBoxRow *row;

  for (int i = 0; (row = gtk_list_box_get_row_at_index (self->sidebar, i)) != NULL; i++)
    if (g_object_get_data (G_OBJECT (row), PAGE) == page)
      gtk_list_box_select_row (self->sidebar, row);
  adw_navigation_split_view_set_show_content (self->split, TRUE);
}

static void
on_page_selected (GtkListBox *list, GtkListBoxRow *row, FlickPreferences *self)
{
  if (row == NULL)
    return;
  AdwPreferencesPage *page = g_object_get_data (G_OBJECT (row), PAGE);
  gtk_stack_set_visible_child (self->pages, GTK_WIDGET (page));
  adw_navigation_page_set_title (self->content, adw_preferences_page_get_title (page));
  g_debug ("preferences page: %s", adw_preferences_page_get_title (page));
}

/* Also for the row that is selected already: in a narrow window the page
 * is behind the list. */
static void
on_page_activated (GtkListBox *list, GtkListBoxRow *row, FlickPreferences *self)
{
  adw_navigation_split_view_set_show_content (self->split, TRUE);
}

/* Search. */

static gboolean
matches (char **words, const char *title, const char *more)
{
  g_autofree char *text = g_strconcat (title, " ", more, NULL);
  g_autofree char *folded = g_utf8_casefold (text, -1);

  for (guint i = 0; words[i] != NULL; i++)
    if (*words[i] != '\0' && strstr (folded, words[i]) == NULL)
      return FALSE;
  return TRUE;
}

/* How well a setting fits the search: its title starts with the text, its
 * title has the words, or they are in its subtitle or where it is. */
enum { TITLE_START, TITLE, ELSEWHERE, NO_MATCH };

static int
rank (const char *text, char **words, const char *title, const char *more)
{
  g_autofree char *folded = g_utf8_casefold (title, -1);
  return g_str_has_prefix (folded, text) ? TITLE_START
         : matches (words, title, NULL) ? TITLE
         : matches (words, title, more) ? ELSEWHERE : NO_MATCH;
}

static void
add_result (FlickPreferences *self, AdwPreferencesPage *page, GtkWidget *setting,
            const char *title, const char *where)
{
  GtkWidget *row = gtk_list_box_row_new ();

  gtk_list_box_row_set_child (GTK_LIST_BOX_ROW (row),
                              icon_and_labels (adw_preferences_page_get_icon_name (page), title, where));
  g_object_set_data (G_OBJECT (row), PAGE, page);
  /* A profile's rows can go while its result is still listed. */
  if (setting != NULL)
    g_object_set_data_full (G_OBJECT (row), SETTING, g_object_ref (setting), g_object_unref);
  gtk_list_box_append (self->results, row);
}

static void
search_in (FlickPreferences *self, AdwPreferencesPage *page, GtkWidget *widget, const char *group,
           const char *text, char **words, int wanted)
{
  if (!gtk_widget_get_visible (widget) || GTK_IS_POPOVER (widget))
    return;
  if (ADW_IS_PREFERENCES_GROUP (widget))
    group = adw_preferences_group_get_title (ADW_PREFERENCES_GROUP (widget));
  if (ADW_IS_PREFERENCES_ROW (widget))
    {
      const char *title = adw_preferences_row_get_title (ADW_PREFERENCES_ROW (widget));
      const char *subtitle = ADW_IS_ACTION_ROW (widget) ? adw_action_row_get_subtitle (ADW_ACTION_ROW (widget)) : NULL;
      const char *page_title = adw_preferences_page_get_title (page);
      GtkWidget *expander = gtk_widget_get_ancestor (gtk_widget_get_parent (widget), ADW_TYPE_EXPANDER_ROW);
      /* Where it is: the profile it belongs to, or its group. */
      const char *within = expander != NULL ? adw_preferences_row_get_title (ADW_PREFERENCES_ROW (expander)) : group;
      gboolean named = within != NULL && *within != '\0' && g_strcmp0 (within, page_title) != 0;
      g_autofree char *where = named ? g_strdup_printf ("%s › %s", page_title, within) : g_strdup (page_title);
      g_autofree char *more = g_strconcat (where, " ", subtitle, NULL);

      /* An expander row's own header is a row with the same title inside it. */
      if ((expander == NULL || g_strcmp0 (title, within) != 0) && *title != '\0'
          && rank (text, words, title, more) == wanted)
        add_result (self, page, widget, title, where);
    }
  for (GtkWidget *child = gtk_widget_get_first_child (widget); child != NULL; child = gtk_widget_get_next_sibling (child))
    search_in (self, page, child, group, text, words, wanted);
}

static void
on_search_changed (GtkSearchEntry *entry, FlickPreferences *self)
{
  g_autofree char *text = g_strstrip (g_utf8_casefold (gtk_editable_get_text (GTK_EDITABLE (entry)), -1));
  g_auto (GStrv) words = g_strsplit (text, " ", -1);
  GtkListBoxRow *row;

  g_debug ("preferences search: %s", gtk_editable_get_text (GTK_EDITABLE (entry)));
  gtk_list_box_remove_all (self->results);
  if (*text == '\0')
    {
      gtk_stack_set_visible_child_name (self->sidebar_stack, "pages");
      return;
    }
  /* Pages by name first, then the settings, best first: gtk_stack only
   * hides the others by not mapping them, their rows stay "visible". */
  for (int i = 0; (row = gtk_list_box_get_row_at_index (self->sidebar, i)) != NULL; i++)
    {
      AdwPreferencesPage *page = g_object_get_data (G_OBJECT (row), PAGE);
      if (matches (words, adw_preferences_page_get_title (page), NULL))
        add_result (self, page, NULL, adw_preferences_page_get_title (page), NULL);
    }
  for (int wanted = TITLE_START; wanted < NO_MATCH; wanted++)
    for (int i = 0; (row = gtk_list_box_get_row_at_index (self->sidebar, i)) != NULL; i++)
      {
        AdwPreferencesPage *page = g_object_get_data (G_OBJECT (row), PAGE);
        for (GtkWidget *child = gtk_widget_get_first_child (GTK_WIDGET (page)); child != NULL;
             child = gtk_widget_get_next_sibling (child))
          search_in (self, page, child, NULL, text, words, wanted);
      }
  gtk_stack_set_visible_child_name (self->sidebar_stack,
                                    gtk_list_box_get_row_at_index (self->results, 0) != NULL ? "results" : "empty");
}

static void
set_highlighted (FlickPreferences *self, GtkWidget *setting)
{
  g_clear_handle_id (&self->highlight_id, g_source_remove);
  if (self->highlighted != NULL)
    gtk_widget_remove_css_class (self->highlighted, "found-setting");
  g_set_weak_pointer (&self->highlighted, setting);
  if (setting != NULL)
    gtk_widget_add_css_class (setting, "found-setting");
}

static gboolean
end_highlight (gpointer data)
{
  FlickPreferences *self = data;
  self->highlight_id = 0;
  set_highlighted (self, NULL);
  return G_SOURCE_REMOVE;
}

/* Once its page is laid out: focus scrolls to it. */
static gboolean
reveal_setting (gpointer data)
{
  FlickPreferences *self = data;

  self->reveal_id = 0;
  if (self->highlighted != NULL && gtk_widget_get_mapped (self->highlighted))
    {
      gtk_widget_grab_focus (self->highlighted);
      g_debug ("preferences setting: %s", adw_preferences_row_get_title (ADW_PREFERENCES_ROW (self->highlighted)));
    }
  self->highlight_id = g_timeout_add (1500, end_highlight, self);
  return G_SOURCE_REMOVE;
}

static void
on_result_activated (GtkListBox *list, GtkListBoxRow *row, FlickPreferences *self)
{
  GtkWidget *setting = g_object_get_data (G_OBJECT (row), SETTING);

  g_clear_handle_id (&self->reveal_id, g_source_remove);
  set_highlighted (self, setting);
  select_page (self, g_object_get_data (G_OBJECT (row), PAGE));
  if (setting == NULL)
    return;
  for (GtkWidget *w = gtk_widget_get_parent (setting); w != NULL; w = gtk_widget_get_parent (w))
    if (ADW_IS_EXPANDER_ROW (w))
      adw_expander_row_set_expanded (ADW_EXPANDER_ROW (w), TRUE);
  self->reveal_id = g_timeout_add (300, reveal_setting, self);   /* after the expander's and split view's animations */
}

static void
on_search_activate (GtkSearchEntry *entry, FlickPreferences *self)
{
  GtkListBoxRow *first = gtk_list_box_get_row_at_index (self->results, 0);
  if (first != NULL)
    on_result_activated (self->results, first, self);
}

static gboolean
on_search_key (GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state,
               FlickPreferences *self)
{
  GtkListBoxRow *first = gtk_list_box_get_row_at_index (self->results, 0);

  if ((keyval != GDK_KEY_Down && keyval != GDK_KEY_KP_Down) || first == NULL)
    return GDK_EVENT_PROPAGATE;
  gtk_widget_grab_focus (GTK_WIDGET (first));
  return GDK_EVENT_STOP;
}

static gboolean
on_find (GtkWidget *widget, GVariant *args, gpointer data)
{
  FlickPreferences *self = FLICK_PREFERENCES (widget);

  adw_navigation_split_view_set_show_content (self->split, FALSE);   /* the search is in the sidebar */
  gtk_search_bar_set_search_mode (self->search_bar, TRUE);
  gtk_widget_grab_focus (GTK_WIDGET (self->search_entry));
  return TRUE;
}

/* The search bar slides away with the focus still in it, and its entry takes
 * Escape until it has: the pages get the focus at once. */
static void
on_search_mode (GtkSearchBar *bar, GParamSpec *pspec, FlickPreferences *self)
{
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (self));
  GtkListBoxRow *row = gtk_list_box_get_selected_row (self->sidebar);

  if (gtk_search_bar_get_search_mode (bar) || focus == NULL || !gtk_widget_is_ancestor (focus, GTK_WIDGET (bar)))
    return;
  gtk_stack_set_visible_child_name (self->sidebar_stack, "pages");   /* the results' focus would go with them */
  if (row != NULL)
    gtk_widget_grab_focus (GTK_WIDGET (row));
}

static GtkWidget *
scrolled (GtkWidget *child)
{
  GtkWidget *window = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (window), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (window), child);
  return window;
}

static AdwNavigationPage *
build_sidebar (FlickPreferences *self)
{
  GtkWidget *view = adw_toolbar_view_new ();
  GtkWidget *header = adw_header_bar_new ();
  GtkWidget *button = gtk_toggle_button_new ();
  GtkWidget *entry = gtk_search_entry_new ();
  GtkWidget *empty = adw_status_page_new ();
  GtkEventController *keys = gtk_event_controller_key_new ();

  self->search_bar = GTK_SEARCH_BAR (gtk_search_bar_new ());
  self->search_entry = GTK_EDITABLE (entry);
  gtk_button_set_icon_name (GTK_BUTTON (button), "system-search-symbolic");
  gtk_widget_set_tooltip_text (button, _("Search"));
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), button);
  g_object_bind_property (button, "active", self->search_bar, "search-mode-enabled", G_BINDING_BIDIRECTIONAL);
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_search_bar_set_child (self->search_bar, entry);
  gtk_search_bar_connect_entry (self->search_bar, self->search_entry);
  gtk_search_bar_set_key_capture_widget (self->search_bar, GTK_WIDGET (self));
  g_signal_connect (self->search_bar, "notify::search-mode-enabled", G_CALLBACK (on_search_mode), self);
  g_signal_connect (entry, "search-changed", G_CALLBACK (on_search_changed), self);
  g_signal_connect (entry, "activate", G_CALLBACK (on_search_activate), self);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_search_key), self);
  gtk_widget_add_controller (entry, keys);

  self->sidebar = GTK_LIST_BOX (gtk_list_box_new ());
  gtk_widget_add_css_class (GTK_WIDGET (self->sidebar), "navigation-sidebar");
  g_signal_connect (self->sidebar, "row-selected", G_CALLBACK (on_page_selected), self);
  g_signal_connect (self->sidebar, "row-activated", G_CALLBACK (on_page_activated), self);
  self->results = GTK_LIST_BOX (gtk_list_box_new ());
  gtk_widget_add_css_class (GTK_WIDGET (self->results), "navigation-sidebar");
  g_signal_connect (self->results, "row-activated", G_CALLBACK (on_result_activated), self);
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (empty), "system-search-symbolic");
  adw_status_page_set_title (ADW_STATUS_PAGE (empty), _("No Results"));
  gtk_widget_add_css_class (empty, "compact");

  self->sidebar_stack = GTK_STACK (gtk_stack_new ());
  gtk_stack_add_named (self->sidebar_stack, scrolled (GTK_WIDGET (self->sidebar)), "pages");
  gtk_stack_add_named (self->sidebar_stack, scrolled (GTK_WIDGET (self->results)), "results");
  gtk_stack_add_named (self->sidebar_stack, empty, "empty");

  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), GTK_WIDGET (self->search_bar));
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), GTK_WIDGET (self->sidebar_stack));
  return adw_navigation_page_new (view, _("Preferences"));
}

static void
flick_preferences_dispose (GObject *object)
{
  FlickPreferences *self = FLICK_PREFERENCES (object);

  g_clear_handle_id (&self->reveal_id, g_source_remove);
  g_clear_handle_id (&self->highlight_id, g_source_remove);
  g_clear_weak_pointer (&self->highlighted);
  G_OBJECT_CLASS (flick_preferences_parent_class)->dispose (object);
}

static void
flick_preferences_class_init (FlickPreferencesClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = flick_preferences_dispose;
  gtk_widget_class_add_binding (GTK_WIDGET_CLASS (klass), GDK_KEY_f, FLICK_PRIMARY_MASK, on_find, NULL);
  gtk_widget_class_add_binding_action (GTK_WIDGET_CLASS (klass), GDK_KEY_Escape, 0, "window.close", NULL);
}

/* What the tests wait for. */

static void
on_active (GtkWindow *window, GParamSpec *pspec, gpointer data)
{
  if (gtk_window_is_active (window))
    g_debug ("preferences has the keyboard");
}

static void
on_focus_widget (GtkWindow *window, GParamSpec *pspec, gpointer data)
{
  GtkWidget *focus = gtk_window_get_focus (window);
  if (focus != NULL && gtk_widget_get_ancestor (focus, ADW_TYPE_DIALOG) != NULL)
    g_debug ("preferences dialog ready");
}

static void
on_visible_dialog (AdwWindow *window, GParamSpec *pspec, gpointer data)
{
  if (adw_window_get_visible_dialog (window) == NULL)
    g_debug ("preferences dialog closed");
}

static void
on_unmap (GtkWidget *window, gpointer data)
{
  g_debug ("preferences closed");
}

static void
flick_preferences_init (FlickPreferences *self)
{
  GtkWidget *view = adw_toolbar_view_new ();
  AdwBreakpoint *narrow = adw_breakpoint_new (adw_breakpoint_condition_new_length (
    ADW_BREAKPOINT_CONDITION_MAX_WIDTH, 620, ADW_LENGTH_UNIT_SP));
  GValue yes = G_VALUE_INIT;

  self->pages = GTK_STACK (gtk_stack_new ());
  gtk_stack_set_transition_type (self->pages, GTK_STACK_TRANSITION_TYPE_CROSSFADE);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), adw_header_bar_new ());
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), GTK_WIDGET (self->pages));
  self->content = adw_navigation_page_new (view, _("Preferences"));

  self->split = ADW_NAVIGATION_SPLIT_VIEW (adw_navigation_split_view_new ());
  adw_navigation_split_view_set_min_sidebar_width (self->split, 180);
  adw_navigation_split_view_set_max_sidebar_width (self->split, 260);
  adw_navigation_split_view_set_sidebar (self->split, build_sidebar (self));
  adw_navigation_split_view_set_content (self->split, self->content);
  self->toasts = ADW_TOAST_OVERLAY (adw_toast_overlay_new ());
  adw_toast_overlay_set_child (self->toasts, GTK_WIDGET (self->split));

  gtk_window_set_title (GTK_WINDOW (self), _("Preferences"));
  adw_window_set_content (ADW_WINDOW (self), GTK_WIDGET (self->toasts));
  gtk_window_set_default_size (GTK_WINDOW (self), 900, 800);
  gtk_widget_set_size_request (GTK_WIDGET (self), 360, 200);   /* a breakpoint needs a minimum */
  g_value_init (&yes, G_TYPE_BOOLEAN);
  g_value_set_boolean (&yes, TRUE);
  adw_breakpoint_add_setter (narrow, G_OBJECT (self->split), "collapsed", &yes);
  g_value_unset (&yes);
  adw_window_add_breakpoint (ADW_WINDOW (self), narrow);

  g_signal_connect (self, "notify::is-active", G_CALLBACK (on_active), NULL);
  g_signal_connect (self, "notify::focus-widget", G_CALLBACK (on_focus_widget), NULL);
  g_signal_connect (self, "notify::visible-dialog", G_CALLBACK (on_visible_dialog), NULL);
  g_signal_connect (self, "unmap", G_CALLBACK (on_unmap), NULL);
}

void
flick_preferences_add_page (FlickPreferences *self,
                            GtkWidget        *page)
{
  GtkWidget *row = gtk_list_box_row_new ();
  AdwPreferencesPage *p = ADW_PREFERENCES_PAGE (page);

  gtk_stack_add_child (self->pages, page);
  gtk_list_box_row_set_child (GTK_LIST_BOX_ROW (row),
                              icon_and_labels (adw_preferences_page_get_icon_name (p),
                                               adw_preferences_page_get_title (p), NULL));
  g_object_set_data (G_OBJECT (row), PAGE, page);
  gtk_list_box_append (self->sidebar, row);
  if (gtk_list_box_get_selected_row (self->sidebar) == NULL)
    {
      gtk_list_box_select_row (self->sidebar, GTK_LIST_BOX_ROW (row));
      gtk_window_set_focus (GTK_WINDOW (self), row);   /* the arrow keys change pages at once */
    }
}

void
flick_preferences_add_toast (FlickPreferences *self,
                             AdwToast         *toast)
{
  adw_toast_overlay_add_toast (self->toasts, toast);
}
