/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <string.h>

#include <glib/gi18n.h>

#include "flick-link.h"
#include "flick-pane.h"
#include "flick-pane-menu.h"
#include "flick-shortcuts.h"
#include "flick-window.h"

typedef struct
{
  GtkWidget *pane;
  GtkGhosttyTerminal *terminal;
  GSimpleActionGroup *actions;   /* "pane": open-link, copy-link */
  char *menu_link;               /* under the menu while it is open */
  gboolean menu_link_is_file;
  gboolean hidden;               /* the link last found is behind other text (OSC 8) */
  /* The file name last looked up. In a Flatpak finding its folder asks the
   * host, too slow for every movement of the pointer. */
  char *seen_text, *seen_file;
  gsize seen_skipped, seen_used;
  gint64 seen_at;
  double hover_y;
  guint hover_before, hover_start, hover_rows, hover_end;   /* its place, see Place */
  gboolean hovering;
} Menu;

static void
menu_free (gpointer data)
{
  Menu *menu = data;
  g_clear_object (&menu->actions);
  g_free (menu->menu_link);
  g_free (menu->seen_text);
  g_free (menu->seen_file);
  g_free (menu);
}

/* Links. */

/* The cell column a byte offset of @line starts at (wide characters take
 * two cells). */
static guint
column_of (const char *line, gssize offset)
{
  guint column = 0;
  for (const char *p = line; *p != '\0' && p - line < offset; p = g_utf8_next_char (p))
    column += g_unichar_iswide (g_utf8_get_char (p)) ? 2 : 1;
  return column;
}

/* The file @text names, if it is there and on this machine. */
static const char *
find_file (Menu *menu, const char *text)
{
  FlickPane *pane = FLICK_PANE (menu->pane);
  gint64 now = g_get_monotonic_time ();
  g_autofree char *directory = NULL;

  if (g_strcmp0 (text, menu->seen_text) == 0 && now - menu->seen_at < G_USEC_PER_SEC)
    return menu->seen_file;
  g_free (menu->seen_text);
  g_free (menu->seen_file);
  menu->seen_text = g_strdup (text);
  directory = flick_pane_get_directory (pane);
  menu->seen_file = flick_link_find_file (text, directory, &menu->seen_skipped, &menu->seen_used);
  if (menu->seen_file != NULL && flick_pane_is_elsewhere (pane))
    g_clear_pointer (&menu->seen_file, g_free);
  menu->seen_at = g_get_monotonic_time ();
  return menu->seen_file;
}

/* A program's address as a link: itself, or for a file here its path. NULL
 * if it is none we would open. */
static char *
as_link (Menu *menu, const char *uri, gboolean *is_file)
{
  g_autofree char *path = NULL;
  const char *file;

  switch (flick_link_judge (uri, &path))
    {
    case FLICK_LINK_OPEN:
    case FLICK_LINK_ASK:
      return g_strdup (uri);
    case FLICK_LINK_FILE:
      file = find_file (menu, path);
      *is_file = TRUE;
      return file != NULL && menu->seen_skipped == 0 && menu->seen_used == strlen (path) ? g_strdup (file) : NULL;
    case FLICK_LINK_REFUSE:
    default:
      return NULL;
    }
}

/* Where a link is on the screen: from @start in its first row to before
 * @end in its last, and how many rows the pointer is below the first. */
typedef struct
{
  guint before, start, rows, end;
} Place;

/* What was printed on the line under (x, y), which may take several rows,
 * and where each row begins in it. */
typedef struct
{
  GString *text;
  GArray *rows;      /* gsize */
  gsize pointer;     /* the byte under the pointer, or G_MAXSIZE */
  guint row;         /* its row */
} Line;

/* As far from the pointer as links are looked for: it is done at each of
 * its movements. */
#define FAR_BYTES 1500

static void
line_clear (Line *line)
{
  g_string_free (line->text, TRUE);
  g_array_unref (line->rows);
}

