/* SPDX-License-Identifier: GPL-3.0-or-later */
/* For tests/plugin_api.py: the plugin API from C. Prints as probe.py does.
 * It takes nothing back in unload(): flickterm has to. */
#include <string.h>

#include <libpeas.h>

#include "flickterm-plugin.h"

#define CONTRACT_TYPE_ADDIN (contract_addin_get_type ())
G_DECLARE_FINAL_TYPE (ContractAddin, contract_addin, CONTRACT, ADDIN, GObject)

struct _ContractAddin
{
  GObject parent_instance;
  GtkWidget *first, *split;
  GString *output;
  int step, waited, number, actions, exit_status;
  guint timer;
};

static int loads;

static void contract_addin_iface_init (FlicktermWindowAddinInterface *iface);

G_DEFINE_DYNAMIC_TYPE_EXTENDED (ContractAddin, contract_addin, G_TYPE_OBJECT, G_TYPE_FLAG_FINAL,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (FLICKTERM_TYPE_WINDOW_ADDIN, contract_addin_iface_init))

static void
on_action (FlicktermWindowAddin *addin, gpointer data)
{
  CONTRACT_ADDIN (addin)->actions += GPOINTER_TO_INT (data);
}

static void
on_output (FlicktermWindowAddin *addin, GtkWidget *terminal, GBytes *data, gpointer user_data)
{
  gsize size = 0;
  const char *bytes = g_bytes_get_data (data, &size);
  g_string_append_len (CONTRACT_ADDIN (addin)->output, bytes, (gssize) size);
}

/* Each step does something and says what to wait for. */
static gboolean
tick (gpointer data)
{
  ContractAddin *self = data;
  GtkWindow *window = flickterm_window_addin_get_window (FLICKTERM_WINDOW_ADDIN (self));
  const char *name = NULL;
  gboolean ok = FALSE;

  switch (self->step)
    {
    case 0:
      name = "the first terminal is reported";
      ok = self->first != NULL && self->first == flickterm_window_get_active_terminal (window);
      break;
    case 1:
      if (self->split == NULL)
        {
          const char *command[] = { "sh", "-c", "echo $PROBE; read line; exit 5", NULL };
          const char *environment[] = { "PROBE=from C", NULL };
          self->split = flickterm_window_open_terminal (window, FLICKTERM_PLACE_SPLIT_DOWN, command, NULL, environment, NULL);
          g_object_ref (self->split);
          flickterm_window_addin_watch_output (FLICKTERM_WINDOW_ADDIN (self), self->split, on_output, NULL, NULL);
        }
      name = "a split runs a command, and its output is seen";
      ok = strstr (self->output->str, "from C") != NULL;
      break;
    case 2:
      name = "text goes to a given terminal";
      ok = flickterm_terminal_run_command (self->split, "go");
      break;
    case 3:
      name = "which ends with its exit status";
      ok = self->exit_status == 5;
      break;
    case 4:
      name = "and is closed for good";
      ok = !flickterm_terminal_send_text (self->split, "x") && flickterm_terminal_get_window (self->split) == NULL;
      g_clear_object (&self->split);
      break;
    case 5:
      gtk_widget_activate_action (GTK_WIDGET (window), "win.plugin.contract.count", NULL);
      name = "an action runs, with its data";
      ok = self->actions >= 3;
      break;
    default:
      g_print ("probe done\n");
      self->timer = 0;
      return G_SOURCE_REMOVE;
    }
  if (!ok && self->waited++ < 200)
    return G_SOURCE_CONTINUE;
  g_print ("probe %s: %s\n", ok ? "ok" : "FAIL", name);
  self->step++;
  self->waited = 0;
  return G_SOURCE_CONTINUE;
}

static void
contract_addin_load (FlicktermWindowAddin *addin, GtkWindow *window)
{
  ContractAddin *self = CONTRACT_ADDIN (addin);

  self->number = ++loads;
  self->output = g_string_new (NULL);
  g_print ("probe load %d\n", self->number);
  flickterm_window_addin_add_panel (addin, gtk_label_new ("From C"), "Contract", NULL, FLICKTERM_PANEL_BOTTOM);
  flickterm_window_addin_add_tab (addin, gtk_label_new ("From C"), "Contract");
  flickterm_window_addin_add_action (addin, "count", "Count", NULL, on_action, GINT_TO_POINTER (3), NULL);
  flickterm_window_addin_add_menu_item (addin, FLICKTERM_MENU_MAIN, "Count", "count");
  if (self->number == 1)
    self->timer = g_timeout_add (50, tick, self);
}

static void
contract_addin_unload (FlicktermWindowAddin *addin, GtkWindow *window)
{
  ContractAddin *self = CONTRACT_ADDIN (addin);

  g_clear_handle_id (&self->timer, g_source_remove);
  g_print ("probe unload %d\n", self->number);
}

static void
contract_addin_terminal_added (FlicktermWindowAddin *addin, GtkWindow *window, GtkWidget *terminal)
{
  if (CONTRACT_ADDIN (addin)->first == NULL)
    CONTRACT_ADDIN (addin)->first = terminal;
}

static void
contract_addin_terminal_removed (FlicktermWindowAddin *addin, GtkWindow *window, GtkWidget *terminal)
{
  flickterm_terminal_get_exit_status (terminal, &CONTRACT_ADDIN (addin)->exit_status);
}

static void
contract_addin_iface_init (FlicktermWindowAddinInterface *iface)
{
  iface->load = contract_addin_load;
  iface->unload = contract_addin_unload;
  iface->terminal_added = contract_addin_terminal_added;
  iface->terminal_removed = contract_addin_terminal_removed;
}

static void
contract_addin_finalize (GObject *object)
{
  g_string_free (CONTRACT_ADDIN (object)->output, TRUE);
  g_clear_object (&CONTRACT_ADDIN (object)->split);
  G_OBJECT_CLASS (contract_addin_parent_class)->finalize (object);
}

static void contract_addin_class_init (ContractAddinClass *klass) { G_OBJECT_CLASS (klass)->finalize = contract_addin_finalize; }
static void contract_addin_class_finalize (ContractAddinClass *klass) {}
static void contract_addin_init (ContractAddin *self) {}

G_MODULE_EXPORT void
peas_register_types (PeasObjectModule *module)
{
  contract_addin_register_type (G_TYPE_MODULE (module));
  peas_object_module_register_extension_type (module, FLICKTERM_TYPE_WINDOW_ADDIN, CONTRACT_TYPE_ADDIN);
}
