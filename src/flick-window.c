/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <string.h>

#include <glib/gi18n.h>

#include "flick-link.h"
#include "flick-host.h"
#include "flick-theme-preview.h"
#include "flick-plugin-host.h"
#include "flick-plugins.h"
#include "flick-shortcuts.h"
#include "flick-tab.h"
#include "flick-palette.h"
#include "flick-window.h"
#include "flickterm-plugin.h"

struct _FlickWindow
{
  AdwApplicationWindow parent_instance;

  AdwTabView *view;
  GtkWidget *focus_not_in, *focus_target;   /* weak: flick_window_keep_focus() */
  guint focus_id;
  AdwToolbarView *toolbar;
  AdwBanner *banner;           /* above the terminals and the panels, when there is something to say */
  AdwTabBar *tab_bar;
  GtkWidget *program_header, *program_bar;
  gboolean program_options;
  GtkWidget *start_buttons, *header_buttons, *plugin_bars;   /* the buttons after New Tab, and before the menu */
  GMenu *header_menu;          /* which of the header buttons show */

  /* Panels (plugins): left, right, bottom. Each a stack with a switcher,
   * shown with a toggle in the header bar once it has a panel. */
  struct {
    GtkWidget *box;
    GtkStack *stack;
    GtkWidget *switcher;
    GtkWidget *toggle;
  } panels[3];
  GMenu *plugin_menus[FLICKTERM_MENU_SPLIT + 1];           /* FlicktermMenu */
  GtkEventController *shortcuts;    /* the window's own */
  AdwOverlaySplitView *left_split, *right_split;
  GtkPaned *bottom_split;
  AdwHeaderBar *header;
  GtkWidget *restore_button;   /* "Leave Fullscreen", in full screen only */
  GBinding *title_binding;     /* window title <- selected page title */
  char **env;                  /* for every terminal opened here */
  char *cwd;                   /* where terminals start without a neighbour */
  gboolean close_confirmed;    /* the user agreed to stop running programs */
  AdwTabPage *menu_page;       /* the tab whose context menu is open (weak) */

  /* Full screen, as Ptyxis does it: the bars hide, and come back while the
   * pointer is at the top edge, for a moment after entering full screen or
   * switching tabs, or while something in them has focus. */
  gint64 created;              /* for FLICKTERM_STARTUP_TIME */
  gboolean fullscreen;
  gboolean dropdown;           /* flick_window_set_dropdown() */
  guint save_size_id;          /* the size, remembered once a resize settles */
  GtkWidget *overlay_content;  /* the dropdown's overlay mode: what takes clicks */
  GtkWidget *slider;           /* around the content, where it can slide */
  double slide_part;           /* how much of it shows, 0 to 1 */
  double pointer_y;
  guint forced_reveal_id;      /* bars shown for a moment */
};

#define FORCED_REVEAL_MS 1500
#define REVEAL_DISTANCE_PX 5

G_DEFINE_FINAL_TYPE (FlickWindow, flick_window, ADW_TYPE_APPLICATION_WINDOW)

#define ZOOM_STEP 1.1

enum { SIGNAL_ACTIVE_PANE, SIGNAL_PANES, N_SIGNALS };
static guint signals[N_SIGNALS];

/* The terminals' tab on @page, or NULL: a plugin's widget can be a tab. */
static FlickTab *
tab_of (AdwTabPage *page)
{
  GtkWidget *child = page != NULL ? adw_tab_page_get_child (page) : NULL;
  return FLICK_IS_TAB (child) ? FLICK_TAB (child) : NULL;
}

static FlickTab *
selected_tab (FlickWindow *self)
{
  return tab_of (adw_tab_view_get_selected_page (self->view));
}

static FlickPane *
active_pane (FlickWindow *self)
{
  FlickTab *tab = selected_tab (self);
  return tab != NULL ? flick_tab_get_active (tab) : NULL;
}

static GtkGhosttyTerminal *
active_terminal (FlickWindow *self)
{
  FlickPane *pane = active_pane (self);
  return pane != NULL ? flick_pane_get_terminal (pane) : NULL;
}

/* Where a new terminal opened from this window starts: next to the active
 * one, in its directory. */
static char *
new_terminal_directory (FlickWindow *self)
{
  FlickPane *pane = active_pane (self);
  char *dir = pane != NULL ? flick_pane_get_directory (pane) : NULL;
  return dir != NULL ? dir : g_strdup (self->cwd);
}

/* Close confirmation. */

typedef void (*ConfirmedFunc) (FlickWindow *self, gboolean confirmed, gpointer data);

typedef struct {
  FlickWindow *window;
  GtkCheckButton *dont_ask;
  ConfirmedFunc func;
  gpointer data;
  GDestroyNotify destroy;
} Confirm;

static void
confirm_free (Confirm *confirm)
{
  if (confirm->destroy != NULL)
    confirm->destroy (confirm->data);
  g_object_unref (confirm->window);
  g_free (confirm);
}

static void
on_confirm_response (GObject *source, GAsyncResult *result, gpointer user_data)
{
  Confirm *confirm = user_data;
  const char *response = adw_alert_dialog_choose_finish (ADW_ALERT_DIALOG (source), result);
  gboolean confirmed = g_str_equal (response, "close");
  GSettings *settings = flick_application_get_settings (
    FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (confirm->window))));

  if (confirmed && settings != NULL && confirm->dont_ask != NULL
      && gtk_check_button_get_active (confirm->dont_ask))
    g_settings_set_boolean (settings, "confirm-close-running", FALSE);
  confirm->func (confirm->window, confirmed, confirm->data);
  confirm_free (confirm);
}

/* The plugins' widgets on @page: the page itself, or guests among the
 * terminals. (transfer container) */
static GList *
page_widgets (AdwTabPage *page)
{
  FlickTab *tab = tab_of (page);
  GList *widgets = tab != NULL ? flick_tab_get_guests (tab) : NULL;

  if (tab == NULL)
    return g_list_prepend (NULL, adw_tab_page_get_child (page));
  for (GList *l = widgets; l != NULL; l = l->next)
    l->data = flick_guest_get_widget (l->data);
  return widgets;
}

/* Ask before closing @panes if programs run in any of them, or @widgets if
 * a plugin is at work there (and the user has not turned that off); @func gets the answer, at once if there is
 * nothing to ask. */
static void
confirm_close (FlickWindow   *self,
               GList         *panes,
               GList         *widgets,
               const char    *title,
               const char    *where,
               ConfirmedFunc  func,
               gpointer       data,
               GDestroyNotify destroy)
{
  GtkApplication *app = gtk_window_get_application (GTK_WINDOW (self));
  GSettings *settings = app != NULL ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
  g_autofree char *program = NULL;
  const char *work = NULL;   /* a plugin's words for what it is doing */
  guint busy = 0;

  if (settings == NULL || g_settings_get_boolean (settings, "confirm-close-running"))
    {
      for (GList *l = panes; l != NULL; l = l->next)
        {
          g_autofree char *name = NULL;
          if (flick_pane_is_busy (l->data, &name))
            {
              if (busy++ == 0)
                program = g_steal_pointer (&name);
            }
        }
      for (GList *l = widgets; l != NULL && work == NULL; l = l->next)
        work = flick_plugin_host_get_busy (l->data);
    }

  /* Without the application the window is closing already, and a plugin's
   * tabs go with it (flick_plugin_host_end). */
  if (app == NULL || (busy == 0 && work == NULL))
    {
      func (self, TRUE, data);
      if (destroy != NULL)
        destroy (data);
      return;
    }

  g_autofree char *body = NULL;
  if (busy == 0)
    body = g_strdup (work);
  else if (busy > 1)
    /* Translators: %u is a count of programs (2 or more), %s "this tab" or similar */
    body = g_strdup_printf (_("%u programs are still running in %s. Closing will stop them."), busy, where);
  else if (program != NULL)
    /* Translators: the first %s is a program name, the second "this tab" or similar */
    body = g_strdup_printf (_("“%s” is still running in %s. Closing will stop it."), program, where);
  else
    body = g_strdup_printf (_("A program is still running in %s. Closing will stop it."), where);
  if (busy > 0 && work != NULL)
    {
      g_autofree char *programs = g_steal_pointer (&body);
      body = g_strconcat (programs, "\n\n", work, NULL);
    }

  g_debug ("close: asking");
  AdwDialog *dialog = adw_alert_dialog_new (title, body);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog),
                                  "cancel", _("_Cancel"),
                                  "close", _("C_lose"),
                                  NULL);
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "close", ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "cancel");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");

  Confirm *confirm = g_new0 (Confirm, 1);
  confirm->window = g_object_ref (self);
  confirm->func = func;
  confirm->data = data;
  confirm->destroy = destroy;
  if (settings != NULL)
    {
      confirm->dont_ask = GTK_CHECK_BUTTON (gtk_check_button_new_with_mnemonic (_("_Do not ask again")));
      gtk_widget_set_halign (GTK_WIDGET (confirm->dont_ask), GTK_ALIGN_CENTER);
      adw_alert_dialog_set_extra_child (ADW_ALERT_DIALOG (dialog), GTK_WIDGET (confirm->dont_ask));
    }
  adw_alert_dialog_choose (ADW_ALERT_DIALOG (dialog), GTK_WIDGET (self), NULL, on_confirm_response, confirm);
}

/* Closing a pane. */

static void
close_pane_confirmed (FlickWindow *self, gboolean confirmed, gpointer data)
{
  FlickPane *pane = data;
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (pane), FLICK_TYPE_TAB);

  if (confirmed && tab != NULL)
    flick_tab_remove_pane (FLICK_TAB (tab), pane);
}

static void
close_guest_confirmed (FlickWindow *self, gboolean confirmed, gpointer data)
{
  FlickGuest *guest = data;
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (guest), FLICK_TYPE_TAB);

  if (!confirmed || tab == NULL)
    return;
  g_autoptr (GtkWidget) widget = g_object_ref (flick_guest_get_widget (guest));
  flick_tab_remove_guest (FLICK_TAB (tab), guest);
  flick_plugins_tab_closed (widget);
}

/* Closing a tab: AdwTabView asks, we answer with close_page_finish(). */

static void
close_page_confirmed (FlickWindow *self, gboolean confirmed, gpointer data)
{
  GList *widgets = confirmed ? page_widgets (data) : NULL;

  for (GList *l = widgets; l != NULL; l = l->next)
    g_object_ref (l->data);
  adw_tab_view_close_page_finish (self->view, ADW_TAB_PAGE (data), confirmed);
  for (GList *l = widgets; l != NULL; l = l->next)
    flick_plugins_tab_closed (l->data);
  g_list_free_full (widgets, g_object_unref);
}

static gboolean
on_close_page (AdwTabView *view, AdwTabPage *page, FlickWindow *self)
{
  g_autoptr (GList) panes = tab_of (page) != NULL ? flick_tab_get_panes (tab_of (page)) : NULL;
  g_autoptr (GList) widgets = page_widgets (page);

  confirm_close (self, panes, widgets, _("Close Tab?"), _("this tab"),
                 close_page_confirmed, g_object_ref (page), g_object_unref);
  return GDK_EVENT_STOP;
}

static void
on_tab_empty (FlickTab *tab, FlickWindow *self)
{
  AdwTabPage *page = adw_tab_view_get_page (self->view, GTK_WIDGET (tab));
  g_autoptr (GList) guests = flick_tab_get_guests (tab);

  if (page == NULL)
    return;
  /* Plugins' widgets stay open, with what they are doing, as tabs. */
  for (GList *l = guests; l != NULL; l = l->next)
    {
      g_autoptr (FlickGuest) guest = g_object_ref (l->data);
      gboolean selected = adw_tab_view_get_selected_page (self->view) == page;

      flick_tab_remove_guest (tab, guest);
      g_autoptr (GtkWidget) widget = flick_guest_take_widget (guest);
      AdwTabPage *own = adw_tab_view_add_page (self->view, widget, page);
      adw_tab_page_set_title (own, flick_guest_get_title (guest));
      if (selected)
        adw_tab_view_set_selected_page (self->view, own);
      g_debug ("plugin split became a tab");
    }
  adw_tab_view_close_page (self->view, page);
}

static void
on_n_pages (AdwTabView *view, GParamSpec *pspec, FlickWindow *self)
{
  if (adw_tab_view_get_n_pages (view) != 0)
    return;
  /* The view is not done yet: more of its signals follow, with this window. */
  g_idle_add_once (g_object_unref, g_object_ref (self));
  gtk_window_destroy (GTK_WINDOW (self));
}

/* Closing the window. */

static void
close_window_confirmed (FlickWindow *self, gboolean confirmed, gpointer data)
{
  if (!confirmed)
    return;
  self->close_confirmed = TRUE;
  gtk_window_close (GTK_WINDOW (self));
}

static gboolean
flick_window_close_request (GtkWindow *window)
{
  FlickWindow *self = FLICK_WINDOW (window);

  if (!self->close_confirmed)
    {
      GList *panes = flick_window_get_panes (self);
      GList *widgets = NULL;
      for (int i = 0; i < adw_tab_view_get_n_pages (self->view); i++)
        widgets = g_list_concat (widgets, page_widgets (adw_tab_view_get_nth_page (self->view, i)));
      /* The answer may come at once (nothing running): then close below. */
      confirm_close (self, panes, widgets, _("Close Window?"), _("this window"),
                     close_window_confirmed, NULL, NULL);
      g_list_free (panes);
      g_list_free (widgets);
      if (!self->close_confirmed)
        return GDK_EVENT_STOP;
    }
  /* The last window, closing: what the next start restores. */
  flick_application_window_closing (FLICK_APPLICATION (gtk_window_get_application (window)), self);
  return GTK_WINDOW_CLASS (flick_window_parent_class)->close_request (window);
}