static void
line_init (Line *line, Menu *menu, double x, double y)
{
  guint row = 0, column = 0;
  g_autofree char *text = gtk_ghostty_terminal_get_wrapped_line_at (menu->terminal, x, y, &row, &column);
  g_auto (GStrv) parts = g_strsplit (text, "\n", -1);
  guint n = g_strv_length (parts), first = row, last = row;

  for (gsize far = 0; first > 0 && (far += strlen (parts[first - 1])) < FAR_BYTES;)
    first--;
  for (gsize far = 0; last + 1 < n && (far += strlen (parts[last + 1])) < FAR_BYTES;)
    last++;
  line->text = g_string_new (NULL);
  line->rows = g_array_new (FALSE, FALSE, sizeof (gsize));
  line->pointer = G_MAXSIZE;
  line->row = row - first;
  for (guint i = first; i <= last && i < n; i++)
    {
      gsize start = line->text->len;
      guint width = 0;

      g_array_append_val (line->rows, start);
      for (const char *p = parts[i]; *p != '\0'; p = g_utf8_next_char (p))
        {
          guint next = width + (g_unichar_iswide (g_utf8_get_char (p)) ? 2 : 1);
          if (i == row && column >= width && column < next)
            line->pointer = start + (gsize) (p - parts[i]);
          width = next;
        }
      g_string_append (line->text, parts[i]);
    }
}

static Place
line_place (Line *line, gsize from, gsize to)
{
  Place place = { 0 };
  guint first = 0, last = 0;
#define ROW(i) g_array_index (line->rows, gsize, i)

  for (guint i = 0; i < line->rows->len; i++)
    {
      if (ROW (i) <= from)
        first = i;
      if (ROW (i) < to)
        last = i;
    }
  place.before = line->row - first;
  place.rows = last - first + 1;
  place.start = column_of (line->text->str + ROW (first), (gssize) (from - ROW (first)));
  place.end = column_of (line->text->str + ROW (last), (gssize) (to - ROW (last)));
#undef ROW
  return place;
}

/* The URL under the pointer, or the file: its path in full. */
static char *
plain_link (Menu *menu, Line *line, Place *place, gboolean *is_file)
{
  gsize from, to;
  FlickLinkKind kind;

  if (line->pointer == G_MAXSIZE)
    return NULL;
  for (gsize at = 0; (kind = flick_link_find (line->text->str, at, &from, &to)) != FLICK_LINK_NONE;
       at = MAX (to, from + 1))
    {
      g_autofree char *text = NULL;
      const char *file;

      if (line->pointer < from)
        return NULL;
      if (line->pointer >= to)
        continue;
      text = g_strndup (line->text->str + from, to - from);
      *is_file = kind == FLICK_LINK_PATH;
      if (!*is_file)
        {
          *place = line_place (line, from, to);
          return as_link (menu, text, is_file);
        }
      file = find_file (menu, text);
      if (file == NULL)
        return NULL;
      from += menu->seen_skipped;
      to = from + menu->seen_used;
      *place = line_place (line, from, to);
      return line->pointer >= from && line->pointer < to ? g_strdup (file) : NULL;
    }
  return NULL;
}

/* The link under (x, y), OSC 8 or plain, and where it is. A file in plain
 * text is its path, not a URI. */
static char *
link_at (Menu *menu, double x, double y, Place *place, gboolean *is_file)
{
  g_autofree char *uri = gtk_ghostty_terminal_hyperlink_at (menu->terminal, x, y);
  Line line;
  char *link;

  *is_file = FALSE;
  *place = (Place) { 0 };
  menu->hidden = uri != NULL;
  if (uri != NULL)
    {
      place->rows = 1;
      if (!gtk_ghostty_terminal_hyperlink_extent_at (menu->terminal, x, y, &place->start, &place->end))
        place->start = place->end = 0;
      return as_link (menu, uri, is_file);
    }
  line_init (&line, menu, x, y);
  link = plain_link (menu, &line, place, is_file);
  line_clear (&line);
  return link;
}

static void
launch_uri (GtkWidget *pane, const char *uri)
{
  g_autoptr (GtkUriLauncher) launcher = gtk_uri_launcher_new (uri);
  GtkRoot *root = gtk_widget_get_root (pane);

  gtk_uri_launcher_launch (launcher, GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL, NULL, NULL, NULL);
  g_debug ("link opened: %s", uri);
}

typedef struct
{
  GtkWidget *pane;   /* weak */
  char *uri;
} Question;

static void
on_link_response (GObject *source, GAsyncResult *result, gpointer data)
{
  Question *question = data;
  const char *response = adw_alert_dialog_choose_finish (ADW_ALERT_DIALOG (source), result);

  g_debug ("link: %s", response);
  if (question->pane != NULL && g_str_equal (response, "open"))
    launch_uri (question->pane, question->uri);
  g_clear_weak_pointer (&question->pane);
  g_free (question->uri);
  g_free (question);
}

