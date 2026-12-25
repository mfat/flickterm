/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-program.h"
#include "flick-plugin-host.h"
#include "flick-process.h"

#include <string.h>

/* A window samples its active pane once for all interested plugins. Only
 * registrations live across focus changes. Each attachment gets new action
 * names, so a delayed activation (e.g. from the palette) cannot be retargeted. */
typedef struct {
  FlickWindow *window;
  GPtrArray *watches;
  guint poll, render;
} Programs;

typedef struct {
  guint refs;
  FlicktermWindowAddin *addin;   /* cleared on unload */
  Programs *programs;
  char **names;
  char *title;
  FlicktermProgramCallback callback;
  gpointer data;
  GDestroyNotify destroy;
  GtkWidget *terminal;
  int pid;
  guint64 started;
  guint session;
  char *name;
  GPtrArray *commands;
} Watch;

typedef struct {
  Watch *watch;
  GSimpleAction *action;
  char *label, *icon, *keys;
  gboolean quick;
  FlicktermActionCallback callback;
  gpointer data;
  GDestroyNotify destroy;
} Command;

static guint next_session = 1;

static void
command_free (gpointer data)
{
  Command *command = data;
  GActionMap *map = G_ACTION_MAP (command->watch->programs->window);

  g_signal_handlers_disconnect_by_data (command->action, command);
  g_action_map_remove_action (map, g_action_get_name (G_ACTION (command->action)));
  g_object_unref (command->action);
  if (command->destroy != NULL)
    command->destroy (command->data);
  g_free (command->label);
  g_free (command->icon);
  g_free (command->keys);
  g_free (command);
}

static void
watch_unref (gpointer data)
{
  Watch *watch = data;
  if (--watch->refs != 0)
    return;
  g_ptr_array_unref (watch->commands);
  if (watch->destroy != NULL)
    watch->destroy (watch->data);
  g_strfreev (watch->names);
  g_free (watch->title);
  g_free (watch);
}

static void
programs_free (gpointer data)
{
  Programs *programs = data;
  g_clear_handle_id (&programs->poll, g_source_remove);
  g_clear_handle_id (&programs->render, g_source_remove);
  g_ptr_array_unref (programs->watches);
  g_free (programs);
}

static void
render (gpointer data)
{
  Programs *programs = data;
  g_autoptr (GMenu) menu = g_menu_new ();
  g_autoptr (GtkWidget) buttons = g_object_ref_sink (gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6));
  const char *title = NULL;
  gboolean with_keys = FALSE;

  programs->render = 0;
  for (guint i = 0; i < programs->watches->len; i++)
    {
      Watch *watch = programs->watches->pdata[i];
      for (guint j = 0; j < watch->commands->len; j++)
        with_keys |= ((Command *) watch->commands->pdata[j])->keys != NULL;
    }
  for (guint i = 0; i < programs->watches->len; i++)
    {
      Watch *watch = programs->watches->pdata[i];
      if (watch->commands->len == 0)
        continue;
      if (title == NULL)
        title = watch->title;
      g_autoptr (GMenu) section = g_menu_new ();
      for (guint j = 0; j < watch->commands->len; j++)
        {
          Command *cmd = watch->commands->pdata[j];
          GAction *action = G_ACTION (cmd->action);
          g_autofree char *name = g_strconcat ("win.", g_action_get_name (action), NULL);
          g_autoptr (GMenuItem) item = g_menu_item_new (cmd->label, name);
          if (cmd->keys != NULL)
            g_menu_item_set_attribute (item, "flick-keys", "s", cmd->keys);
          if (with_keys)
            g_menu_item_set_attribute (item, "custom", "s", name);   /* flick-window.c makes the row */
          g_menu_append_item (section, item);
          if (!cmd->quick)
            continue;
          GtkWidget *button = g_action_get_state_type (action) != NULL ? gtk_toggle_button_new () : gtk_button_new ();
          if (cmd->icon != NULL)
            {
              GtkWidget *content = adw_button_content_new ();
              adw_button_content_set_icon_name (ADW_BUTTON_CONTENT (content), cmd->icon);
              adw_button_content_set_label (ADW_BUTTON_CONTENT (content), cmd->label);
              gtk_button_set_child (GTK_BUTTON (button), content);
            }
          else
            gtk_button_set_label (GTK_BUTTON (button), cmd->label);
          gtk_widget_set_tooltip_text (button, cmd->keys);
          gtk_widget_add_css_class (button, "raised");
          gtk_widget_set_focus_on_click (button, FALSE);
          gtk_actionable_set_action_name (GTK_ACTIONABLE (button), name);
          gtk_box_append (GTK_BOX (buttons), button);
        }
      g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    }
  flick_window_set_program_controls (programs->window, title, title != NULL ? G_MENU_MODEL (menu) : NULL, buttons);
}

