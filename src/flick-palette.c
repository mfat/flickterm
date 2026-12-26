/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-palette.h"
#include "flick-profile.h"
#include "flick-shortcuts.h"
#include "flick-tab.h"

typedef struct
{
  FlickWindow *window;     /* weak */
  AdwDialog *dialog;
  GtkListBox *list;
  GtkEditable *entry;
  char *action;            /* what to do once closed: a detailed action name... */
  FlickPane *pane;         /* ...or a terminal to go to (weak) */
} Palette;

/* One row's: what it does, and how it fits the search. */
typedef struct
{
  char *action;
  FlickPane *pane;         /* weak */
  char *folded;            /* the title, to match */
  guint order;
  int rank;                /* lower is better; NO_MATCH hides it */
} Entry;

enum { TITLE_START, WORD_START, ANYWHERE, NO_MATCH };

static void
entry_free (gpointer data)
{
  Entry *entry = data;
  g_clear_weak_pointer (&entry->pane);
  g_free (entry->action);
  g_free (entry->folded);
  g_free (entry);
}

static Entry *
entry_of (GtkListBoxRow *row)
{
  return g_object_get_data (G_OBJECT (row), "flick-entry");
}

static void
add (Palette *self, const char *title, const char *action, const char *keys, FlickPane *pane)
{
  Entry *entry = g_new0 (Entry, 1);
  GtkWidget *row = gtk_list_box_row_new ();
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *label = gtk_label_new (title);
  g_autofree char *accel = action != NULL ? flick_shortcuts_get_first_accel (action) : NULL;
  int n = 0;

  while (gtk_list_box_get_row_at_index (self->list, n) != NULL)
    n++;
  entry->action = g_strdup (action);
  entry->folded = g_utf8_casefold (title, -1);
  entry->order = n;
  g_set_weak_pointer (&entry->pane, pane);

  if (pane != NULL)
    gtk_box_append (GTK_BOX (box), gtk_image_new_from_icon_name ("utilities-terminal-symbolic"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand (label, TRUE);
  gtk_box_append (GTK_BOX (box), label);
  if (pane != NULL)
    {
      GtkWidget *kind = gtk_label_new (_("Go to Terminal"));
      gtk_widget_add_css_class (kind, "dim-label");
      gtk_widget_add_css_class (kind, "caption");
      gtk_box_append (GTK_BOX (box), kind);
    }
  if (accel != NULL)
    gtk_box_append (GTK_BOX (box), gtk_shortcut_label_new (accel));
  if (keys != NULL)   /* a program's own */
    {
      GtkWidget *hint = gtk_label_new (keys);
      gtk_widget_add_css_class (hint, "dim-label");
      gtk_box_append (GTK_BOX (box), hint);
    }
  gtk_widget_set_margin_top (box, 8);
  gtk_widget_set_margin_bottom (box, 8);
  gtk_list_box_row_set_child (GTK_LIST_BOX_ROW (row), box);
  gtk_widget_set_focusable (row, FALSE);   /* the search keeps the keyboard, and moves the selection */
  g_object_set_data_full (G_OBJECT (row), "flick-entry", entry, entry_free);
  gtk_list_box_append (self->list, row);
}

/* Whether @action has something to act on in this window now. */
static gboolean
applies (const char *action, guint n_panes, int n_tabs, gboolean selection)
{
  static const char * const splits[] = { "win.focus(", "win.resize(", "win.equalize", "win.zoom-pane", "win.move-pane-",
                                        "win.move-split(" };
  static const char * const tabs[] = { "win.next-tab", "win.previous-tab", "win.move-tab-" };

  /* The palette itself; and tabs by number: the terminals are listed by name. */
  if (g_str_equal (action, "win.command-palette") || g_str_has_prefix (action, "win.select-tab("))
    return FALSE;
  for (guint i = 0; n_panes < 2 && i < G_N_ELEMENTS (splits); i++)
    if (g_str_has_prefix (action, splits[i]))
      return FALSE;
  for (guint i = 0; n_tabs < 2 && i < G_N_ELEMENTS (tabs); i++)
    if (g_str_has_prefix (action, tabs[i]))
      return FALSE;
  return selection || !g_str_equal (action, "win.copy");
}

/* A plugin's can be missing from this window, or turned off. */
static gboolean
has_action (FlickWindow *window, const char *action)
{
  return !g_str_has_prefix (action, "win.plugin.")
         || g_action_group_get_action_enabled (G_ACTION_GROUP (window), action + strlen ("win."));
}

static void
fill (Palette *self)
{
  GtkApplication *app = gtk_window_get_application (GTK_WINDOW (self->window));
  FlickPane *active = flick_window_get_active_pane (self->window);
  GtkWidget *tab = active != NULL ? gtk_widget_get_ancestor (GTK_WIDGET (active), FLICK_TYPE_TAB) : NULL;
  AdwTabView *view = flick_window_get_tab_view (self->window);
  gboolean selection = active != NULL && gtk_ghostty_terminal_has_selection (flick_pane_get_terminal (active));
  gsize n = 0;
  const FlickShortcut *table = flick_shortcuts_get_defaults (&n);

  /* The other terminals, of every window on show (not a hidden dropdown,
   * nor the window background mode keeps ready). */
  for (GList *w = gtk_application_get_windows (app); w != NULL; w = w->next)
    {
      if (!FLICK_IS_WINDOW (w->data) || !gtk_widget_get_visible (w->data))
        continue;
      AdwTabView *tabs = flick_window_get_tab_view (w->data);
      for (int i = 0; i < adw_tab_view_get_n_pages (tabs); i++)
        {
          GtkWidget *child = adw_tab_page_get_child (adw_tab_view_get_nth_page (tabs, i));
          g_autoptr (GList) all = FLICK_IS_TAB (child) ? flick_tab_get_panes (FLICK_TAB (child)) : NULL;
          for (GList *p = all; p != NULL; p = p->next)
            if (p->data != active)
              {
                const char *title = flick_pane_get_title (p->data);
                add (self, title != NULL ? title : "Flickterm", NULL, NULL, p->data);
              }
        }
    }

  for (gsize i = 0; i < n; i++)
    if (flick_shortcuts_is_used (i) && table[i].title != NULL && has_action (self->window, table[i].action)
        && applies (table[i].action, tab != NULL ? flick_tab_count_parts (FLICK_TAB (tab)) : 0, adw_tab_view_get_n_pages (view), selection))
      add (self, _(table[i].title), table[i].action, NULL, NULL);

  g_auto (GStrv) actions = g_action_group_list_actions (G_ACTION_GROUP (self->window));
  for (guint i = 0; actions[i] != NULL; i++)
    if (g_str_has_prefix (actions[i], "program."))
      {
        GAction *action = g_action_map_lookup_action (G_ACTION_MAP (self->window), actions[i]);
        const char *title = g_object_get_data (G_OBJECT (action), "flick-program-title");
        g_autofree char *name = g_strconcat ("win.", actions[i], NULL);
        if (title != NULL && g_action_get_enabled (action))
          add (self, title, name, g_object_get_data (G_OBJECT (action), "flick-program-keys"), NULL);
      }

  g_autoptr (GPtrArray) profiles = flick_profiles_load (flick_application_get_settings (FLICK_APPLICATION (app)));
  for (guint i = 0; i < profiles->len; i++)
    {
      const FlickProfile *p = profiles->pdata[i];
      g_autofree char *title = g_strdup_printf (_("New Tab with “%s”"), p->name);
      g_autofree char *action = g_action_print_detailed_name ("win.new-tab-profile", g_variant_new_string (p->id));
      add (self, title, action, NULL, NULL);
    }
  add (self, _("Follow System Style"), "app.color-scheme::default", NULL, NULL);
  add (self, _("Light Style"), "app.color-scheme::light", NULL, NULL);
  add (self, _("Dark Style"), "app.color-scheme::dark", NULL, NULL);
  add (self, _("Close Window"), "win.close", NULL, NULL);
  add (self, _("Share Diagnostic Info…"), "app.diagnostics", NULL, NULL);
  add (self, _("About Flickterm"), "app.about", NULL, NULL);
}

/* Search. */

static int
rank (const char *title, char **words, const char *text)
{
  int result = WORD_START;

  if (g_str_has_prefix (title, text))
    return TITLE_START;
  for (guint i = 0; words[i] != NULL; i++)
    {
      const char *found = *words[i] != '\0' ? strstr (title, words[i]) : title;
      if (found == NULL)
        return NO_MATCH;
      /* Any place it starts a word is as good. */
      while (found != NULL && found != title && g_unichar_isalnum (g_utf8_get_char (g_utf8_prev_char (found))))
        found = strstr (g_utf8_next_char (found), words[i]);
      if (found == NULL)
        result = ANYWHERE;
    }
  return result;
}

static int
compare (GtkListBoxRow *a, GtkListBoxRow *b, gpointer data)
{
  const Entry *x = entry_of (a), *y = entry_of (b);
  return x->rank != y->rank ? x->rank - y->rank : (int) x->order - (int) y->order;
}

static gboolean
shown (GtkListBoxRow *row, gpointer data)
{
  return entry_of (row)->rank != NO_MATCH;
}

/* The rows are sorted with those that do not match last. */
static void
select_row (Palette *self, int index)
{
  GtkListBoxRow *row = index >= 0 ? gtk_list_box_get_row_at_index (self->list, index) : NULL;

  if (row == NULL || entry_of (row)->rank == NO_MATCH)
    return;
  gtk_list_box_select_row (self->list, row);
  /* For screen readers: the focus stays in the search. */
  gtk_accessible_update_relation (GTK_ACCESSIBLE (self->entry), GTK_ACCESSIBLE_RELATION_ACTIVE_DESCENDANT, row, -1);
  gtk_viewport_scroll_to (GTK_VIEWPORT (gtk_widget_get_parent (GTK_WIDGET (self->list))), GTK_WIDGET (row), NULL);
}

static void
on_changed (GtkEditable *entry, Palette *self)
{
  g_autofree char *text = g_strstrip (g_utf8_casefold (gtk_editable_get_text (entry), -1));
  g_auto (GStrv) words = g_strsplit (text, " ", -1);
  GtkListBoxRow *row;

  for (int i = 0; (row = gtk_list_box_get_row_at_index (self->list, i)) != NULL; i++)
    entry_of (row)->rank = rank (entry_of (row)->folded, words, text);
  gtk_list_box_unselect_all (self->list);
  gtk_list_box_invalidate_sort (self->list);
  gtk_list_box_invalidate_filter (self->list);
  select_row (self, 0);
}

/* Arrows and Tab go round; a page stops at the ends. Home and End are the
 * search text's. */
static gboolean
on_key (GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, Palette *self)
{
  enum { PAGE_ROWS = 8 };
  GtkListBoxRow *row = gtk_list_box_get_selected_row (self->list);
  int index = row != NULL ? gtk_list_box_row_get_index (row) : 0;
  int n = 0;

  while ((row = gtk_list_box_get_row_at_index (self->list, n)) != NULL && entry_of (row)->rank != NO_MATCH)
    n++;
  switch (keyval)
    {
    case GDK_KEY_Down: case GDK_KEY_KP_Down: case GDK_KEY_Tab:
      index = index + 1 < n ? index + 1 : 0;
      break;
    case GDK_KEY_Up: case GDK_KEY_KP_Up: case GDK_KEY_ISO_Left_Tab:
      index = index > 0 ? index - 1 : n - 1;
      break;
    case GDK_KEY_Page_Down: case GDK_KEY_KP_Page_Down:
      index = MIN (index + PAGE_ROWS, n - 1);
      break;
    case GDK_KEY_Page_Up: case GDK_KEY_KP_Page_Up:
      index = MAX (index - PAGE_ROWS, 0);
      break;
    default:
      return GDK_EVENT_PROPAGATE;
    }
  select_row (self, index);
  return GDK_EVENT_STOP;
}

/* Doing it. */

static void
on_row_activated (GtkListBox *list, GtkListBoxRow *row, Palette *self)
{
  self->action = g_strdup (entry_of (row)->action);
  g_set_weak_pointer (&self->pane, entry_of (row)->pane);
  adw_dialog_close (self->dialog);
}

static void
on_activate (GtkText *entry, Palette *self)
{
  GtkListBoxRow *row = gtk_list_box_get_selected_row (self->list);
  if (row != NULL)
    on_row_activated (self->list, row, self);
}

/* After the dialog has gone and given the terminal its focus back: some
 * actions (Find) move it on. */
static gboolean
run (gpointer data)
{
  Palette *self = data;
  g_autofree char *name = NULL;
  g_autoptr (GVariant) target = NULL;

  if (self->pane != NULL)
    {
      GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self->pane));
      g_debug ("palette: terminal %s", flick_pane_get_title (self->pane));
      if (FLICK_IS_WINDOW (root))
        flick_window_show_pane (FLICK_WINDOW (root), self->pane);
    }
  else if (self->window != NULL && self->action != NULL
           && g_action_parse_detailed_name (self->action, &name, &target, NULL))
    {
      g_debug ("palette: %s", self->action);
      gtk_widget_activate_action_variant (GTK_WIDGET (self->window), name, target);
    }
  g_clear_weak_pointer (&self->window);
  g_clear_weak_pointer (&self->pane);
  g_free (self->action);
  g_free (self);
  return G_SOURCE_REMOVE;
}