static void
on_question_ready (GtkEventControllerFocus *controller, gpointer data)
{
  g_debug ("link: question ready");   /* for the tests: it takes keys now */
}

/* An address no browser or mail program takes: some app would, and do with
 * it whatever it does. */
static void
open_uri (Menu *menu, const char *uri)
{
  g_autofree char *path = NULL, *shown = flick_text_shown (uri, 300);
  FlickLinkVerdict verdict = flick_link_judge (uri, &path);

  if (verdict == FLICK_LINK_OPEN)
    launch_uri (menu->pane, uri);
  if (verdict != FLICK_LINK_ASK)
    return;

  AdwDialog *dialog = adw_alert_dialog_new (_("Open This Link?"), _("Another app would open it."));
  GtkWidget *label = gtk_label_new (shown);
  Question *question = g_new0 (Question, 1);

  gtk_label_set_wrap (GTK_LABEL (label), TRUE);
  gtk_label_set_wrap_mode (GTK_LABEL (label), PANGO_WRAP_CHAR);
  gtk_label_set_max_width_chars (GTK_LABEL (label), 40);
  adw_alert_dialog_set_extra_child (ADW_ALERT_DIALOG (dialog), label);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "cancel", _("_Cancel"), "open", _("_Open"), NULL);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "cancel");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");
  g_set_weak_pointer (&question->pane, menu->pane);
  question->uri = g_strdup (uri);
  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_question_ready), NULL);
  gtk_widget_add_controller (GTK_WIDGET (dialog), focus);
  g_debug ("link: asking");
  adw_alert_dialog_choose (ADW_ALERT_DIALOG (dialog), menu->pane, NULL, on_link_response, question);
}

/* Any program can print a file's name, so what could run is shown in its
 * folder instead of started. */
static void
open_file (Menu *menu, const char *path)
{
  g_autoptr (GFile) file = g_file_new_for_path (path);
  g_autoptr (GtkFileLauncher) launcher = gtk_file_launcher_new (file);
  GtkRoot *root = gtk_widget_get_root (menu->pane);
  GtkWindow *window = GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL;
  gboolean runs = flick_link_can_run (path);

  if (runs)
    gtk_file_launcher_open_containing_folder (launcher, window, NULL, NULL, NULL);
  else
    gtk_file_launcher_launch (launcher, window, NULL, NULL, NULL);
  g_debug ("%s: %s", runs ? "file shown" : "file opened", path);
}

static void
stop_hover (Menu *menu)
{
  if (!menu->hovering)
    return;
  menu->hovering = FALSE;
  gtk_ghostty_terminal_clear_hovered_link (menu->terminal);
  gtk_widget_set_tooltip_text (GTK_WIDGET (menu->terminal), NULL);
  /* The program's own pointer, the text one unless it chose another. */
  gtk_widget_set_cursor_from_name (GTK_WIDGET (menu->terminal),
                                   gtk_ghostty_terminal_get_pointer_shape (menu->terminal));
}

static void
on_motion (GtkEventControllerMotion *motion, double x, double y, Menu *menu)
{
  Place place;
  gboolean is_file;
  g_autofree char *uri = link_at (menu, x, y, &place, &is_file);

  if (uri == NULL || place.rows == 0 || (place.rows == 1 && place.end <= place.start))
    {
      stop_hover (menu);
      return;
    }
  if (menu->hovering && menu->hover_before == place.before && menu->hover_start == place.start
      && menu->hover_rows == place.rows && menu->hover_end == place.end && (int) (menu->hover_y / 4) == (int) (y / 4))
    return;
  menu->hovering = TRUE;
  menu->hover_y = y;
  menu->hover_before = place.before;
  menu->hover_start = place.start;
  menu->hover_rows = place.rows;
  menu->hover_end = place.end;
  gtk_ghostty_terminal_set_hovered_link_rows (menu->terminal, y, place.before, place.start, place.rows, place.end);
  if (menu->hidden)
    {
      /* The text can say anything: this is where it leads. */
      g_autofree char *shown = flick_text_shown (uri, 300);
      gtk_widget_set_tooltip_text (GTK_WIDGET (menu->terminal), shown);
      g_debug ("link leads to: %s", shown);
    }
  else
    gtk_widget_set_tooltip_text (GTK_WIDGET (menu->terminal), NULL);
  gtk_widget_set_cursor_from_name (GTK_WIDGET (menu->terminal), "pointer");
}