static void
queue_render (Programs *programs)
{
  if (programs->render == 0)
    programs->render = g_idle_add_once (render, programs);
}

static void
notify_watch (Watch *watch)
{
  g_autoptr (GObject) held = g_object_ref (G_OBJECT (watch->addin));
  FlicktermWindowAddin *before = flick_plugin_host_enter (watch->addin);
  watch->callback (watch->addin, watch->terminal, watch->pid, watch->session, watch->data);
  flick_plugin_host_enter (before);
}

static void
detach (Watch *watch)
{
  watch->session = 0;
  watch->pid = 0;
  g_clear_object (&watch->terminal);
  g_clear_pointer (&watch->name, g_free);
  if (watch->commands->len > 0)
    {
      g_ptr_array_set_size (watch->commands, 0);
      queue_render (watch->programs);
    }
}

static GtkWidget *
foreground (FlickWindow *window, int *pid, char **name, guint64 *started)
{
  FlickPane *pane = gtk_widget_get_mapped (GTK_WIDGET (window)) ? flick_window_get_active_pane (window) : NULL;

  *pid = flick_process_foreground (pane != NULL ? flick_pane_get_pty (pane) : NULL, name, started);
  return *pid > 0 ? GTK_WIDGET (flick_pane_get_terminal (pane)) : NULL;
}

static gboolean
matches (Watch *watch, GtkWidget *terminal, int pid, const char *name, guint64 started)
{
  return watch->session != 0 && terminal == watch->terminal && pid == watch->pid
         && started == watch->started && g_strcmp0 (name, watch->name) == 0;
}

static gboolean
watches_name (Watch *watch, const char *name)
{
  for (guint i = 0; watch->names[i] != NULL; i++)
    {
      if (g_str_equal (watch->names[i], name))
        return TRUE;
#ifdef __linux__
      /* The kernel keeps only the first 15 bytes of a name. */
      if (strlen (name) == 15 && g_str_has_prefix (watch->names[i], name))
        return TRUE;
#endif
    }
  return FALSE;
}

void
flick_program_refresh (FlickWindow *window)
{
  Programs *programs = g_object_get_data (G_OBJECT (window), "flick-programs");
  if (programs == NULL || programs->watches->len == 0)
    return;

  g_autoptr (FlickWindow) held = g_object_ref (window);
  g_autofree char *name = NULL;
  guint64 started;
  int pid;
  GtkWidget *current = foreground (window, &pid, &name, &started);
  g_autoptr (GtkWidget) terminal = current != NULL ? g_object_ref (current) : NULL;
  /* A callback can unload itself or another registration. */
  g_autoptr (GPtrArray) snapshot = g_ptr_array_new_with_free_func (watch_unref);
  for (guint i = 0; i < programs->watches->len; i++)
    {
      Watch *watch = programs->watches->pdata[i];
      watch->refs++;
      g_ptr_array_add (snapshot, watch);
    }
  for (guint i = 0; i < snapshot->len; i++)
    {
      Watch *watch = snapshot->pdata[i];
      if (watch->addin == NULL || matches (watch, terminal, pid, name, started))
        continue;
      if (watch->session != 0)
        {
          detach (watch);
          notify_watch (watch);
        }
      if (watch->addin == NULL || terminal == NULL || !watches_name (watch, name))
        continue;
      watch->terminal = g_object_ref (terminal);
      watch->name = g_strdup (name);
      watch->pid = pid;
      watch->started = started;
      watch->session = next_session++;
      notify_watch (watch);
    }
}

static gboolean
poll_program (gpointer data)
{
  flick_program_refresh (data);
  return G_SOURCE_CONTINUE;
}

static void
update_poll (Programs *programs)
{
  if (programs->watches->len == 0 || !gtk_widget_get_mapped (GTK_WIDGET (programs->window)))
    g_clear_handle_id (&programs->poll, g_source_remove);
  else if (programs->poll == 0)
    programs->poll = g_timeout_add (400, poll_program, programs->window);
}

static void
visibility_changed (GtkWidget *window, Programs *programs)
{
  update_poll (programs);
  flick_program_refresh (programs->window);
}

static void
placement_changed (FlickWindow *window)
{
  Programs *programs = g_object_get_data (G_OBJECT (window), "flick-programs");
  if (programs->watches->len != 0)
    queue_render (programs);
}