/* Full screen. */

static void
show_bars (FlickWindow *self, gboolean top, gboolean bottom)
{
  g_debug ("full screen: bars %s (pointer y %.0f, forced %s)", top ? "shown" : bottom ? "shown below" : "hidden",
           self->pointer_y, self->forced_reveal_id != 0 ? "yes" : "no");
  adw_toolbar_view_set_reveal_bottom_bars (self->toolbar, bottom);
  adw_toolbar_view_set_reveal_top_bars (self->toolbar, top);
}

static gboolean
focus_in_bars (FlickWindow *self)
{
  GtkWidget *focus = gtk_root_get_focus (GTK_ROOT (self));
  return focus != NULL && gtk_widget_get_ancestor (focus, ADW_TYPE_TAB_VIEW) == NULL
         && gtk_widget_is_ancestor (focus, GTK_WIDGET (self->toolbar));
}

/* The bottom edge brings the bar in, and all of the bar keeps it there. */
static gboolean
pointer_at_bottom (FlickWindow *self)
{
  int height = gtk_widget_get_height (GTK_WIDGET (self));
  int reach = REVEAL_DISTANCE_PX;

  if (self->program_bar == NULL)
    return FALSE;
  if (adw_toolbar_view_get_reveal_bottom_bars (self->toolbar))
    reach = MAX (reach, gtk_widget_get_height (self->program_bar));
  return self->pointer_y >= height - reach && self->pointer_y < G_MAXDOUBLE;   /* that is: unknown */
}

static void
update_bars (FlickWindow *self)
{
  double top = MAX (adw_toolbar_view_get_top_bar_height (self->toolbar), REVEAL_DISTANCE_PX);

  if (!self->fullscreen)
    return;
  gboolean at_bottom = pointer_at_bottom (self);
  if (self->forced_reveal_id != 0)
    {
      if (self->pointer_y > top && !at_bottom)
        return;
      g_clear_handle_id (&self->forced_reveal_id, g_source_remove);
    }
  gboolean focused = focus_in_bars (self);
  show_bars (self, self->pointer_y <= top || focused, at_bottom || focused);
}

static void
forced_reveal_done (gpointer data)
{
  FlickWindow *self = data;
  self->forced_reveal_id = 0;
  update_bars (self);
}

/* Show the bars for a moment: entering full screen, switching tabs. */
static void
reveal_bars (FlickWindow *self)
{
  if (!self->fullscreen)
    return;
  show_bars (self, TRUE, TRUE);
  self->pointer_y = G_MAXDOUBLE;   /* until the pointer moves again */
  g_clear_handle_id (&self->forced_reveal_id, g_source_remove);
  self->forced_reveal_id = g_timeout_add_once (FORCED_REVEAL_MS, forced_reveal_done, self);
}

static void
on_motion (GtkEventControllerMotion *controller, double x, double y, FlickWindow *self)
{
  self->pointer_y = y;
  update_bars (self);
}

/* Typing into a terminal hides bars that were only shown for a moment.
 * (Typing, not any key: the F11 that entered full screen is not typing.) */
static void
on_tab_typed (FlickTab *tab, FlickWindow *self)
{
  g_debug ("full screen: typed");
  if (self->forced_reveal_id != 0)
    {
      g_clear_handle_id (&self->forced_reveal_id, g_source_remove);
      update_bars (self);
    }
}

static gboolean
forget_focus (gpointer data)
{
  FlickWindow *self = data;
  self->focus_id = 0;
  g_clear_weak_pointer (&self->focus_not_in);
  g_clear_weak_pointer (&self->focus_target);
  return G_SOURCE_REMOVE;
}

/* GTK leaves the focus on a menu's button once the menu closes (a moment
 * later, so it is watched for that long), and a dialog opened from the menu
 * gives it back there: typing would not reach the terminal. */
void
flick_window_keep_focus (FlickWindow *self,
                          GtkWidget   *button,
                          GtkWidget   *target)
{
  g_set_weak_pointer (&self->focus_not_in, button);
  g_set_weak_pointer (&self->focus_target, target);
  g_clear_handle_id (&self->focus_id, g_source_remove);
  self->focus_id = g_timeout_add (200, forget_focus, self);
  gtk_widget_grab_focus (target);
}

static void
on_menu_shown (GtkPopover *popover, gpointer data)
{
  g_debug ("menu ready");   /* for the tests: it takes keys now */
}

/* A header button's menu has closed: back to the terminal. */
static void
on_menu_closed (GtkPopover *popover, FlickWindow *self)
{
  g_debug ("menu closed");
  AdwTabPage *page = adw_tab_view_get_selected_page (self->view);
  if (page != NULL)
    flick_window_keep_focus (self, gtk_widget_get_parent (GTK_WIDGET (popover)), adw_tab_page_get_child (page));
}

/* The header is all the way in (it slides). */
static gboolean
header_in_place (FlickWindow *self)
{
  graphene_point_t top;
  return gtk_widget_get_mapped (GTK_WIDGET (self->header))
         && gtk_widget_compute_point (GTK_WIDGET (self->header), GTK_WIDGET (self), &GRAPHENE_POINT_INIT (0, 0), &top)
         && top.y >= 0;
}

static gboolean
run_waiting_action (GtkWidget *window, GdkFrameClock *clock, gpointer name)
{
  FlickWindow *self = FLICK_WINDOW (window);

  if (self->fullscreen && !header_in_place (self))
    return G_SOURCE_CONTINUE;
  g_action_group_activate_action (G_ACTION_GROUP (self), name, NULL);
  return G_SOURCE_REMOVE;
}

/* In full screen, a menu opened from a header that is hidden would be off
 * the screen, and close at once: TRUE if @action runs again once the header
 * has come in. */
gboolean
flick_window_run_with_header (FlickWindow *self, const char *action)
{
  if (!self->fullscreen || header_in_place (self))
    return FALSE;
  reveal_bars (self);
  gtk_widget_add_tick_callback (GTK_WIDGET (self), run_waiting_action, g_strdup (action), g_free);
  return TRUE;
}

static void
watch_menu (FlickWindow *self, GtkWidget *button)
{
  GtkPopover *popover = GTK_IS_MENU_BUTTON (button) ? gtk_menu_button_get_popover (GTK_MENU_BUTTON (button)) : NULL;
  if (popover != NULL)
    {
      g_signal_connect (popover, "map", G_CALLBACK (on_menu_shown), NULL);
      g_signal_connect_object (popover, "closed", G_CALLBACK (on_menu_closed), self, 0);
    }
}

static void
show_program_check (GtkToggleButton *row, GParamSpec *pspec, GtkWidget *check)
{
  gtk_widget_set_opacity (check, gtk_toggle_button_get_active (row) ? 1 : 0);
}

/* One row is marked, as in GTK's menus: the arrow keys go on from the pointer. */
static void
on_program_row_focus (GtkEventControllerFocus *focus, GParamSpec *pspec, GtkWidget *row)
{
  if (gtk_event_controller_focus_is_focus (focus))
    gtk_widget_set_state_flags (row, GTK_STATE_FLAG_SELECTED, FALSE);
  else
    gtk_widget_unset_state_flags (row, GTK_STATE_FLAG_SELECTED);
}

/* A menu can show only GTK's shortcuts beside its items, not what a program
 * calls its own (":w"). So where a command has keys, the rows are ours, made
 * to look like the menu's. */
static GtkWidget *
program_menu_row (GtkPopover *popover, GAction *action, const char *name, const char *text, const char *keys,
                  gboolean checks)
{
  gboolean toggle = action != NULL && g_action_get_state_type (action) != NULL;
  GtkWidget *row = toggle ? g_object_new (GTK_TYPE_TOGGLE_BUTTON, "css-name", "modelbutton", NULL)
                          : g_object_new (GTK_TYPE_BUTTON, "css-name", "modelbutton",
                                          "accessible-role", GTK_ACCESSIBLE_ROLE_MENU_ITEM, NULL);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *label = gtk_label_new (text);

  if (checks)
    {
      GtkWidget *check = gtk_image_new_from_icon_name ("object-select-symbolic");
      gtk_widget_set_opacity (check, 0);   /* keeps its place */
      if (toggle)
        g_signal_connect_object (row, "notify::active", G_CALLBACK (show_program_check), check, 0);
      gtk_box_append (GTK_BOX (box), check);
    }
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_hexpand (label, TRUE);
  gtk_box_append (GTK_BOX (box), label);
  if (keys != NULL)
    {
      GtkWidget *hint = gtk_label_new (keys);
      gtk_widget_add_css_class (hint, "dim-label");
      gtk_widget_set_margin_start (hint, 18);
      gtk_box_append (GTK_BOX (box), hint);
    }
  gtk_widget_set_hexpand (box, TRUE);
  gtk_button_set_child (GTK_BUTTON (row), box);
  gtk_actionable_set_action_name (GTK_ACTIONABLE (row), name);
  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "notify::is-focus", G_CALLBACK (on_program_row_focus), row);
  gtk_widget_add_controller (row, focus);
  GtkEventController *motion = gtk_event_controller_motion_new ();
  g_signal_connect_swapped (motion, "enter", G_CALLBACK (gtk_widget_grab_focus), row);
  gtk_widget_add_controller (row, motion);
  g_signal_connect_object (row, "clicked", G_CALLBACK (gtk_popover_popdown), popover, G_CONNECT_SWAPPED);
  return row;
}

static void
fill_program_menu (FlickWindow *self, GtkPopover *popover, GMenuModel *menu)
{
  gboolean checks = FALSE;

  /* First whether any has a check mark, which all then leave room for. */
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < g_menu_model_get_n_items (menu); i++)
      {
        g_autoptr (GMenuModel) section = g_menu_model_get_item_link (menu, i, G_MENU_LINK_SECTION);
        for (int j = 0; section != NULL && j < g_menu_model_get_n_items (section); j++)
          {
            g_autofree char *id = NULL, *text = NULL, *keys = NULL;
            if (!g_menu_model_get_item_attribute (section, j, "custom", "s", &id))
              continue;
            GAction *action = g_action_map_lookup_action (G_ACTION_MAP (self), id + strlen ("win."));
            if (pass == 0)
              {
                checks |= action != NULL && g_action_get_state_type (action) != NULL;
                continue;
              }
            g_menu_model_get_item_attribute (section, j, G_MENU_ATTRIBUTE_LABEL, "s", &text);
            g_menu_model_get_item_attribute (section, j, "flick-keys", "s", &keys);
            gtk_popover_menu_add_child (GTK_POPOVER_MENU (popover),
                                        program_menu_row (popover, action, id, text, keys, checks), id);
          }
      }
}

static GtkWidget *
program_menu_button (FlickWindow *self, const char *title, GMenuModel *menu)
{
  GtkWidget *button = gtk_menu_button_new ();
  gtk_menu_button_set_label (GTK_MENU_BUTTON (button), title);
  gtk_menu_button_set_always_show_arrow (GTK_MENU_BUTTON (button), TRUE);
  gtk_menu_button_set_menu_model (GTK_MENU_BUTTON (button), menu);
  fill_program_menu (self, gtk_menu_button_get_popover (GTK_MENU_BUTTON (button)), menu);
  watch_menu (self, button);
  return button;
}

/* The buttons that can be hidden (main menu > Header Buttons), each known by
 * its id: "theme" or a plugin's module name. */

static GSettings *
window_settings (void)
{
  GApplication *app = g_application_get_default ();
  return FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
}

static const char *
header_button_id (GtkWidget *button)
{
  return g_object_get_data (G_OBJECT (button), "flick-header-button");
}

static char *
header_button_action (const char *id)
{
  return g_strconcat ("header-button.", id, NULL);
}

static gboolean
is_header_box (FlickWindow *self, GtkWidget *widget)
{
  return widget != NULL && (widget == self->start_buttons || widget == self->header_buttons);
}

void
flick_window_set_program_controls (FlickWindow *self, const char *title, GMenuModel *menu, GtkWidget *buttons)
{
  GSettings *settings = window_settings ();
  g_autofree char *where = settings != NULL ? g_settings_get_string (settings, "program-controls") : g_strdup ("header");

  if (self->program_header != NULL)
    {
      adw_header_bar_remove (self->header, self->program_header);
      self->program_header = NULL;
    }
  if (self->program_bar != NULL)
    {
      adw_toolbar_view_remove (self->toolbar, self->program_bar);
      self->program_bar = NULL;
    }
  if (menu == NULL)
    {
      if (self->program_options)
        g_menu_remove (self->plugin_menus[FLICKTERM_MENU_MAIN], 0);
      self->program_options = FALSE;
      return;
    }
  if (settings != NULL && !self->program_options)
    {
      g_autoptr (GMenu) options = g_menu_new ();
      g_menu_append (options, _("Header and Bottom Bar"), "app.program-controls::both");
      g_menu_append (options, _("Bottom Bar"), "app.program-controls::bottom");
      g_menu_append (options, _("Header Menu"), "app.program-controls::header");
      g_menu_append (options, _("Hidden"), "app.program-controls::hidden");
      g_menu_prepend_submenu (self->plugin_menus[FLICKTERM_MENU_MAIN], _("Program Controls"), G_MENU_MODEL (options));
      self->program_options = TRUE;
    }
  if (g_str_equal (where, "both") || g_str_equal (where, "header"))
    {
      self->program_header = program_menu_button (self, title, menu);
      adw_header_bar_pack_end (self->header, self->program_header);
    }
  if (g_str_equal (where, "bottom") ||
      (g_str_equal (where, "both") && gtk_widget_get_first_child (buttons) != NULL))
    {
      GtkWidget *bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
      GtkWidget *scroll = gtk_scrolled_window_new ();
      gtk_widget_add_css_class (bar, "toolbar");
      if (self->program_header == NULL)
        {
          GtkWidget *button = program_menu_button (self, title, menu);
          gtk_menu_button_set_direction (GTK_MENU_BUTTON (button), GTK_ARROW_UP);
          gtk_box_append (GTK_BOX (bar), button);
        }
      gtk_widget_set_hexpand (scroll, TRUE);
      gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
      gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scroll), buttons);
      gtk_box_append (GTK_BOX (bar), scroll);
      adw_toolbar_view_add_bottom_bar (self->toolbar, bar);
      self->program_bar = bar;
    }
}