static void
on_leave (GtkEventControllerMotion *motion, Menu *menu)
{
  stop_hover (menu);
}

/* Ctrl+click (Command on a Mac) opens a link (a plain click selects, as everywhere). */
static void
on_click (GtkGestureClick *click, int n_press, double x, double y, Menu *menu)
{
  GdkModifierType state = gtk_event_controller_get_current_event_state (GTK_EVENT_CONTROLLER (click));
  Place place;
  gboolean is_file;
  g_autofree char *uri = NULL;

  if (!(state & FLICK_PRIMARY_MASK) || n_press != 1)
    return;
  uri = link_at (menu, x, y, &place, &is_file);
  if (uri == NULL)
    return;
  gtk_gesture_set_state (GTK_GESTURE (click), GTK_EVENT_SEQUENCE_CLAIMED);
  if (is_file)
    open_file (menu, uri);
  else
    open_uri (menu, uri);
}

/* A double click on a link selects all of it. */
static gboolean
on_select_word (GtkGhosttyTerminal *terminal, double x, double y, Menu *menu)
{
  Place place;
  gboolean is_file;
  g_autofree char *uri = link_at (menu, x, y, &place, &is_file);

  return uri != NULL && gtk_ghostty_terminal_select_rows (terminal, y, place.before, place.start, place.rows, place.end);
}

/* The menu. */

static void
open_link_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  Menu *menu = data;
  if (menu->menu_link != NULL && menu->menu_link_is_file)
    open_file (menu, menu->menu_link);
  else if (menu->menu_link != NULL)
    open_uri (menu, menu->menu_link);
}

static void
copy_link_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  Menu *menu = data;
  if (menu->menu_link != NULL)
    gdk_clipboard_set_text (gtk_widget_get_clipboard (menu->pane), menu->menu_link);
}

/* An item, with its shortcut as the user has it. */
static void
add (GMenu *section, const char *label, const char *action)
{
  g_autoptr (GMenuItem) item = g_menu_item_new (label, action);
  g_autofree char *accel = flick_shortcuts_get_first_accel (action);

  if (accel != NULL)
    g_menu_item_set_attribute (item, "accel", "s", accel);
  g_menu_append_item (section, item);
}

/* A plugin's items, in a section of ours. */
static void
add_all (GMenu *section, GMenu *plugins)
{
  int n = plugins != NULL ? g_menu_model_get_n_items (G_MENU_MODEL (plugins)) : 0;

  for (int i = 0; i < n; i++)
    {
      g_autofree char *label = NULL, *action = NULL;
      if (g_menu_model_get_item_attribute (G_MENU_MODEL (plugins), i, G_MENU_ATTRIBUTE_LABEL, "s", &label)
          && g_menu_model_get_item_attribute (G_MENU_MODEL (plugins), i, G_MENU_ATTRIBUTE_ACTION, "s", &action))
        add (section, label, action);
    }
}

/* @splits: what plugins open next to a terminal. */
static GMenuModel *
build_menu (gboolean link, gboolean is_file, GMenu *plugins, GMenu *splits)
{
  GMenu *menu = g_menu_new ();
  g_autoptr (GMenu) links = g_menu_new ();
  g_autoptr (GMenu) clipboard = g_menu_new ();
  g_autoptr (GMenu) find = g_menu_new ();
  g_autoptr (GMenu) layout = g_menu_new ();
  g_autoptr (GMenu) split = g_menu_new ();
  g_autoptr (GMenu) directions = g_menu_new ();
  g_autoptr (GMenu) others = g_menu_new ();
  g_autoptr (GMenu) screen = g_menu_new ();
  g_autoptr (GMenu) more = g_menu_new ();

  if (link)
    {
      add (links, is_file ? _("_Open File") : _("_Open Link"), "pane.open-link");
      add (links, is_file ? _("Copy _Location") : _("Copy _Link"), "pane.copy-link");
      g_menu_append_section (menu, NULL, G_MENU_MODEL (links));
    }
  add (clipboard, _("_Copy"), "win.copy");
  add (clipboard, _("_Paste"), "win.paste");
  add (clipboard, _("Select _All"), "win.select-all");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (clipboard));
  add (find, _("_Find…"), "win.find");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (find));
  add (directions, _("Split _Left"), "win.split-left");
  add (directions, _("Split _Right"), "win.split-right");
  add (directions, _("Split _Up"), "win.split-up");
  add (directions, _("Split _Down"), "win.split-down");
  add_all (others, splits);
  g_menu_append_section (split, NULL, G_MENU_MODEL (directions));
  g_menu_append_section (split, NULL, G_MENU_MODEL (others));
  g_menu_append_submenu (layout, _("_Split"), G_MENU_MODEL (split));
  add (layout, _("_Maximize Terminal"), "win.zoom-pane");
  add (layout, _("Close _Terminal"), "win.close-pane");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (layout));
  add (screen, _("C_lear"), "win.clear");
  add (screen, _("R_eset"), "win.reset");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (screen));
  if (plugins != NULL)
    g_menu_append_section (menu, NULL, G_MENU_MODEL (plugins));
  add (more, _("New _Tab"), "win.new-tab");
  add (more, _("New _Window"), "app.new-window");
  add (more, _("Pr_eferences"), "app.preferences");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (more));
  return G_MENU_MODEL (menu);
}