void
flick_program_watch (FlicktermWindowAddin *addin, const char * const *names, const char *title,
                     FlicktermProgramCallback callback, gpointer data, GDestroyNotify destroy)
{
  FlickWindow *window = FLICK_WINDOW (flickterm_window_addin_get_window (addin));
  Programs *programs = g_object_get_data (G_OBJECT (window), "flick-programs");

  if (programs == NULL)
    {
      GtkApplication *app = gtk_window_get_application (GTK_WINDOW (window));
      GSettings *settings = flick_application_get_settings (FLICK_APPLICATION (app));
      programs = g_new0 (Programs, 1);
      programs->window = window;
      programs->watches = g_ptr_array_new_with_free_func (watch_unref);
      g_object_set_data_full (G_OBJECT (window), "flick-programs", programs, programs_free);
      g_signal_connect (window, "map", G_CALLBACK (visibility_changed), programs);
      g_signal_connect (window, "unmap", G_CALLBACK (visibility_changed), programs);
      if (settings != NULL)
        g_signal_connect_object (settings, "changed::program-controls", G_CALLBACK (placement_changed), window,
                                 G_CONNECT_SWAPPED);
    }
  Watch *watch = g_new0 (Watch, 1);
  watch->refs = 1;
  watch->programs = programs;
  watch->addin = addin;
  watch->names = g_strdupv ((char **) names);
  watch->title = g_strdup (title);
  watch->callback = callback;
  watch->data = data;
  watch->destroy = destroy;
  watch->commands = g_ptr_array_new_with_free_func (command_free);
  g_ptr_array_add (programs->watches, watch);
  update_poll (programs);
}

void
flick_program_remove (FlickWindow *window, FlicktermWindowAddin *addin)
{
  Programs *programs = g_object_get_data (G_OBJECT (window), "flick-programs");
  if (programs == NULL)
    return;
  for (guint i = programs->watches->len; i > 0; i--)
    {
      Watch *watch = programs->watches->pdata[i - 1];
      if (watch->addin == addin)
        {
          watch->addin = NULL;
          detach (watch);
          g_ptr_array_remove_index (programs->watches, i - 1);
        }
    }
  update_poll (programs);
}

static void
activate (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  Command *command = data;
  Watch *watch = command->watch;
  g_autofree char *name = NULL;
  guint64 started;
  int pid;
  GtkWidget *terminal = foreground (watch->programs->window, &pid, &name, &started);

  if (!matches (watch, terminal, pid, name, started))
    return;
  g_autoptr (GObject) held = g_object_ref (G_OBJECT (watch->addin));
  FlicktermWindowAddin *before = flick_plugin_host_enter (watch->addin);
  command->callback (watch->addin, command->data);
  flick_plugin_host_enter (before);
}

GSimpleAction *
flick_program_add_command (FlicktermWindowAddin *addin, guint session, const char *label, const char *icon,
                           gboolean quick, gboolean toggle, FlicktermActionCallback callback,
                           gpointer data, GDestroyNotify destroy)
{
  GtkWindow *window = flickterm_window_addin_get_window (addin);
  Programs *programs = window != NULL ? g_object_get_data (G_OBJECT (window), "flick-programs") : NULL;

  for (guint i = 0; programs != NULL && session != 0 && i < programs->watches->len; i++)
    {
      Watch *watch = programs->watches->pdata[i];
      if (watch->addin != addin || watch->session != session)
        continue;
      g_autofree char *name = g_strdup_printf ("program.%u.%u", session, watch->commands->len);
      Command *command = g_new0 (Command, 1);
      command->watch = watch;
      command->action = toggle ? g_simple_action_new_stateful (name, NULL, g_variant_new_boolean (FALSE))
                               : g_simple_action_new (name, NULL);
      command->label = g_strdup (label);
      command->icon = g_strdup (icon);
      command->quick = quick;
      command->callback = callback;
      command->data = data;
      command->destroy = destroy;
      g_object_set_data_full (G_OBJECT (command->action), "flick-program-title",
                              g_strdup_printf ("%s — %s", watch->title, label), g_free);
      g_signal_connect (command->action, "activate", G_CALLBACK (activate), command);
      g_action_map_add_action (G_ACTION_MAP (window), G_ACTION (command->action));
      g_ptr_array_add (watch->commands, command);
      queue_render (programs);
      return command->action;
    }
  if (destroy != NULL)
    destroy (data);
  return NULL;
}

void
flick_program_set_command_keys (FlicktermWindowAddin *addin, GSimpleAction *action, const char *keys)
{
  GtkWindow *window = flickterm_window_addin_get_window (addin);
  Programs *programs = window != NULL ? g_object_get_data (G_OBJECT (window), "flick-programs") : NULL;

  for (guint i = 0; programs != NULL && i < programs->watches->len; i++)
    {
      Watch *watch = programs->watches->pdata[i];
      for (guint j = 0; watch->addin == addin && j < watch->commands->len; j++)
        {
          Command *command = watch->commands->pdata[j];
          if (command->action != action)
            continue;
          g_free (command->keys);
          command->keys = keys != NULL && *keys != '\0' ? g_strdup (keys) : NULL;
          /* For the palette. */
          g_object_set_data_full (G_OBJECT (action), "flick-program-keys", g_strdup (command->keys), g_free);
          queue_render (programs);
          return;
        }
    }
}