static void
update_header_box (FlickWindow *self, GtkWidget *box)
{
  GSettings *settings = window_settings ();
  g_auto (GStrv) hidden = settings != NULL ? g_settings_get_strv (settings, "hidden-header-buttons") : NULL;
  gboolean any = FALSE;

  for (GtkWidget *button = gtk_widget_get_first_child (box); button != NULL;
       button = gtk_widget_get_next_sibling (button))
    {
      gboolean chosen = hidden == NULL || !g_strv_contains ((const char * const *) hidden, header_button_id (button));
      /* A hidden one shows while its menu is open: a command can open it. */
      gboolean shown = chosen || (GTK_IS_MENU_BUTTON (button)
                                  && gtk_menu_button_get_active (GTK_MENU_BUTTON (button)));
      g_autofree char *name = header_button_action (header_button_id (button));
      GAction *action = g_action_map_lookup_action (G_ACTION_MAP (self), name);

      gtk_widget_set_visible (button, shown);
      if (action != NULL)
        g_simple_action_set_state (G_SIMPLE_ACTION (action), g_variant_new_boolean (chosen));
      any = any || shown;
    }
  gtk_widget_set_visible (box, any);
}

static void
update_header_buttons (FlickWindow *self)
{
  update_header_box (self, self->start_buttons);
  update_header_box (self, self->header_buttons);
}

/* @button for a moment, if it is hidden: its menu is about to open. */
void
flick_window_show_control (FlickWindow *self, GtkWidget *button, gboolean show)
{
  if (!is_header_box (self, gtk_widget_get_parent (button)))
    return;
  if (!show)
    update_header_buttons (self);
  else
    {
      gtk_widget_set_visible (button, TRUE);
      gtk_widget_set_visible (gtk_widget_get_parent (button), TRUE);
    }
}

/* Into the setting, which every window follows. */
static void
on_header_button_state (GSimpleAction *action, GVariant *state, gpointer data)
{
  GSettings *settings = window_settings ();
  const char *id = g_action_get_name (G_ACTION (action)) + strlen ("header-button.");
  g_auto (GStrv) hidden = g_settings_get_strv (settings, "hidden-header-buttons");
  g_autoptr (GStrvBuilder) builder = g_strv_builder_new ();

  for (guint i = 0; hidden[i] != NULL; i++)
    if (!g_str_equal (hidden[i], id))
      g_strv_builder_add (builder, hidden[i]);
  if (!g_variant_get_boolean (state))
    g_strv_builder_add (builder, id);
  g_auto (GStrv) now = g_strv_builder_end (builder);
  g_settings_set_strv (settings, "hidden-header-buttons", (const char * const *) now);
}

/* The theme first, then the plugins by name: plugins load in any order. */
static gboolean
header_button_before (const char *id, const char *other)
{
  return !g_str_equal (other, "theme") && (g_str_equal (id, "theme") || strcmp (id, other) < 0);
}

static void
add_header_button (FlickWindow *self, GtkWidget *box, GtkWidget *button, const char *id, const char *title)
{
  g_autofree char *name = header_button_action (id);

  g_object_set_data_full (G_OBJECT (button), "flick-header-button", g_strdup (id), g_free);
  if (window_settings () != NULL && !g_action_map_lookup_action (G_ACTION_MAP (self), name))
    {
      g_autoptr (GSimpleAction) action = g_simple_action_new_stateful (name, NULL, g_variant_new_boolean (TRUE));
      g_autofree char *detailed = g_strconcat ("win.", name, NULL);
      g_signal_connect (action, "change-state", G_CALLBACK (on_header_button_state), NULL);
      g_action_map_add_action (G_ACTION_MAP (self), G_ACTION (action));
      int n = g_menu_model_get_n_items (G_MENU_MODEL (self->header_menu)), at = 0;
      for (; at < n; at++)
        {
          g_autofree char *other = NULL;
          g_menu_model_get_item_attribute (G_MENU_MODEL (self->header_menu), at, G_MENU_ATTRIBUTE_ACTION, "s", &other);
          if (header_button_before (id, other + strlen ("win.header-button.")))
            break;
        }
      g_menu_insert (self->header_menu, at, title, detailed);
    }
  GtkWidget *before = NULL;
  for (GtkWidget *other = gtk_widget_get_first_child (box); other != NULL;
       other = gtk_widget_get_next_sibling (other))
    {
      if (header_button_before (id, header_button_id (other)))
        break;
      before = other;
    }
  gtk_box_insert_child_after (GTK_BOX (box), button, before);
  watch_menu (self, button);
  if (GTK_IS_MENU_BUTTON (button))
    g_signal_connect_object (button, "notify::active", G_CALLBACK (update_header_buttons), self, G_CONNECT_SWAPPED);
  update_header_buttons (self);
}

static void
remove_header_button (FlickWindow *self, GtkWidget *button)
{
  g_autofree char *id = g_strdup (header_button_id (button));
  g_autofree char *name = header_button_action (id);
  g_autofree char *detailed = g_strconcat ("win.", name, NULL);

  g_signal_handlers_disconnect_by_func (button, update_header_buttons, self);
  gtk_box_remove (GTK_BOX (gtk_widget_get_parent (button)), button);
  update_header_buttons (self);
  GtkWidget *boxes[] = { self->start_buttons, self->header_buttons };
  for (gsize i = 0; i < G_N_ELEMENTS (boxes); i++)
    for (GtkWidget *other = gtk_widget_get_first_child (boxes[i]); other != NULL;
         other = gtk_widget_get_next_sibling (other))
      if (g_str_equal (header_button_id (other), id))
        return;   /* the plugin has another */
  for (int i = g_menu_model_get_n_items (G_MENU_MODEL (self->header_menu)) - 1; i >= 0; i--)
    {
      g_autofree char *action = NULL;
      g_menu_model_get_item_attribute (G_MENU_MODEL (self->header_menu), i, G_MENU_ATTRIBUTE_ACTION, "s", &action);
      if (g_strcmp0 (action, detailed) == 0)
        g_menu_remove (self->header_menu, i);
    }
  g_action_map_remove_action (G_ACTION_MAP (self), name);
}

void
flick_window_add_controls (FlickWindow *self, GtkWidget *button, GtkWidget *bar, const char *id, const char *title,
                           gboolean start)
{
  add_header_button (self, start ? self->start_buttons : self->header_buttons, button, id, title);
  if (bar != NULL)
    gtk_box_append (GTK_BOX (self->plugin_bars), bar);
}

/* First: one that is always there stays right below the tabs. */
AdwBanner *
flick_window_get_banner (FlickWindow *self)
{
  g_return_val_if_fail (FLICK_IS_WINDOW (self), NULL);
  return self->banner;
}

void
flick_window_add_bar (FlickWindow *self, GtkWidget *bar)
{
  gtk_widget_add_css_class (bar, "window-bar");   /* the colors of the header and the tabs */
  gtk_box_prepend (GTK_BOX (self->plugin_bars), bar);
}

void
flick_window_remove_control (FlickWindow *self, GtkWidget *widget)
{
  GtkWidget *parent = gtk_widget_get_parent (widget);
  if (is_header_box (self, parent))
    remove_header_button (self, widget);
  else if (parent == self->plugin_bars)
    gtk_box_remove (GTK_BOX (parent), widget);
}

static gboolean
is_plugin_widget (FlickWindow *self, GtkWidget *widget)
{
  if (gtk_widget_is_ancestor (widget, self->plugin_bars) || gtk_widget_is_ancestor (widget, self->header_buttons)
      || gtk_widget_is_ancestor (widget, self->start_buttons))
    return TRUE;
  for (int i = 0; i < 3; i++)
    if (gtk_widget_is_ancestor (widget, GTK_WIDGET (self->panels[i].stack)))
      return TRUE;
  return gtk_widget_is_ancestor (widget, GTK_WIDGET (self->view))
         && (gtk_widget_get_ancestor (widget, FLICK_TYPE_TAB) == NULL
             || gtk_widget_get_ancestor (widget, FLICK_TYPE_GUEST) != NULL);
}

/* For the tests: it takes keys now. */
static void
on_active (GtkWindow *window, GParamSpec *pspec, gpointer data)
{
  if (gtk_window_is_active (window))
    g_debug ("window has the keyboard");
}

static void
on_focus_widget (GtkWindow *window, GParamSpec *pspec, FlickWindow *self)
{
  GtkWidget *focus = gtk_window_get_focus (window);

  /* A plugin's text field gets its keys first; the shortcuts, what it does
   * not use. A terminal takes every key, so there it is the other way. */
  if (focus != NULL && gtk_widget_get_ancestor (focus, ADW_TYPE_DIALOG) != NULL)
    g_debug ("dialog ready");   /* for the tests: it takes keys now */
  flick_shortcuts_set_widget_first (self->shortcuts, focus != NULL && is_plugin_widget (self, focus));
  if (focus != NULL && self->focus_not_in != NULL && self->focus_target != NULL
      && (focus == self->focus_not_in || gtk_widget_is_ancestor (focus, self->focus_not_in))
      && gtk_widget_get_ancestor (focus, GTK_TYPE_POPOVER) == NULL)
    {
      gtk_widget_grab_focus (self->focus_target);
      return;
    }
  update_bars (self);
}

static gboolean
look_under_pointer (GtkWidget *window, GdkFrameClock *clock, gpointer data)
{
  gboolean *asked = data;

  if (*asked)
    {
      g_debug ("dialog gone");   /* for the tests: a click reaches what is under the pointer */
      return G_SOURCE_REMOVE;
    }
  *asked = TRUE;
  gtk_widget_queue_allocate (window);
  gdk_frame_clock_request_phase (clock, GDK_FRAME_CLOCK_PHASE_FLUSH_EVENTS);
  return G_SOURCE_CONTINUE;
}

/* A dialog is off the screen. GTK can still take the pointer to be over the
 * layer it was in, and a click before the mouse moves is lost. It looks again
 * after a layout, but in a phase of the frame clock that without a compositor
 * nothing asks for: ask for both. */
static void
on_dialog_gone (FlickWindow *self)
{
  gtk_widget_add_tick_callback (GTK_WIDGET (self), look_under_pointer, g_new0 (gboolean, 1), g_free);
}

/* A dialog has closed. It gives the focus back to what had it, but that can
 * be gone (a terminal whose program ended meanwhile): then it would end up
 * in the header bar. */
static void
on_visible_dialog (FlickWindow *self, GParamSpec *pspec, gpointer data)
{
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (self));
  AdwTabPage *page = adw_tab_view_get_selected_page (self->view);
  AdwDialog *dialog = adw_application_window_get_visible_dialog (ADW_APPLICATION_WINDOW (self));

  if (dialog != NULL)
    {
      g_signal_handlers_disconnect_by_func (dialog, on_dialog_gone, self);   /* it can be seen again */
      g_signal_connect_object (dialog, "unmap", G_CALLBACK (on_dialog_gone), self, G_CONNECT_SWAPPED | G_CONNECT_AFTER);
    }
  if (dialog != NULL || page == NULL)
    return;
  g_debug ("dialog closed");   /* for the tests: the terminal takes keys again */
  if (focus == NULL || !gtk_widget_is_ancestor (focus, GTK_WIDGET (self->view)))
    flick_window_keep_focus (self, GTK_WIDGET (self->header), adw_tab_page_get_child (page));
}

static void
on_fullscreened (GtkWindow *window, GParamSpec *pspec, FlickWindow *self)
{
  gboolean fullscreen = gtk_window_is_fullscreen (window);

  g_debug ("full screen: %s (was %s)", fullscreen ? "on" : "off", self->fullscreen ? "on" : "off");
  if (fullscreen == self->fullscreen)
    return;
  self->fullscreen = fullscreen;
  /* The terminal reaches the top edge: the bars slide in over it, nothing
   * below moves. */
  adw_toolbar_view_set_extend_content_to_bottom_edge (self->toolbar, fullscreen);
  adw_toolbar_view_set_extend_content_to_top_edge (self->toolbar, fullscreen);
  adw_header_bar_set_show_start_title_buttons (self->header, !fullscreen);
  adw_header_bar_set_show_end_title_buttons (self->header, !fullscreen);
  gtk_widget_set_visible (self->restore_button, fullscreen);
  g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self), "fullscreen")),
                               !fullscreen && !self->dropdown);
  g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self), "unfullscreen")),
                               fullscreen);
  if (fullscreen)
    reveal_bars (self);
  else
    {
      g_clear_handle_id (&self->forced_reveal_id, g_source_remove);
      show_bars (self, TRUE, TRUE);
    }
}

/* Tabs. */

static void
on_selected_page (AdwTabView *view, GParamSpec *pspec, FlickWindow *self)
{
  AdwTabPage *page = adw_tab_view_get_selected_page (view);

  g_clear_pointer (&self->title_binding, g_binding_unbind);
  g_signal_emit (self, signals[SIGNAL_ACTIVE_PANE], 0);
  if (page == NULL)
    return;
  self->title_binding = g_object_bind_property (page, "title", self, "title", G_BINDING_SYNC_CREATE);
  gtk_widget_grab_focus (adw_tab_page_get_child (page));
  adw_tab_page_set_needs_attention (page, FALSE);
  reveal_bars (self);   /* which tab is this? (full screen) */
}