static void
on_closed (AdwDialog *dialog, Palette *self)
{
  flick_shortcuts_set_paused (FALSE);
  if (self->window != NULL)
    g_object_set_data (G_OBJECT (self->window), "flick-palette", NULL);
  g_idle_add (run, self);
}

static gboolean
on_toggle (GtkWidget *widget, GVariant *args, gpointer data)
{
  adw_dialog_close (ADW_DIALOG (widget));
  return TRUE;
}

static void
on_ready (GtkEventControllerFocus *controller, gpointer data)
{
  g_debug ("palette ready");   /* for the tests: it takes keys now */
}

void
flick_palette_show (FlickWindow *window)
{
  if (g_object_get_data (G_OBJECT (window), "flick-palette") != NULL)
    return;

  Palette *self = g_new0 (Palette, 1);
  GtkWidget *view = adw_toolbar_view_new ();
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  GtkWidget *entry = gtk_text_new ();
  GtkWidget *bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *none = gtk_label_new (_("No Results"));
  GtkEventController *keys = gtk_event_controller_key_new ();

  g_set_weak_pointer (&self->window, window);
  self->dialog = adw_dialog_new ();
  self->entry = GTK_EDITABLE (entry);
  self->list = GTK_LIST_BOX (gtk_list_box_new ());
  g_object_set_data (G_OBJECT (window), "flick-palette", self->dialog);

  gtk_text_set_placeholder_text (GTK_TEXT (entry), _("Search Commands and Terminals"));
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_key), self);
  gtk_widget_add_controller (entry, keys);
  g_signal_connect (entry, "changed", G_CALLBACK (on_changed), self);
  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_ready), NULL);
  gtk_widget_add_controller (entry, focus);
  g_signal_connect (entry, "activate", G_CALLBACK (on_activate), self);
  gtk_widget_add_css_class (bar, "palette-search");
  gtk_box_append (GTK_BOX (bar), gtk_image_new_from_icon_name ("system-search-symbolic"));
  gtk_box_append (GTK_BOX (bar), entry);

  gtk_widget_add_css_class (GTK_WIDGET (self->list), "navigation-sidebar");
  gtk_widget_add_css_class (none, "dim-label");
  gtk_widget_set_margin_top (none, 24);
  gtk_widget_set_margin_bottom (none, 24);
  gtk_list_box_set_placeholder (self->list, none);
  fill (self);
  gtk_list_box_set_sort_func (self->list, compare, NULL, NULL);
  gtk_list_box_set_filter_func (self->list, shown, NULL, NULL);
  g_signal_connect (self->list, "row-activated", G_CALLBACK (on_row_activated), self);

  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), GTK_WIDGET (self->list));
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), bar);
  adw_toolbar_view_set_top_bar_style (ADW_TOOLBAR_VIEW (view), ADW_TOOLBAR_RAISED_BORDER);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), scrolled);

  adw_dialog_set_title (self->dialog, _("Command Palette"));
  adw_dialog_set_content_width (self->dialog, 560);
  adw_dialog_set_content_height (self->dialog, 420);
  adw_dialog_set_child (self->dialog, view);
  adw_dialog_set_focus (self->dialog, entry);
  g_signal_connect (self->dialog, "closed", G_CALLBACK (on_closed), self);

  /* The window's shortcuts would act behind the palette (Ctrl+Shift+V would
   * paste into the terminal); its own closes it again. */
  g_autofree char *accel = flick_shortcuts_get_first_accel ("win.command-palette");
  GtkShortcutTrigger *trigger = accel != NULL ? gtk_shortcut_trigger_parse_string (accel) : NULL;
  if (trigger != NULL)
    {
      GtkEventController *toggle = gtk_shortcut_controller_new ();
      gtk_event_controller_set_propagation_phase (toggle, GTK_PHASE_CAPTURE);
      gtk_shortcut_controller_add_shortcut (GTK_SHORTCUT_CONTROLLER (toggle),
                                            gtk_shortcut_new (trigger, gtk_callback_action_new (on_toggle, NULL, NULL)));
      gtk_widget_add_controller (GTK_WIDGET (self->dialog), toggle);
    }
  flick_shortcuts_set_paused (TRUE);
  adw_dialog_present (self->dialog, GTK_WIDGET (window));
  select_row (self, 0);
}