/* Built as it opens: the link under the click, and the shortcuts as they
 * are now. */
static void
on_setup_context_menu (GtkGhosttyTerminal *terminal, double x, double y, Menu *menu)
{
  Place place;
  g_autoptr (GMenuModel) model = NULL;
  GtkRoot *root = gtk_widget_get_root (menu->pane);

  g_free (menu->menu_link);
  menu->menu_link = link_at (menu, x, y, &place, &menu->menu_link_is_file);
  FlickWindow *window = FLICK_IS_WINDOW (root) ? FLICK_WINDOW (root) : NULL;
  model = build_menu (menu->menu_link != NULL, menu->menu_link_is_file,
                      window != NULL ? flick_window_get_plugin_menu (window, FLICKTERM_MENU_TERMINAL) : NULL,
                      window != NULL ? flick_window_get_plugin_menu (window, FLICKTERM_MENU_SPLIT) : NULL);
  gtk_ghostty_terminal_set_context_menu_model (terminal, model);
  g_debug ("context menu at %.0f,%.0f%s%s", x, y, menu->menu_link != NULL ? ", link " : "",
           menu->menu_link != NULL ? menu->menu_link : "");
}

void
flick_pane_menu_attach (GtkWidget *pane, GtkGhosttyTerminal *terminal)
{
  static const GActionEntry entries[] = {
    { .name = "open-link", .activate = open_link_activated },
    { .name = "copy-link", .activate = copy_link_activated },
  };
  Menu *menu = g_new0 (Menu, 1);
  g_autoptr (GMenuModel) placeholder = build_menu (FALSE, FALSE, NULL, NULL);
  GtkEventController *motion;
  GtkGesture *click;

  menu->pane = pane;
  menu->terminal = terminal;
  menu->actions = g_simple_action_group_new ();
  g_action_map_add_action_entries (G_ACTION_MAP (menu->actions), entries, G_N_ELEMENTS (entries), menu);
  gtk_widget_insert_action_group (pane, "pane", G_ACTION_GROUP (menu->actions));
  g_object_set_data_full (G_OBJECT (terminal), "flick-menu", menu, menu_free);

  gtk_ghostty_terminal_set_context_menu_model (terminal, placeholder);
  g_signal_connect (terminal, "setup-context-menu", G_CALLBACK (on_setup_context_menu), menu);
  g_signal_connect (terminal, "select-word", G_CALLBACK (on_select_word), menu);

  motion = gtk_event_controller_motion_new ();
  g_signal_connect (motion, "motion", G_CALLBACK (on_motion), menu);
  g_signal_connect (motion, "leave", G_CALLBACK (on_leave), menu);
  gtk_widget_add_controller (GTK_WIDGET (terminal), motion);

  /* Before the terminal's own click handling, which would start a selection. */
  click = gtk_gesture_click_new ();
  gtk_gesture_single_set_button (GTK_GESTURE_SINGLE (click), GDK_BUTTON_PRIMARY);
  gtk_event_controller_set_propagation_phase (GTK_EVENT_CONTROLLER (click), GTK_PHASE_CAPTURE);
  g_signal_connect (click, "pressed", G_CALLBACK (on_click), menu);
  gtk_widget_add_controller (GTK_WIDGET (terminal), GTK_EVENT_CONTROLLER (click));
}