/* A tab dragged out of the window becomes a window of its own. */
static AdwTabView *
on_create_window (AdwTabView *view, FlickWindow *self)
{
  FlickWindow *window = flick_window_new (
    FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self))),
    (const char * const *) self->env, self->cwd);
  gtk_window_present (GTK_WINDOW (window));
  return window->view;
}

static void on_command_done (FlickTab *tab, FlickPane *pane, const char *command, gboolean known, int code,
                             gint64 duration_ms, FlickWindow *self);
static void on_notify_request (FlickTab *tab, FlickPane *pane, const char *title, const char *body,
                               FlickWindow *self);

static void
on_tab_active_changed (FlickTab *tab, FlickWindow *self)
{
  if (tab == selected_tab (self))
    g_signal_emit (self, signals[SIGNAL_ACTIVE_PANE], 0);
}

/* A tab with a program that reports its progress shows that it is at work. */
static void
on_tab_working (FlickTab *tab, GParamSpec *pspec, FlickWindow *self)
{
  AdwTabPage *page = gtk_widget_get_parent (GTK_WIDGET (tab)) != NULL
                     ? adw_tab_view_get_page (self->view, GTK_WIDGET (tab)) : NULL;

  if (page != NULL)
    adw_tab_page_set_loading (page, flick_tab_get_working (tab));
}

static void
on_tab_panes_changed (FlickTab *tab, FlickWindow *self)
{
  on_tab_working (tab, NULL, self);   /* one that reported may have gone */
  g_signal_emit (self, signals[SIGNAL_PANES], 0);
}

/* Tabs arriving from another window (dragged in) need our handlers. */
static void
on_page_attached (AdwTabView *view, AdwTabPage *page, int position, FlickWindow *self)
{
  if (tab_of (page) == NULL)
    return;   /* a plugin's widget */
  g_signal_connect (adw_tab_page_get_child (page), "panes-changed", G_CALLBACK (on_tab_panes_changed), self);
  g_signal_emit (self, signals[SIGNAL_PANES], 0);
  g_signal_connect (adw_tab_page_get_child (page), "empty", G_CALLBACK (on_tab_empty), self);
  g_signal_connect (adw_tab_page_get_child (page), "active-changed", G_CALLBACK (on_tab_active_changed), self);
  g_signal_connect (adw_tab_page_get_child (page), "typed", G_CALLBACK (on_tab_typed), self);
  g_signal_connect (adw_tab_page_get_child (page), "notify::working", G_CALLBACK (on_tab_working), self);
  on_tab_working (tab_of (page), NULL, self);
  g_signal_connect (adw_tab_page_get_child (page), "command-done", G_CALLBACK (on_command_done), self);
  g_signal_connect (adw_tab_page_get_child (page), "notify-request", G_CALLBACK (on_notify_request), self);
}

/* Shell integration and program notifications. A terminal is "seen" when
 * its window is active, its tab selected and it is the active pane. */
static gboolean
pane_is_seen (FlickWindow *self, FlickTab *tab, FlickPane *pane)
{
  return gtk_window_is_active (GTK_WINDOW (self)) && selected_tab (self) == tab
         && flick_tab_get_active (tab) == pane;
}

static char *
format_duration (gint64 ms)
{
  gint64 s = ms / 1000;
  if (s < 60)
    return g_strdup_printf (_("%" G_GINT64_FORMAT " s"), s);
  if (s < 3600)
    return g_strdup_printf (_("%" G_GINT64_FORMAT " min %" G_GINT64_FORMAT " s"), s / 60, s % 60);
  return g_strdup_printf (_("%" G_GINT64_FORMAT " h %" G_GINT64_FORMAT " min"), s / 3600, (s % 3600) / 60);
}

static void
on_command_done (FlickTab *tab, FlickPane *pane, const char *command, gboolean known, int code,
                 gint64 duration_ms, FlickWindow *self)
{
  FlickApplication *app = FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self)));
  GSettings *settings = flick_application_get_settings (app);
  const char *threshold_env = g_getenv ("FLICKTERM_NOTIFY_AFTER_MS");
  gint64 threshold = threshold_env != NULL ? g_ascii_strtoll (threshold_env, NULL, 10) : 10000;
  AdwTabPage *page = adw_tab_view_get_page (self->view, GTK_WIDGET (tab));

  if (pane_is_seen (self, tab, pane))
    return;
  if (page != NULL && selected_tab (self) != tab)
    adw_tab_page_set_needs_attention (page, TRUE);
  if (duration_ms < threshold || (settings != NULL && !g_settings_get_boolean (settings, "notify-command-finished")))
    return;

  g_autofree char *title = known && code != 0 ? g_strdup_printf (_("Command failed (exit %d)"), code)
                                              : g_strdup (_("Command finished"));
  g_autofree char *took = format_duration (duration_ms);
  g_autofree char *shown = command != NULL && *command != '\0'
                           ? g_utf8_substring (command, 0, MIN (g_utf8_strlen (command, -1), 80)) : NULL;
  g_autofree char *body = shown != NULL
                          ? g_strdup_printf (_("“%s” in %s, after %s"), shown, flick_tab_get_title (tab), took)
                          : g_strdup_printf (_("In %s, after %s"), flick_tab_get_title (tab), took);
  flick_application_notify (app, pane, title, body);
}

/* A program's own notification. Its text is untrusted: plain text only,
 * and the title says it came from flickterm and from which terminal. */
static void
on_notify_request (FlickTab *tab, FlickPane *pane, const char *title, const char *body, FlickWindow *self)
{
  if (pane_is_seen (self, tab, pane))
    return;
  g_autofree char *heading = g_strdup_printf ("%s — %s", title != NULL && *title != '\0' ? title : "Flickterm",
                                              flick_tab_get_title (tab));
  flick_application_notify (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self))),
                            pane, heading, body != NULL ? body : "");
}

void
flick_window_show_pane (FlickWindow *self,
                        FlickPane   *pane)
{
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (pane), FLICK_TYPE_TAB);
  AdwTabPage *page = tab != NULL ? adw_tab_view_get_page (self->view, tab) : NULL;

  if (page == NULL)
    return;
  adw_tab_view_set_selected_page (self->view, page);
  gtk_window_present (GTK_WINDOW (self));
  gtk_widget_grab_focus (GTK_WIDGET (pane));
}

static void
on_page_detached (AdwTabView *view, AdwTabPage *page, int position, FlickWindow *self)
{
  g_signal_handlers_disconnect_by_data (adw_tab_page_get_child (page), self);
  g_signal_emit (self, signals[SIGNAL_PANES], 0);
}

static gboolean
title_to_tooltip (GBinding *binding, const GValue *from, GValue *to, gpointer data)
{
  const char *title = g_value_get_string (from);
  g_autofree char *shown = flick_text_shown (title != NULL ? title : "", 300);

  g_value_take_string (to, g_markup_escape_text (shown, -1));
  g_debug ("tab tooltip: %s", g_value_get_string (to));
  return TRUE;
}

static AdwTabPage *
add_tab_widget (FlickWindow *self, FlickTab *tab)
{
  /* Next to the current tab, as Ptyxis and Ghostty do, not at the end. */
  AdwTabPage *page = adw_tab_view_add_page (self->view, GTK_WIDGET (tab),
                                            adw_tab_view_get_selected_page (self->view));

  g_object_bind_property (tab, "title", page, "title", G_BINDING_SYNC_CREATE);
  /* Which reads markup, and programs set the title. */
  g_object_bind_property_full (tab, "title", page, "tooltip", G_BINDING_SYNC_CREATE, title_to_tooltip, NULL, NULL, NULL);
  adw_tab_view_set_selected_page (self->view, page);
  return page;
}

static AdwTabPage *
add_tab (FlickWindow *self, FlickPane *pane)
{
  return add_tab_widget (self, flick_tab_new (pane));
}

/* Session restore: a{sv} with "tabs" (av of trees, flick_tab_save()),
 * "selected" (i), "width", "height" (i) and "maximized" (b). */
GVariant *
flick_window_save (FlickWindow *self)
{
  GVariantDict dict;
  GVariantBuilder tabs;
  int n = adw_tab_view_get_n_pages (self->view);
  AdwTabPage *selected = adw_tab_view_get_selected_page (self->view);

  g_variant_builder_init (&tabs, G_VARIANT_TYPE ("av"));
  for (int i = 0; i < n; i++)
    {
      FlickTab *tab = tab_of (adw_tab_view_get_nth_page (self->view, i));
      GVariant *tree = tab != NULL ? flick_tab_save (tab) : NULL;   /* plugin tabs are the plugin's */
      if (tree != NULL)
        g_variant_builder_add (&tabs, "v", tree);
    }
  g_variant_dict_init (&dict, NULL);
  g_variant_dict_insert_value (&dict, "tabs", g_variant_builder_end (&tabs));
  g_variant_dict_insert (&dict, "selected", "i", selected != NULL ? adw_tab_view_get_page_position (self->view, selected) : 0);
  g_variant_dict_insert (&dict, "width", "i", gtk_widget_get_width (GTK_WIDGET (self)));
  g_variant_dict_insert (&dict, "height", "i", gtk_widget_get_height (GTK_WIDGET (self)));
  g_variant_dict_insert (&dict, "maximized", "b", gtk_window_is_maximized (GTK_WINDOW (self)));
  return g_variant_dict_end (&dict);
}

FlickWindow *
flick_window_new_from_saved (FlickApplication   *app,
                             GVariant           *saved,
                             const char * const *envp)
{
  FlickWindow *self = flick_window_new (app, envp, g_get_home_dir ());
  GVariantDict dict;
  g_autoptr (GVariant) tabs = NULL;
  int selected = 0, width = 0, height = 0;
  gboolean maximized = FALSE;

  g_variant_dict_init (&dict, saved);
  tabs = g_variant_dict_lookup_value (&dict, "tabs", G_VARIANT_TYPE ("av"));
  g_variant_dict_lookup (&dict, "selected", "i", &selected);
  g_variant_dict_lookup (&dict, "width", "i", &width);
  g_variant_dict_lookup (&dict, "height", "i", &height);
  g_variant_dict_lookup (&dict, "maximized", "b", &maximized);
  g_variant_dict_clear (&dict);

  for (gsize i = 0; tabs != NULL && i < g_variant_n_children (tabs); i++)
    {
      g_autoptr (GVariant) boxed = g_variant_get_child_value (tabs, i);
      g_autoptr (GVariant) tree = g_variant_get_variant (boxed);
      if (g_variant_is_of_type (tree, G_VARIANT_TYPE_VARDICT))
        add_tab_widget (self, flick_tab_new_from_saved (tree, (const char * const *) self->env, self->cwd));
    }
  if (adw_tab_view_get_n_pages (self->view) == 0)
    flick_window_new_tab (self, NULL, NULL);   /* nothing usable saved: a fresh one */
  if (selected >= 0 && selected < adw_tab_view_get_n_pages (self->view))
    adw_tab_view_set_selected_page (self->view, adw_tab_view_get_nth_page (self->view, selected));
  if (width > 200 && height > 120)
    gtk_window_set_default_size (GTK_WINDOW (self), width, height);
  if (maximized)
    gtk_window_maximize (GTK_WINDOW (self));
  return self;
}

FlickPane *
flick_window_new_tab_with_profile (FlickWindow        *self,
                                   const char * const *command,
                                   const char         *cwd,
                                   const FlickProfile *profile)
{
  FlickPane *pane = flick_pane_new_with_profile (command, (const char * const *) self->env,
                                                 cwd != NULL ? cwd : self->cwd, profile);
  add_tab (self, pane);
  return pane;
}

FlickPane *
flick_window_new_tab (FlickWindow        *self,
                      const char * const *command,
                      const char         *cwd)
{
  FlickPane *pane = flick_pane_new (command, (const char * const *) self->env,
                                    cwd != NULL ? cwd : self->cwd);
  add_tab (self, pane);
  return pane;
}

/* Panels. */

static void
update_panel_area (FlickWindow *self, FlicktermPanelPosition position)
{
  g_autoptr (GtkSelectionModel) pages = gtk_stack_get_pages (self->panels[position].stack);
  guint n = g_list_model_get_n_items (G_LIST_MODEL (pages));
  gboolean any = n > 0;
  gboolean shown = any && gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (self->panels[position].toggle));

  gtk_widget_set_visible (self->panels[position].toggle, any);
  gtk_widget_set_visible (self->panels[position].switcher, n > 1);
  switch (position)
    {
    case FLICKTERM_PANEL_LEFT:   adw_overlay_split_view_set_show_sidebar (self->left_split, shown); break;
    case FLICKTERM_PANEL_RIGHT:  adw_overlay_split_view_set_show_sidebar (self->right_split, shown); break;
    case FLICKTERM_PANEL_BOTTOM: gtk_widget_set_visible (self->panels[position].box, shown); break;
    }
}

static void
on_panel_toggled (GtkToggleButton *button, FlickWindow *self)
{
  for (int i = 0; i < 3; i++)
    if (self->panels[i].toggle == GTK_WIDGET (button))
      update_panel_area (self, i);
}

void
flick_window_add_panel (FlickWindow            *self,
                        GtkWidget              *widget,
                        const char             *title,
                        const char             *icon_name,
                        FlicktermPanelPosition  position)
{
  GtkStackPage *page;

  g_return_if_fail (position <= FLICKTERM_PANEL_BOTTOM);
  page = gtk_stack_add_titled (self->panels[position].stack, widget, NULL, title);
  if (icon_name != NULL)
    gtk_stack_page_set_icon_name (page, icon_name);
  gtk_stack_set_visible_child (self->panels[position].stack, widget);
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (self->panels[position].toggle), TRUE);
  update_panel_area (self, position);
  g_debug ("panel added: %s", title);
}

void
flick_window_remove_panel (FlickWindow *self,
                           GtkWidget   *widget)
{
  for (int i = 0; i < 3; i++)
    if (gtk_widget_get_parent (widget) == GTK_WIDGET (self->panels[i].stack))
      {
        gtk_stack_remove (self->panels[i].stack, widget);
        update_panel_area (self, i);
        g_debug ("panel removed");
        return;
      }
}

void
flick_window_show_panel (FlickWindow *self,
                         GtkWidget   *widget,
                         gboolean     show)
{
  for (int i = 0; i < 3; i++)
    if (gtk_widget_get_parent (widget) == GTK_WIDGET (self->panels[i].stack))
      {
        if (show)
          gtk_stack_set_visible_child (self->panels[i].stack, widget);
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (self->panels[i].toggle), show);
      }
}

GMenu *
flick_window_get_plugin_menu (FlickWindow   *self,
                              FlicktermMenu  menu)
{
  return self->plugin_menus[menu];
}

void
flick_window_add_widget_tab (FlickWindow *self,
                             GtkWidget   *widget,
                             const char  *title)
{
  AdwTabPage *page = adw_tab_view_add_page (self->view, widget, adw_tab_view_get_selected_page (self->view));
  adw_tab_page_set_title (page, title);
  adw_tab_view_set_selected_page (self->view, page);
  g_debug ("plugin tab added: %s", title);
}

/* The side of a split; FLICK_SPLIT_AUTO if @place is none. */
static FlickSplit
split_of (FlicktermPlace place)
{
  switch (place)
    {
    case FLICKTERM_PLACE_SPLIT_RIGHT: return FLICK_SPLIT_RIGHT;
    case FLICKTERM_PLACE_SPLIT_DOWN: return FLICK_SPLIT_DOWN;
    case FLICKTERM_PLACE_SPLIT_LEFT: return FLICK_SPLIT_LEFT;
    case FLICKTERM_PLACE_SPLIT_UP: return FLICK_SPLIT_UP;
    case FLICKTERM_PLACE_TAB:
    case FLICKTERM_PLACE_WINDOW:
    default: return FLICK_SPLIT_AUTO;
    }
}

void
flick_window_add_widget_split (FlickWindow   *self,
                               GtkWidget     *widget,
                               const char    *title,
                               FlicktermPlace place)
{
  FlickTab *tab = selected_tab (self);

  if (split_of (place) == FLICK_SPLIT_AUTO || tab == NULL || flick_tab_get_active (tab) == NULL)
    {
      flick_window_add_widget_tab (self, widget, title);
      return;
    }
  flick_tab_add_guest (tab, flick_guest_new (widget, title), split_of (place));
  g_debug ("plugin split added: %s", title);
}

gboolean
flick_window_remove_widget_tab (GtkWidget *widget)
{
  FlickGuest *guest = flick_guest_of (widget);
  GtkWidget *tab = guest != NULL ? gtk_widget_get_ancestor (GTK_WIDGET (guest), FLICK_TYPE_TAB) : NULL;
  if (tab != NULL)
    {
      flick_tab_remove_guest (FLICK_TAB (tab), guest);
      g_debug ("plugin split removed");
      return TRUE;
    }

  GtkWidget *view = gtk_widget_get_ancestor (widget, ADW_TYPE_TAB_VIEW);
  int n = view != NULL ? adw_tab_view_get_n_pages (ADW_TAB_VIEW (view)) : 0;

  for (int i = 0; i < n; i++)
    {
      AdwTabPage *page = adw_tab_view_get_nth_page (ADW_TAB_VIEW (view), i);
      if (adw_tab_page_get_child (page) != widget || FLICK_IS_TAB (widget))
        continue;
      adw_tab_view_close_page (ADW_TAB_VIEW (view), page);
      g_debug ("plugin tab removed");
      return TRUE;
    }
  return FALSE;
}

GList *
flick_window_get_panes (FlickWindow *self)
{
  GList *panes = NULL;

  for (int i = 0; i < adw_tab_view_get_n_pages (self->view); i++)
    {
      FlickTab *tab = tab_of (adw_tab_view_get_nth_page (self->view, i));
      if (tab != NULL)
        panes = g_list_concat (panes, flick_tab_get_panes (tab));
    }
  return panes;
}

static GtkWidget *
build_panel_area (FlickWindow *self, FlicktermPanelPosition position, const char *icon, const char *tooltip)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);

  self->panels[position].stack = GTK_STACK (gtk_stack_new ());
  gtk_widget_set_vexpand (GTK_WIDGET (self->panels[position].stack), TRUE);
  self->panels[position].switcher = gtk_stack_switcher_new ();
  gtk_stack_switcher_set_stack (GTK_STACK_SWITCHER (self->panels[position].switcher), self->panels[position].stack);
  gtk_widget_set_visible (self->panels[position].switcher, FALSE);
  gtk_box_append (GTK_BOX (box), self->panels[position].switcher);
  gtk_box_append (GTK_BOX (box), GTK_WIDGET (self->panels[position].stack));
  gtk_widget_add_css_class (box, "panel-area");
  self->panels[position].box = box;

  self->panels[position].toggle = gtk_toggle_button_new ();
  gtk_button_set_icon_name (GTK_BUTTON (self->panels[position].toggle), icon);
  gtk_widget_set_tooltip_text (self->panels[position].toggle, tooltip);
  gtk_widget_set_visible (self->panels[position].toggle, FALSE);
  g_signal_connect (self->panels[position].toggle, "toggled", G_CALLBACK (on_panel_toggled), self);
  return box;
}

/* Pane operations, for the pane headers' buttons and the actions below. */

void
flick_window_close_pane (FlickWindow *self,
                         FlickPane   *pane)
{
  GList panes = { .data = pane };

  confirm_close (self, &panes, NULL, _("Close Terminal?"), _("this terminal"),
                 close_pane_confirmed, g_object_ref (pane), g_object_unref);
}

void
flick_window_close_guest (FlickWindow *self,
                          FlickGuest  *guest)
{
  GList widgets = { .data = flick_guest_get_widget (guest) };
  /* Translators: %s is the name of what a plugin shows beside a terminal */
  g_autofree char *title = g_strdup_printf (_("Close “%s”?"), flick_guest_get_title (guest));

  confirm_close (self, NULL, &widgets, title, "", close_guest_confirmed, g_object_ref (guest), g_object_unref);
}

void
flick_window_zoom_guest (FlickWindow *self,
                         FlickGuest  *guest)
{
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (guest), FLICK_TYPE_TAB);
  if (tab != NULL)
    flick_tab_zoom_guest (FLICK_TAB (tab), guest);
}

void
flick_window_zoom_pane (FlickWindow *self,
                        FlickPane   *pane)
{
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (pane), FLICK_TYPE_TAB);
  if (tab != NULL)
    flick_tab_zoom_pane (FLICK_TAB (tab), pane);
}

/* The pane leaves its split, program and all, for a new tab here or a new
 * window (which inherits this window's environment). */
void
flick_window_move_pane (FlickWindow *self,
                        FlickPane   *pane,
                        gboolean     new_window)
{
  GtkWidget *tab = gtk_widget_get_ancestor (GTK_WIDGET (pane), FLICK_TYPE_TAB);
  FlickWindow *target = self;

  if (tab == NULL)
    return;
  if (new_window)
    target = flick_window_new (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self))),
                               (const char * const *) self->env, self->cwd);
  g_autoptr (FlickPane) moved = flick_tab_take_pane (FLICK_TAB (tab), pane);
  add_tab (target, moved);
  if (new_window)
    gtk_window_present (GTK_WINDOW (target));
}

AdwTabView *
flick_window_get_tab_view (FlickWindow *self)
{
  return self->view;
}

/* Actions. Window actions are a GActionMap (not widget actions), so they
 * are also exported on D-Bus, where the tests drive them. */

/* Copy, Paste and Select All are for the text field with the focus, if a
 * plugin's panel or tab has one, not for the terminal beside it. */
static gboolean
plugin_text_action (FlickWindow *self, const char *action)
{
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (self));

  if (focus == NULL || !(GTK_IS_TEXT (focus) || GTK_IS_TEXT_VIEW (focus)) || !is_plugin_widget (self, focus))
    return FALSE;
  gtk_widget_activate_action (focus, action, NULL);
  return TRUE;
}

static void
copy_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  GtkGhosttyTerminal *terminal = active_terminal (user_data);
  if (!plugin_text_action (user_data, "clipboard.copy") && terminal != NULL)
    gtk_ghostty_terminal_copy_clipboard (terminal);
}

static void
paste_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  GtkGhosttyTerminal *terminal = active_terminal (user_data);
  if (!plugin_text_action (user_data, "clipboard.paste") && terminal != NULL)
    gtk_ghostty_terminal_paste_clipboard (terminal);
}

static void
select_all_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  GtkGhosttyTerminal *terminal = active_terminal (user_data);
  if (!plugin_text_action (user_data, "selection.select-all") && terminal != NULL)
    gtk_ghostty_terminal_select_all (terminal);
}

static void
clear_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  if (pane == NULL)
    return;
  if (g_str_equal (g_action_get_name (G_ACTION (action)), "reset"))
    flick_pane_reset (pane);
  else
    flick_pane_clear (pane);
}

static void
context_menu_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  GtkGhosttyTerminal *terminal = active_terminal (user_data);
  if (terminal != NULL)
    gtk_ghostty_terminal_popup_context_menu (terminal);
}

static void
zoom_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  GtkGhosttyTerminal *terminal = active_terminal (user_data);
  const char *name = g_action_get_name (G_ACTION (action));
  double scale;

  if (terminal == NULL)
    return;
  scale = gtk_ghostty_terminal_get_font_scale (terminal);
  if (g_str_equal (name, "zoom-in"))
    scale *= ZOOM_STEP;
  else if (g_str_equal (name, "zoom-out"))
    scale /= ZOOM_STEP;
  else
    scale = 1.0;
  gtk_ghostty_terminal_set_font_scale (terminal, scale);
}

static void
find_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  if (pane != NULL)
    flick_pane_find_start (pane);
}

static void
find_again_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  if (pane != NULL)
    flick_pane_find_again (pane, g_str_equal (g_action_get_name (G_ACTION (action)), "find-previous"));
}

static void
scroll_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  const char *name = g_action_get_name (G_ACTION (action));
  if (pane != NULL)
    flick_pane_scroll (pane, g_str_equal (name, "scroll-top") ? GTK_SCROLL_START
                             : g_str_equal (name, "scroll-bottom") ? GTK_SCROLL_END
                             : g_str_equal (name, "scroll-page-up") ? GTK_SCROLL_PAGE_UP : GTK_SCROLL_PAGE_DOWN);
}

static void
palette_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  flick_palette_show (user_data);
}

/* find-text(s): find without the box (scripts, tests). */
static void
find_text_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  if (pane != NULL)
    flick_pane_find (pane, g_variant_get_string (parameter, NULL), TRUE);
}

static void
prompt_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickPane *pane = active_pane (user_data);
  if (pane != NULL)
    flick_pane_scroll_to_prompt (pane, g_str_equal (g_action_get_name (G_ACTION (action)), "prompt-previous") ? -1 : 1);
}

/* new-tab-profile(s): a tab with the profile of that id. */
static void
new_tab_profile_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  g_autoptr (FlickProfile) profile = flick_profiles_find (
    flick_application_get_settings (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self)))),
    g_variant_get_string (parameter, NULL));
  g_autofree char *dir = new_terminal_directory (self);

  add_tab (self, flick_pane_new_with_profile (NULL, (const char * const *) self->env, dir, profile));
}

static void
new_tab_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  g_autofree char *dir = new_terminal_directory (self);
  flick_window_new_tab (self, NULL, dir);
}

/* A split keeps the profile of the terminal it splits (not its command
 * or directory: those of the terminal it is next to). */
static FlickProfile *
split_profile (FlickWindow *self, FlickTab *tab)
{
  FlickProfile *profile = flick_profiles_find (
    flick_application_get_settings (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self)))),
    flick_pane_get_profile_id (flick_tab_get_active (tab)));
  if (profile != NULL)
    {
      g_clear_pointer (&profile->command, g_free);
      g_clear_pointer (&profile->directory, g_free);
      profile->command = g_strdup ("");
      profile->directory = g_strdup ("");
    }
  return profile;
}

static void
split_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  FlickTab *tab = selected_tab (self);
  const char *name = g_action_get_name (G_ACTION (action));

  if (tab == NULL || flick_tab_get_active (tab) == NULL)
    return;
  g_autofree char *dir = new_terminal_directory (self);
  g_autoptr (FlickProfile) profile = split_profile (self, tab);
  flick_tab_split (tab, flick_pane_new_with_profile (NULL, (const char * const *) self->env, dir, profile),
                   g_str_equal (name, "split-right") ? FLICK_SPLIT_RIGHT
                   : g_str_equal (name, "split-down") ? FLICK_SPLIT_DOWN
                   : g_str_equal (name, "split-left") ? FLICK_SPLIT_LEFT
                   : g_str_equal (name, "split-up") ? FLICK_SPLIT_UP : FLICK_SPLIT_AUTO);
}

FlickPane *
flick_window_open_pane (FlickWindow        *self,
                        FlicktermPlace      place,
                        const char * const *command,
                        const char         *cwd,
                        const char * const *env,
                        const FlickProfile *profile)
{
  FlickTab *tab = selected_tab (self);
  g_autofree char *near = cwd == NULL ? new_terminal_directory (self) : NULL;
  g_auto (GStrv) full_env = g_strdupv (self->env);
  g_autoptr (GStrvBuilder) argv = g_strv_builder_new ();
  g_auto (GStrv) full_command = NULL;
  FlickPane *pane;

  if (command != NULL && command[0] == NULL)
    command = NULL;
  for (gsize i = 0; env != NULL && env[i] != NULL; i++)
    {
      const char *equals = strchr (env[i], '=');
      g_autofree char *name = equals != NULL ? g_strndup (env[i], equals - env[i]) : NULL;
      if (name != NULL && *name != '\0')
        full_env = g_environ_setenv (full_env, name, equals + 1, TRUE);
    }
  /* In the Flatpak the program starts on the host, without our environment. */
  if (flick_host_is_sandboxed () && command != NULL && env != NULL && env[0] != NULL)
    {
      g_strv_builder_add (argv, "env");
      g_strv_builder_addv (argv, (const char **) env);
      g_strv_builder_addv (argv, (const char **) command);
      full_command = g_strv_builder_end (argv);
      command = (const char * const *) full_command;
    }

  if (place == FLICKTERM_PLACE_WINDOW)
    {
      FlickWindow *window = flick_window_new (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self))),
                                              (const char * const *) self->env, self->cwd);
      pane = flick_pane_new_with_profile (command, (const char * const *) full_env, cwd != NULL ? cwd : near, profile);
      add_tab (window, pane);
      gtk_window_present (GTK_WINDOW (window));
      return pane;
    }
  if (place != FLICKTERM_PLACE_TAB && tab != NULL && flick_tab_get_active (tab) != NULL)
    {
      g_autoptr (FlickProfile) inherited = profile == NULL ? split_profile (self, tab) : NULL;
      pane = flick_pane_new_with_profile (command, (const char * const *) full_env, cwd != NULL ? cwd : near,
                                          profile != NULL ? profile : inherited);
      flick_tab_split (tab, pane, split_of (place));
      return pane;
    }
  pane = flick_pane_new_with_profile (command, (const char * const *) full_env, cwd != NULL ? cwd : near, profile);
  add_tab (self, pane);
  return pane;
}

static void
close_pane_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  FlickPane *pane = active_pane (self);
  FlickGuest *guest = pane != NULL ? flick_tab_get_current_guest (selected_tab (self)) : NULL;

  if (guest != NULL)
    flick_window_close_guest (self, guest);
  else if (pane != NULL)
    flick_window_close_pane (self, pane);
}

static void
move_pane_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  FlickTab *tab = selected_tab (self);
  FlickPane *pane = active_pane (self);
  g_autoptr (GList) panes = tab != NULL ? flick_tab_get_panes (tab) : NULL;

  /* A lone pane is its tab already: nothing to move it out of. */
  if (pane != NULL && panes != NULL && panes->next != NULL)
    flick_window_move_pane (self, pane, g_str_equal (g_action_get_name (G_ACTION (action)),
                                                     "move-pane-to-window"));
}

static void
zoom_pane_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickTab *tab = selected_tab (user_data);
  if (tab != NULL)
    flick_tab_toggle_zoom (tab);
}

static void
equalize_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickTab *tab = selected_tab (user_data);
  if (tab != NULL)
    flick_tab_equalize (tab);
}

static gboolean
parse_direction (GVariant *parameter, GtkDirectionType *direction)
{
  const char *name = g_variant_get_string (parameter, NULL);

  if (g_str_equal (name, "left"))       *direction = GTK_DIR_LEFT;
  else if (g_str_equal (name, "right")) *direction = GTK_DIR_RIGHT;
  else if (g_str_equal (name, "up"))    *direction = GTK_DIR_UP;
  else if (g_str_equal (name, "down"))  *direction = GTK_DIR_DOWN;
  else return FALSE;
  return TRUE;
}

static void
focus_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickTab *tab = selected_tab (user_data);
  GtkDirectionType direction;
  if (tab != NULL && parse_direction (parameter, &direction))
    flick_tab_focus_direction (tab, direction);
}

static void
move_split_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickTab *tab = selected_tab (user_data);
  GtkDirectionType direction;
  if (tab != NULL && parse_direction (parameter, &direction))
    flick_tab_move_direction (tab, direction);
}

static void
resize_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickTab *tab = selected_tab (user_data);
  GtkDirectionType direction;
  if (tab != NULL && parse_direction (parameter, &direction))
    flick_tab_resize (tab, direction);
}

static void
next_tab_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  if (!adw_tab_view_select_next_page (self->view) && adw_tab_view_get_n_pages (self->view) > 1)
    adw_tab_view_set_selected_page (self->view, adw_tab_view_get_nth_page (self->view, 0));
}

static void
previous_tab_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  int n = adw_tab_view_get_n_pages (self->view);
  if (!adw_tab_view_select_previous_page (self->view) && n > 1)
    adw_tab_view_set_selected_page (self->view, adw_tab_view_get_nth_page (self->view, n - 1));
}

static void
move_tab_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  AdwTabPage *page = adw_tab_view_get_selected_page (self->view);

  if (page == NULL)
    return;
  if (g_str_equal (g_action_get_name (G_ACTION (action)), "move-tab-right"))
    adw_tab_view_reorder_forward (self->view, page);
  else
    adw_tab_view_reorder_backward (self->view, page);
}

/* select-tab(n): tab n, counting from 1; 0 is the last tab. */
static void
select_tab_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  int n = adw_tab_view_get_n_pages (self->view);
  int index = g_variant_get_int32 (parameter);

  index = index == 0 ? n - 1 : index - 1;
  if (index >= 0 && index < n)
    adw_tab_view_set_selected_page (self->view, adw_tab_view_get_nth_page (self->view, index));
}

/* The tab context menu acts on the tab it was opened on. */
static void
on_setup_menu (AdwTabView *view, AdwTabPage *page, FlickWindow *self)
{
  /* Kept after the menu closes (NULL comes then): its item may be
   * activated after that. */
  if (page != NULL)
    g_set_weak_pointer (&self->menu_page, page);
}

static void
tab_menu_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  FlickWindow *self = user_data;
  AdwTabPage *page = self->menu_page;
  const char *name = g_action_get_name (G_ACTION (action));

  if (page == NULL)
    return;
  if (g_str_equal (name, "tab-menu-move-left"))
    adw_tab_view_reorder_backward (self->view, page);
  else if (g_str_equal (name, "tab-menu-move-right"))
    adw_tab_view_reorder_forward (self->view, page);
  else if (g_str_equal (name, "tab-menu-close-others"))
    adw_tab_view_close_other_pages (self->view, page);
  else if (g_str_equal (name, "tab-menu-close"))
    adw_tab_view_close_page (self->view, page);
  else if (g_str_equal (name, "tab-menu-to-window"))
    adw_tab_view_transfer_page (self->view, page, on_create_window (self->view, self), 0);
}

static void
close_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  gtk_window_close (GTK_WINDOW (user_data));
}

static void
fullscreen_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  const char *name = g_action_get_name (G_ACTION (action));
  GtkWindow *window = GTK_WINDOW (user_data);

  if (g_str_equal (name, "fullscreen")
      || (g_str_equal (name, "toggle-fullscreen") && !gtk_window_is_fullscreen (window)))
    gtk_window_fullscreen (window);
  else
    gtk_window_unfullscreen (window);
}

static const GActionEntry window_actions[] = {
  { .name = "copy", .activate = copy_activated },
  { .name = "paste", .activate = paste_activated },
  { .name = "select-all", .activate = select_all_activated },
  { .name = "clear", .activate = clear_activated },
  { .name = "reset", .activate = clear_activated },
  { .name = "context-menu", .activate = context_menu_activated },
  { .name = "zoom-in", .activate = zoom_activated },
  { .name = "zoom-out", .activate = zoom_activated },
  { .name = "zoom-reset", .activate = zoom_activated },
  { .name = "new-tab", .activate = new_tab_activated },
  { .name = "new-tab-profile", .activate = new_tab_profile_activated, .parameter_type = "s" },
  { .name = "command-palette", .activate = palette_activated },
  { .name = "find", .activate = find_activated },
  { .name = "find-previous", .activate = find_again_activated },
  { .name = "find-next", .activate = find_again_activated },
  { .name = "scroll-top", .activate = scroll_activated },
  { .name = "scroll-bottom", .activate = scroll_activated },
  { .name = "scroll-page-up", .activate = scroll_activated },
  { .name = "scroll-page-down", .activate = scroll_activated },
  { .name = "prompt-previous", .activate = prompt_activated },
  { .name = "prompt-next", .activate = prompt_activated },
  { .name = "find-text", .activate = find_text_activated, .parameter_type = "s" },
  { .name = "split-right", .activate = split_activated },
  { .name = "split-down", .activate = split_activated },
  { .name = "split-left", .activate = split_activated },
  { .name = "split-up", .activate = split_activated },
  { .name = "split-auto", .activate = split_activated },
  { .name = "close-pane", .activate = close_pane_activated },
  { .name = "zoom-pane", .activate = zoom_pane_activated },
  { .name = "move-pane-to-tab", .activate = move_pane_activated },
  { .name = "move-pane-to-window", .activate = move_pane_activated },
  { .name = "equalize", .activate = equalize_activated },
  { .name = "focus", .activate = focus_activated, .parameter_type = "s" },
  { .name = "move-split", .activate = move_split_activated, .parameter_type = "s" },
  { .name = "resize", .activate = resize_activated, .parameter_type = "s" },
  { .name = "next-tab", .activate = next_tab_activated },
  { .name = "previous-tab", .activate = previous_tab_activated },
  { .name = "move-tab-right", .activate = move_tab_activated },
  { .name = "move-tab-left", .activate = move_tab_activated },
  { .name = "select-tab", .activate = select_tab_activated, .parameter_type = "i" },
  { .name = "close", .activate = close_activated },
  { .name = "fullscreen", .activate = fullscreen_activated },
  { .name = "unfullscreen", .activate = fullscreen_activated },
  { .name = "toggle-fullscreen", .activate = fullscreen_activated },
  { .name = "tab-menu-move-left", .activate = tab_menu_activated },
  { .name = "tab-menu-move-right", .activate = tab_menu_activated },
  { .name = "tab-menu-to-window", .activate = tab_menu_activated },
  { .name = "tab-menu-close-others", .activate = tab_menu_activated },
  { .name = "tab-menu-close", .activate = tab_menu_activated },
};

/* Startup timing (FLICKTERM_STARTUP_TIME). */

static void
on_first_frame (GdkFrameClock *clock, gpointer data)
{
  FlickWindow *self = data;
  static gboolean reported;

  g_signal_handlers_disconnect_by_func (clock, on_first_frame, data);
  if (!reported)
    {
      reported = TRUE;
      flick_startup_step ("first frame painted");
      g_printerr ("flickterm: first frame after %.1f ms\n", flick_startup_elapsed () / 1000.0);
    }
  /* Every window: how long from being asked for to being seen. In a running
   * instance this is what a launch costs. */
  g_printerr ("flickterm: window shown %.1f ms after it was asked for\n",
              (g_get_monotonic_time () - self->created) / 1000.0);
}

static void
on_realize (GtkWidget *widget, gpointer data)
{
  if (g_getenv ("FLICKTERM_STARTUP_TIME") == NULL)
    return;
  flick_startup_step ("window realized");
  g_signal_connect (gtk_widget_get_frame_clock (widget), "after-paint",
                    G_CALLBACK (on_first_frame), widget);
}

/* GObject. */

/* "New Tab with Profile": one item per profile, kept up to date. */
static void
fill_profiles_menu (GMenu *menu)
{
  GApplication *app = g_application_get_default ();
  GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
  g_autoptr (GPtrArray) profiles = flick_profiles_load (settings);

  g_menu_remove_all (menu);
  for (guint i = 0; i < profiles->len; i++)
    {
      const FlickProfile *p = profiles->pdata[i];
      g_autoptr (GMenuItem) item = g_menu_item_new (p->name, NULL);
      g_menu_item_set_action_and_target (item, "win.new-tab-profile", "s", p->id);
      g_menu_append_item (menu, item);
    }
  if (profiles->len == 0)
    {
      g_autoptr (GMenuItem) item = g_menu_item_new (_("Add Profiles in Preferences"), "app.preferences");
      g_menu_append_item (menu, item);
    }
}

static GMenu *
profiles_menu (void)
{
  static GMenu *menu;

  if (menu == NULL)
    {
      GApplication *app = g_application_get_default ();
      GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
      menu = g_menu_new ();
      fill_profiles_menu (menu);
      if (settings != NULL)
        g_signal_connect_swapped (settings, "changed::profiles", G_CALLBACK (fill_profiles_menu), menu);
    }
  return menu;
}

/* Follow the system, light, dark: app.color-scheme (the "color-scheme"
 * setting, as Preferences > Appearance). "Follow" only where the system has
 * a style to follow. */
static void
on_system_schemes (AdwStyleManager *style, GParamSpec *pspec, GtkWidget *follow)
{
  gtk_widget_set_visible (follow, adw_style_manager_get_system_supports_color_schemes (style));
}

static GtkWidget *
build_style_switcher (void)
{
  static const struct { const char *value, *css, *tooltip; } styles[] = {
    { "default", "follow", N_("Follow System Style") },
    { "light", "light", N_("Light Style") },
    { "dark", "dark", N_("Dark Style") },
  };
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkCheckButton *group = NULL;
  AdwStyleManager *style = adw_style_manager_get_default ();

  gtk_widget_add_css_class (box, "style-switcher");
  gtk_widget_set_hexpand (box, TRUE);
  for (gsize i = 0; i < G_N_ELEMENTS (styles); i++)
    {
      GtkWidget *button = gtk_check_button_new ();
      gtk_widget_add_css_class (button, styles[i].css);
      gtk_widget_set_hexpand (button, TRUE);
      gtk_widget_set_halign (button, GTK_ALIGN_CENTER);
      gtk_widget_set_focus_on_click (button, FALSE);
      gtk_widget_set_tooltip_text (button, _(styles[i].tooltip));
      gtk_accessible_update_property (GTK_ACCESSIBLE (button), GTK_ACCESSIBLE_PROPERTY_LABEL, _(styles[i].tooltip), -1);
      gtk_actionable_set_action_name (GTK_ACTIONABLE (button), "app.color-scheme");
      gtk_actionable_set_action_target (GTK_ACTIONABLE (button), "s", styles[i].value);
      if (group != NULL)
        gtk_check_button_set_group (GTK_CHECK_BUTTON (button), group);
      else
        group = GTK_CHECK_BUTTON (button);
      gtk_box_append (GTK_BOX (box), button);
      if (i == 0)
        {
          g_signal_connect_object (style, "notify::system-supports-color-schemes", G_CALLBACK (on_system_schemes),
                                   button, 0);
          on_system_schemes (style, NULL, button);
        }
    }
  return box;
}

/* A press outside a menu closes it, also after a submenu of it was open:
 * GTK stops noticing such presses then, and sends them to the menu instead
 * (as in gtkghostty's on_menu_event(), for the terminal's menu). */
static gboolean
on_menu_event (GtkEventControllerLegacy *controller, GdkEvent *event, gpointer data)
{
  GtkWidget *menu = gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (controller));
  GdkEventType type = gdk_event_get_event_type (event);
  GdkSurface *surface = gdk_event_get_surface (event);
  GtkNative *native;

  if ((type != GDK_BUTTON_PRESS && type != GDK_TOUCH_BEGIN) || surface == NULL)
    return GDK_EVENT_PROPAGATE;
  native = gtk_native_get_for_surface (surface);
  if (native != NULL && (GTK_WIDGET (native) == menu || gtk_widget_is_ancestor (GTK_WIDGET (native), menu)))
    return GDK_EVENT_PROPAGATE;   /* in the menu, or a submenu */
  gtk_popover_popdown (GTK_POPOVER (menu));
  return GDK_EVENT_STOP;
}

static GtkWidget *
build_menu_button (FlickWindow *self)
{
  g_autoptr (GMenu) menu = g_menu_new ();
  g_autoptr (GMenu) windows = g_menu_new ();
  g_autoptr (GMenu) splits = g_menu_new ();
  g_autoptr (GMenu) split = g_menu_new ();
  g_autoptr (GMenu) directions = g_menu_new ();
  g_autoptr (GMenu) about = g_menu_new ();
  g_autoptr (GMenu) help = g_menu_new ();
  g_autoptr (GMenu) style = g_menu_new ();
  g_autoptr (GMenuItem) switcher = g_menu_item_new (NULL, NULL);

  g_menu_item_set_attribute (switcher, "custom", "s", "style-switcher");
  g_menu_append_item (style, switcher);
  g_menu_append_section (menu, NULL, G_MENU_MODEL (style));
  g_menu_append (windows, _("New Window"), "app.new-window");
  g_menu_append (windows, _("New Tab"), "win.new-tab");
  g_menu_append_submenu (windows, _("New Tab with Profile"), G_MENU_MODEL (profiles_menu ()));
  /* One of the two shows, as in Ptyxis. */
  g_autoptr (GMenuItem) enter = g_menu_item_new (_("_Fullscreen"), "win.fullscreen");
  g_menu_item_set_attribute (enter, "hidden-when", "s", "action-disabled");
  g_menu_append_item (windows, enter);
  g_autoptr (GMenuItem) leave = g_menu_item_new (_("Leave _Fullscreen"), "win.unfullscreen");
  g_menu_item_set_attribute (leave, "hidden-when", "s", "action-disabled");
  g_menu_append_item (windows, leave);
  g_menu_append (directions, _("Split Left"), "win.split-left");
  g_menu_append (directions, _("Split Right"), "win.split-right");
  g_menu_append (directions, _("Split Up"), "win.split-up");
  g_menu_append (directions, _("Split Down"), "win.split-down");
  g_menu_append_section (split, NULL, G_MENU_MODEL (directions));
  g_menu_append_section (split, NULL, G_MENU_MODEL (self->plugin_menus[FLICKTERM_MENU_SPLIT]));
  g_menu_append_submenu (splits, _("Split"), G_MENU_MODEL (split));
  g_menu_append (splits, _("Equalize Splits"), "win.equalize");
  g_menu_append (splits, _("Move Terminal to New Tab"), "win.move-pane-to-tab");
  g_menu_append (splits, _("Move Terminal to New Window"), "win.move-pane-to-window");
  if (window_settings () != NULL)
    g_menu_append_submenu (about, _("Header Buttons"), G_MENU_MODEL (self->header_menu));
  g_menu_append (about, _("Command Palette"), "win.command-palette");
  g_menu_append (about, _("_Preferences"), "app.preferences");
  g_menu_append (help, _("Share Diagnostic Info…"), "app.diagnostics");
  g_menu_append (help, _("Check for Updates"), "app.check-updates");
  g_menu_append (help, _("About Flickterm"), "app.about");
  g_menu_append_submenu (about, _("_Help"), G_MENU_MODEL (help));
  g_menu_append (about, _("_Quit"), "app.quit");
  g_menu_append_section (menu, NULL, G_MENU_MODEL (windows));
  g_menu_append_section (menu, NULL, G_MENU_MODEL (splits));
  g_menu_append_section (menu, NULL, G_MENU_MODEL (self->plugin_menus[FLICKTERM_MENU_MAIN]));
  g_menu_append_section (menu, NULL, G_MENU_MODEL (about));

  GtkWidget *button = gtk_menu_button_new ();
  gtk_menu_button_set_icon_name (GTK_MENU_BUTTON (button), "open-menu-symbolic");
  /* Submenus open beside it, as in the terminal's menu. */
  GtkWidget *popover = gtk_popover_menu_new_from_model_full (G_MENU_MODEL (menu), GTK_POPOVER_MENU_NESTED);
  GtkEventController *outside = gtk_event_controller_legacy_new ();
  gtk_event_controller_set_propagation_phase (outside, GTK_PHASE_CAPTURE);
  g_signal_connect (outside, "event", G_CALLBACK (on_menu_event), NULL);
  gtk_widget_add_controller (popover, outside);
  gtk_popover_menu_add_child (GTK_POPOVER_MENU (popover), build_style_switcher (), "style-switcher");
  gtk_menu_button_set_popover (GTK_MENU_BUTTON (button), popover);
  watch_menu (self, button);
  gtk_menu_button_set_primary (GTK_MENU_BUTTON (button), TRUE);
  gtk_widget_set_tooltip_text (button, _("Main Menu"));
  return button;
}

static void
flick_window_dispose (GObject *object)
{
  FlickWindow *self = FLICK_WINDOW (object);

  g_clear_handle_id (&self->focus_id, g_source_remove);
  g_clear_weak_pointer (&self->focus_not_in);
  g_clear_weak_pointer (&self->focus_target);
  g_clear_pointer (&self->title_binding, g_binding_unbind);
  g_clear_weak_pointer (&self->menu_page);
  g_clear_handle_id (&self->forced_reveal_id, g_source_remove);
  g_clear_handle_id (&self->save_size_id, g_source_remove);   /* it would find the window gone */
  G_OBJECT_CLASS (flick_window_parent_class)->dispose (object);
}

static void
flick_window_finalize (GObject *object)
{
  FlickWindow *self = FLICK_WINDOW (object);
  for (guint i = 0; i < G_N_ELEMENTS (self->plugin_menus); i++)
    g_clear_object (&self->plugin_menus[i]);
  g_clear_object (&self->header_menu);
  g_strfreev (self->env);
  g_free (self->cwd);
  G_OBJECT_CLASS (flick_window_parent_class)->finalize (object);
}

static void
flick_window_class_init (FlickWindowClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWindowClass *window_class = GTK_WINDOW_CLASS (klass);

  object_class->dispose = flick_window_dispose;
  object_class->finalize = flick_window_finalize;
  window_class->close_request = flick_window_close_request;

  signals[SIGNAL_ACTIVE_PANE] = g_signal_new ("active-pane-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                              0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_PANES] = g_signal_new ("panes-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

/* Restore Window Size: the active terminal's grid, once a resize settles,
 * from an ordinary window (not maximized, full screen or the dropdown). */
static gboolean
save_size (gpointer data)
{
  FlickWindow *self = data;
  GApplication *app = g_application_get_default ();
  GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
  GtkGhosttyTerminal *terminal = active_terminal (self);

  self->save_size_id = 0;
  /* Nor from the hidden window background mode keeps ready: nobody resized
   * it, and with a settings file the write could undo a change made to that
   * from outside at the same moment. */
  if (settings == NULL || terminal == NULL || self->overlay_content != NULL
      || !gtk_widget_get_mapped (GTK_WIDGET (self))
      || gtk_widget_has_css_class (GTK_WIDGET (self), "dropdown")
      || gtk_window_is_maximized (GTK_WINDOW (self)) || gtk_window_is_fullscreen (GTK_WINDOW (self)))
    return G_SOURCE_REMOVE;
  g_settings_set (settings, "window-size", "(uu)", gtk_ghostty_terminal_get_columns (terminal),
                  gtk_ghostty_terminal_get_rows (terminal));
  g_debug ("window size remembered: %ux%u", gtk_ghostty_terminal_get_columns (terminal),
           gtk_ghostty_terminal_get_rows (terminal));
  return G_SOURCE_REMOVE;
}

static void
on_resized (GtkWindow *window, GParamSpec *pspec, FlickWindow *self)
{
  g_clear_handle_id (&self->save_size_id, g_source_remove);
  self->save_size_id = g_timeout_add (500, save_size, self);
}

/* A click on the tab that is selected already would leave the focus on the
 * tab. Not a gesture: the tabs' own claims the click. */
static gboolean
on_tab_bar_event (GtkEventControllerLegacy *controller, GdkEvent *event, FlickWindow *self)
{
  AdwTabPage *page = adw_tab_view_get_selected_page (self->view);

  if (page != NULL && gdk_event_get_event_type (event) == GDK_BUTTON_RELEASE
      && gdk_button_event_get_button (event) == GDK_BUTTON_PRIMARY)
    flick_window_keep_focus (self, gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (controller)),
                              adw_tab_page_get_child (page));
  return GDK_EVENT_PROPAGATE;
}

static void
flick_window_init (FlickWindow *self)
{
  self->created = g_get_monotonic_time ();
  for (guint i = 0; i < G_N_ELEMENTS (self->plugin_menus); i++)
    self->plugin_menus[i] = g_menu_new ();
  self->header_menu = g_menu_new ();
  gtk_widget_add_css_class (GTK_WIDGET (self), "flick-window");
  gtk_window_set_title (GTK_WINDOW (self), "Flickterm");
  g_signal_connect (self, "notify::default-width", G_CALLBACK (on_resized), self);
  g_signal_connect (self, "notify::default-height", G_CALLBACK (on_resized), self);
  /* No default size: a new window takes its terminal's natural size, the
   * "default-columns" by "default-rows" grid (flick-pane.c), with the bars
   * and padding around it. Restored windows and the dropdown set theirs. */
  g_action_map_add_action_entries (G_ACTION_MAP (self), window_actions,
                                   G_N_ELEMENTS (window_actions), self);

  GtkWidget *new_tab = gtk_button_new_from_icon_name ("tab-new-symbolic");
  gtk_actionable_set_action_name (GTK_ACTIONABLE (new_tab), "win.new-tab");
  gtk_widget_set_tooltip_text (new_tab, _("New Tab"));

  GtkWidget *header = adw_header_bar_new ();
  self->header = ADW_HEADER_BAR (header);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), new_tab);
  self->start_buttons = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_visible (self->start_buttons, FALSE);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), self->start_buttons);
  self->restore_button = gtk_button_new_from_icon_name ("view-restore-symbolic");
  gtk_actionable_set_action_name (GTK_ACTIONABLE (self->restore_button), "win.unfullscreen");
  gtk_widget_set_tooltip_text (self->restore_button, _("Leave Fullscreen"));
  gtk_widget_set_visible (self->restore_button, FALSE);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), self->restore_button);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), build_menu_button (self));
  GtkWidget *left = build_panel_area (self, FLICKTERM_PANEL_LEFT, "sidebar-show-symbolic", _("Left Panel"));
  GtkWidget *right = build_panel_area (self, FLICKTERM_PANEL_RIGHT, "sidebar-show-right-symbolic", _("Right Panel"));
  GtkWidget *bottom = build_panel_area (self, FLICKTERM_PANEL_BOTTOM, "view-dual-symbolic", _("Bottom Panel"));
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), self->panels[FLICKTERM_PANEL_LEFT].toggle);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), self->panels[FLICKTERM_PANEL_RIGHT].toggle);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), self->panels[FLICKTERM_PANEL_BOTTOM].toggle);

  self->view = ADW_TAB_VIEW (adw_tab_view_new ());
  /* The shortcuts are flickterm's (flick-shortcuts.c), not AdwTabView's. */
  adw_tab_view_set_shortcuts (self->view, ADW_TAB_VIEW_SHORTCUT_NONE);
  g_signal_connect (self->view, "close-page", G_CALLBACK (on_close_page), self);
  g_signal_connect (self->view, "notify::selected-page", G_CALLBACK (on_selected_page), self);
  g_signal_connect (self->view, "notify::n-pages", G_CALLBACK (on_n_pages), self);
  g_signal_connect (self->view, "create-window", G_CALLBACK (on_create_window), self);
  g_signal_connect (self->view, "page-attached", G_CALLBACK (on_page_attached), self);
  g_signal_connect (self->view, "page-detached", G_CALLBACK (on_page_detached), self);
  g_signal_connect (self->view, "setup-menu", G_CALLBACK (on_setup_menu), self);
  {
    g_autoptr (GMenu) tab_menu = g_menu_new ();
    g_autoptr (GMenu) move = g_menu_new ();
    g_autoptr (GMenu) close = g_menu_new ();
    g_menu_append (move, _("Move _Left"), "win.tab-menu-move-left");
    g_menu_append (move, _("Move _Right"), "win.tab-menu-move-right");
    g_menu_append (move, _("Move to New _Window"), "win.tab-menu-to-window");
    g_menu_append (close, _("Close _Other Tabs"), "win.tab-menu-close-others");
    g_menu_append (close, _("_Close Tab"), "win.tab-menu-close");
    g_menu_append_section (tab_menu, NULL, G_MENU_MODEL (move));
    g_menu_append_section (tab_menu, NULL, G_MENU_MODEL (close));
    adw_tab_view_set_menu_model (self->view, G_MENU_MODEL (tab_menu));
  }

  AdwTabBar *bar = adw_tab_bar_new ();
  GtkEventController *tab_clicks = gtk_event_controller_legacy_new ();
  gtk_event_controller_set_propagation_phase (tab_clicks, GTK_PHASE_CAPTURE);
  g_signal_connect (tab_clicks, "event", G_CALLBACK (on_tab_bar_event), self);
  gtk_widget_add_controller (GTK_WIDGET (bar), tab_clicks);
  adw_tab_bar_set_view (bar, self->view);
  adw_tab_bar_set_autohide (bar, FALSE);   /* unless set otherwise: flick_window_new() */
  self->tab_bar = bar;
  /* The tabs have the titles: the header has one only without them. */
  g_object_bind_property (bar, "tabs-revealed", self->header, "show-title",
                          G_BINDING_SYNC_CREATE | G_BINDING_INVERT_BOOLEAN);

  GtkWidget *toolbar = adw_toolbar_view_new ();
  self->toolbar = ADW_TOOLBAR_VIEW (toolbar);
  /* Opaque bars: flat ones are see-through, so over a terminal (full screen,
   * content extended to the top edge) their icons vanish into it. Also what
   * libadwaita advises above an AdwTabView, and what Ptyxis does. */
  adw_toolbar_view_set_top_bar_style (self->toolbar, ADW_TOOLBAR_RAISED);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (toolbar), header);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (toolbar), GTK_WIDGET (bar));
  self->header_buttons = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_visible (self->header_buttons, FALSE);
  adw_header_bar_pack_end (self->header, self->header_buttons);
  self->plugin_bars = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  adw_toolbar_view_add_top_bar (self->toolbar, self->plugin_bars);
  /* Terminals in the middle; panels left, right and under them. */
  self->bottom_split = GTK_PANED (gtk_paned_new (GTK_ORIENTATION_VERTICAL));
  gtk_paned_set_start_child (self->bottom_split, GTK_WIDGET (self->view));
  gtk_paned_set_end_child (self->bottom_split, bottom);
  gtk_paned_set_shrink_end_child (self->bottom_split, FALSE);
  gtk_paned_set_resize_end_child (self->bottom_split, FALSE);
  gtk_widget_set_visible (bottom, FALSE);
  self->right_split = ADW_OVERLAY_SPLIT_VIEW (adw_overlay_split_view_new ());
  adw_overlay_split_view_set_sidebar_position (self->right_split, GTK_PACK_END);
  adw_overlay_split_view_set_sidebar (self->right_split, right);
  adw_overlay_split_view_set_content (self->right_split, GTK_WIDGET (self->bottom_split));
  adw_overlay_split_view_set_show_sidebar (self->right_split, FALSE);
  self->left_split = ADW_OVERLAY_SPLIT_VIEW (adw_overlay_split_view_new ());
  adw_overlay_split_view_set_sidebar (self->left_split, left);
  adw_overlay_split_view_set_content (self->left_split, GTK_WIDGET (self->right_split));
  adw_overlay_split_view_set_show_sidebar (self->left_split, FALSE);
  GtkWidget *content = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  self->banner = ADW_BANNER (adw_banner_new (""));
  adw_banner_set_use_markup (self->banner, FALSE);
  gtk_box_append (GTK_BOX (content), GTK_WIDGET (self->banner));
  gtk_widget_set_vexpand (GTK_WIDGET (self->left_split), TRUE);
  gtk_box_append (GTK_BOX (content), GTK_WIDGET (self->left_split));
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (toolbar), content);
  adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), toolbar);

  self->shortcuts = flick_shortcuts_add_controller (GTK_WIDGET (self));

  GtkEventController *motion = gtk_event_controller_motion_new ();
  gtk_event_controller_set_propagation_phase (motion, GTK_PHASE_CAPTURE);
  g_signal_connect (motion, "motion", G_CALLBACK (on_motion), self);
  g_signal_connect (motion, "enter", G_CALLBACK (on_motion), self);
  gtk_widget_add_controller (GTK_WIDGET (self), motion);
  g_signal_connect (self, "notify::fullscreened", G_CALLBACK (on_fullscreened), self);
  g_signal_connect (self, "notify::focus-widget", G_CALLBACK (on_focus_widget), self);
  g_signal_connect (self, "notify::is-active", G_CALLBACK (on_active), NULL);
  g_signal_connect (self, "notify::visible-dialog", G_CALLBACK (on_visible_dialog), NULL);
  g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self), "unfullscreen")),
                               FALSE);
  g_signal_connect (self, "realize", G_CALLBACK (on_realize), NULL);
}

FlickWindow *
flick_window_new (FlickApplication   *app,
                  const char * const *envp,
                  const char         *cwd)
{
  FlickWindow *self = g_object_new (FLICK_TYPE_WINDOW, "application", app, NULL);

  GSettings *settings = flick_application_get_settings (app);
  if (settings != NULL)
    {
      g_settings_bind (settings, "always-show-tab-bar", self->tab_bar, "autohide",
                       G_SETTINGS_BIND_GET | G_SETTINGS_BIND_INVERT_BOOLEAN);
      add_header_button (self, self->header_buttons, flick_theme_button_new (settings), "theme", _("Terminal Theme"));
      g_signal_connect_object (settings, "changed::hidden-header-buttons",
                               G_CALLBACK (update_header_buttons), self, G_CONNECT_SWAPPED);
    }

  self->env = g_strdupv ((char **) envp);
  self->cwd = g_strdup (cwd != NULL ? cwd : g_get_home_dir ());
  flick_plugins_attach (self);
  return self;
}

void
flick_window_note_request (FlickWindow *self)
{
  self->created = g_get_monotonic_time ();
  gtk_widget_add_css_class (GTK_WIDGET (self), "flick-window");
}

FlickPane *
flick_window_get_active_pane (FlickWindow *self)
{
  return active_pane (self);
}

/* The desktop's title buttons, on its sides, without minimize and maximize. */
static void
update_dropdown_buttons (FlickWindow *self)
{
  g_autofree char *layout = NULL;
  g_auto (GStrv) sides = NULL;
  g_autoptr (GString) ours = g_string_new (NULL);

  g_object_get (gtk_widget_get_settings (GTK_WIDGET (self)), "gtk-decoration-layout", &layout, NULL);
  sides = g_strsplit (layout != NULL ? layout : ":close", ":", 2);
  for (guint i = 0; sides[i] != NULL; i++)
    {
      g_auto (GStrv) buttons = g_strsplit (sides[i], ",", -1);
      const char *separator = "";
      if (i > 0)
        g_string_append_c (ours, ':');
      for (guint j = 0; buttons[j] != NULL; j++)
        if (!g_str_equal (buttons[j], "minimize") && !g_str_equal (buttons[j], "maximize"))
          {
            g_string_append_printf (ours, "%s%s", separator, buttons[j]);
            separator = ",";
          }
    }
  adw_header_bar_set_decoration_layout (self->header, ours->str);
}

void
flick_window_set_dropdown (FlickWindow *self)
{
  static const char * const actions[] = { "fullscreen", "toggle-fullscreen" };

  g_return_if_fail (FLICK_IS_WINDOW (self));

  self->dropdown = TRUE;
  gtk_widget_add_css_class (GTK_WIDGET (self), "dropdown");
  /* The menu leaves out what is disabled. */
  for (guint i = 0; i < G_N_ELEMENTS (actions); i++)
    g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self), actions[i])), FALSE);
  g_signal_connect_object (gtk_widget_get_settings (GTK_WIDGET (self)), "notify::gtk-decoration-layout",
                           G_CALLBACK (update_dropdown_buttons), self, G_CONNECT_SWAPPED);
  update_dropdown_buttons (self);
}

/* The slider: its child has its whole size, moved up by what is hidden. */
static void
slider_measure (GtkWidget *slider, GtkOrientation orientation, int for_size,
                int *minimum, int *natural, int *minimum_baseline, int *natural_baseline)
{
  gtk_widget_measure (gtk_widget_get_first_child (slider), orientation, for_size,
                      minimum, natural, minimum_baseline, natural_baseline);
  /* As high as asked for, not as high as the terminal would like: an
   * overlay would give it that. */
  if (orientation == GTK_ORIENTATION_VERTICAL)
    *natural = *minimum;
}

static void
slider_allocate (GtkWidget *slider, int width, int height, int baseline)
{
  FlickWindow *self = FLICK_WINDOW (gtk_widget_get_root (slider));
  int hidden = (int) (height * (1 - self->slide_part) + 0.5);
  GskTransform *transform = hidden > 0 ? gsk_transform_translate (NULL, &GRAPHENE_POINT_INIT (0, -hidden)) : NULL;

  gtk_widget_allocate (gtk_widget_get_first_child (slider), width, height, baseline, transform);
}

void
flick_window_allow_slide (FlickWindow *self)
{
  GtkWidget *content;

  g_return_if_fail (FLICK_IS_WINDOW (self));
  if (self->slider != NULL)
    return;
  content = g_object_ref (adw_application_window_get_content (ADW_APPLICATION_WINDOW (self)));
  adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), NULL);
  self->slider = adw_bin_new ();
  self->slide_part = 1;
  gtk_widget_set_layout_manager (self->slider, gtk_custom_layout_new (NULL, slider_measure, slider_allocate));
  gtk_widget_set_overflow (self->slider, GTK_OVERFLOW_HIDDEN);
  adw_bin_set_child (ADW_BIN (self->slider), content);
  g_object_unref (content);
  adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), self->slider);
}

gboolean
flick_window_can_slide (FlickWindow *self)
{
  return self->slider != NULL;
}

void
flick_window_set_slide (FlickWindow *self,
                        double       part)
{
  g_return_if_fail (FLICK_IS_WINDOW (self));

  if (self->slider == NULL || self->slide_part == part)
    return;
  self->slide_part = part;
  if (part < 1)
    gtk_widget_add_css_class (GTK_WIDGET (self), "sliding");
  else
    gtk_widget_remove_css_class (GTK_WIDGET (self), "sliding");
  gtk_widget_queue_allocate (self->slider);
}

/* The dropdown's overlay mode (Wayland without layer-shell): the window is
 * maximized and see-through, the terminals take the top @height pixels,
 * and only they take input: clicks below reach the windows underneath. */
static void
update_overlay_input (FlickWindow *self)
{
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (self));
  graphene_rect_t bounds;
  double dx = 0, dy = 0;
  cairo_rectangle_int_t area;
  cairo_region_t *region;

  if (surface == NULL || self->overlay_content == NULL
      || !gtk_widget_compute_bounds (self->overlay_content, GTK_WIDGET (self), &bounds))
    return;
  gtk_native_get_surface_transform (GTK_NATIVE (self), &dx, &dy);
  area.x = (int) (bounds.origin.x + dx);
  area.y = (int) (bounds.origin.y + dy);
  area.width = (int) bounds.size.width;
  area.height = (int) bounds.size.height;
  region = cairo_region_create_rectangle (&area);
  gdk_surface_set_input_region (surface, region);
  cairo_region_destroy (region);
  g_debug ("dropdown overlay: input %dx%d at %d,%d", area.width, area.height, area.x, area.y);
}

static gboolean
overlay_input_idle (gpointer data)
{
  update_overlay_input (data);
  return G_SOURCE_REMOVE;
}

/* After GTK's own allocation, which sets an input region of its own. */
static void
on_overlay_resized (GtkDrawingArea *spacer, int width, int height, FlickWindow *self)
{
  g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, overlay_input_idle, g_object_ref (self), g_object_unref);
}

static void
on_overlay_mapped (GtkWidget *widget, FlickWindow *self)
{
  g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, overlay_input_idle, g_object_ref (self), g_object_unref);
}

void
flick_window_set_overlay (FlickWindow *self,
                          int          height)
{
  g_return_if_fail (FLICK_IS_WINDOW (self));

  if (self->overlay_content == NULL)
    {
      GtkWidget *content;
      GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
      GtkWidget *spacer = gtk_drawing_area_new ();

      flick_window_allow_slide (self);
      content = g_object_ref (self->slider);
      adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), NULL);
      gtk_box_append (GTK_BOX (box), content);
      g_object_unref (content);
      gtk_widget_set_vexpand (content, FALSE);
      gtk_widget_set_vexpand (spacer, TRUE);
      gtk_widget_set_can_target (spacer, FALSE);
      gtk_box_append (GTK_BOX (box), spacer);
      adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), box);
      gtk_widget_add_css_class (GTK_WIDGET (self), "dropdown-overlay");
      g_signal_connect (spacer, "resize", G_CALLBACK (on_overlay_resized), self);
      g_signal_connect (self, "map", G_CALLBACK (on_overlay_mapped), self);
      self->overlay_content = content;
    }
  gtk_widget_set_size_request (self->overlay_content, -1, height);
  if (gtk_widget_get_mapped (GTK_WIDGET (self)))
    g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, overlay_input_idle, g_object_ref (self), g_object_unref);
}
