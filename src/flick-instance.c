/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-instance.h"

#ifdef G_OS_UNIX

#include <gio/gunixsocketaddress.h>
#include <glib/gstdio.h>
#include <string.h>

/* Wire format, both ways little-endian: the launch sends a 4-byte length
 * and a serialized "(aaya{sv}a{sv})" (arguments, options, platform data, as
 * GApplicationCommandLine's properties take them); the instance answers
 * with a 4-byte exit status once it is done with the command line. */
#define MESSAGE_TYPE G_VARIANT_TYPE ("(aaya{sv}a{sv})")
#define MAX_MESSAGE (16 * 1024 * 1024)

gboolean
flick_instance_use_socket (void)
{
#ifdef __APPLE__
  return TRUE;
#else
  return g_strcmp0 (g_getenv ("FLICKTERM_SINGLE_INSTANCE"), "socket") == 0;
#endif
}

/* In the user's runtime directory (macOS: ~/Library/Caches; Linux:
 * $XDG_RUNTIME_DIR), private to the user. */
static char *
socket_path (const char *app_id)
{
  g_autofree char *name = g_strconcat (app_id, ".instance", NULL);
  return g_build_filename (g_get_user_runtime_dir (), name, NULL);
}

static gboolean
write_u32 (GOutputStream *out, guint32 value)
{
  guint32 le = GUINT32_TO_LE (value);
  return g_output_stream_write_all (out, &le, sizeof le, NULL, NULL, NULL);
}

gboolean
flick_instance_forward (const char *app_id,
                        GVariant   *arguments,
                        GVariant   *options,
                        GVariant   *platform_data,
                        int        *exit_status)
{
  g_autofree char *path = socket_path (app_id);
  g_autoptr (GSocketAddress) address = g_unix_socket_address_new (path);
  g_autoptr (GSocketClient) client = g_socket_client_new ();
  g_autoptr (GSocketConnection) connection = NULL;
  g_autoptr (GVariant) message = NULL;
  guint32 status = 1;

  connection = g_socket_client_connect (client, G_SOCKET_CONNECTABLE (address), NULL, NULL);
  if (connection == NULL)
    return FALSE;   /* nobody listening (or a stale socket): we are first */

  message = g_variant_ref_sink (g_variant_new ("(@aay@a{sv}@a{sv})", arguments, options, platform_data));
  GOutputStream *out = g_io_stream_get_output_stream (G_IO_STREAM (connection));
  GInputStream *in = g_io_stream_get_input_stream (G_IO_STREAM (connection));
  gsize size = g_variant_get_size (message);

  if (!write_u32 (out, (guint32) size)
      || !g_output_stream_write_all (out, g_variant_get_data (message), size, NULL, NULL, NULL))
    return FALSE;

  /* Blocks until the instance is done with the command line: for -e, until
   * the command has exited. */
  gsize got = 0;
  if (g_input_stream_read_all (in, &status, sizeof status, &got, NULL, NULL) && got == sizeof status)
    *exit_status = (int) GUINT32_FROM_LE (status);
  else
    *exit_status = 1;   /* the instance went away without answering */
  return TRUE;
}

/* A command line that came over the socket: "remote" to GApplication, as a
 * D-Bus one is, and it answers the waiting launch when done. */

#define FLICK_TYPE_SOCKET_COMMAND_LINE (flick_socket_command_line_get_type ())
G_DECLARE_FINAL_TYPE (FlickSocketCommandLine, flick_socket_command_line,
                      FLICK, SOCKET_COMMAND_LINE, GApplicationCommandLine)

struct _FlickSocketCommandLine
{
  GApplicationCommandLine parent_instance;
  GSocketConnection *connection;
};

G_DEFINE_FINAL_TYPE (FlickSocketCommandLine, flick_socket_command_line, G_TYPE_APPLICATION_COMMAND_LINE)

static void
flick_socket_command_line_done (GApplicationCommandLine *cmdline)
{
  FlickSocketCommandLine *self = FLICK_SOCKET_COMMAND_LINE (cmdline);

  if (self->connection == NULL)
    return;
  write_u32 (g_io_stream_get_output_stream (G_IO_STREAM (self->connection)),
             (guint32) g_application_command_line_get_exit_status (cmdline));
  g_io_stream_close (G_IO_STREAM (self->connection), NULL, NULL);
  g_clear_object (&self->connection);
}

static void
flick_socket_command_line_finalize (GObject *object)
{
  flick_socket_command_line_done (G_APPLICATION_COMMAND_LINE (object));
  G_OBJECT_CLASS (flick_socket_command_line_parent_class)->finalize (object);
}

static void
flick_socket_command_line_class_init (FlickSocketCommandLineClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = flick_socket_command_line_finalize;
  G_APPLICATION_COMMAND_LINE_CLASS (klass)->done = flick_socket_command_line_done;
}

static void
flick_socket_command_line_init (FlickSocketCommandLine *self)
{
}

/* The listening side. */

typedef struct {
  GApplication *app;
  FlickInstanceCommandLineFunc command_line;
} Listener;

typedef struct {
  Listener *listener;
  GSocketConnection *connection;
  guint32 size;
  guint8 *body;
} Incoming;

static void
incoming_free (Incoming *incoming)
{
  g_clear_object (&incoming->connection);
  g_free (incoming->body);
  g_free (incoming);
}

static void
on_body (GObject *source, GAsyncResult *result, gpointer data)
{
  Incoming *incoming = data;
  gsize got = 0;

  if (!g_input_stream_read_all_finish (G_INPUT_STREAM (source), result, &got, NULL) || got != incoming->size)
    {
      incoming_free (incoming);
      return;
    }

  g_autoptr (GVariant) message = g_variant_ref_sink (
    g_variant_new_from_data (MESSAGE_TYPE, incoming->body, incoming->size, FALSE, NULL, NULL));
  if (!g_variant_is_normal_form (message))
    {
      incoming_free (incoming);
      return;
    }
  g_autoptr (GVariant) arguments = g_variant_get_child_value (message, 0);
  g_autoptr (GVariant) options = g_variant_get_child_value (message, 1);
  g_autoptr (GVariant) platform_data = g_variant_get_child_value (message, 2);

  FlickSocketCommandLine *cmdline = g_object_new (FLICK_TYPE_SOCKET_COMMAND_LINE,
                                                  "arguments", arguments,
                                                  "options", options,
                                                  "platform-data", platform_data,
                                                  NULL);
  cmdline->connection = g_steal_pointer (&incoming->connection);

  g_application_hold (incoming->listener->app);
  int status = incoming->listener->command_line (incoming->listener->app, G_APPLICATION_COMMAND_LINE (cmdline));
  /* As GApplication does: the handler's return value is the status unless
   * something holding the command line sets another before releasing it. */
  if (status != 0)
    g_application_command_line_set_exit_status (G_APPLICATION_COMMAND_LINE (cmdline), status);
  g_object_unref (cmdline);
  g_application_release (incoming->listener->app);
  incoming_free (incoming);
}

static void
on_size (GObject *source, GAsyncResult *result, gpointer data)
{
  Incoming *incoming = data;
  gsize got = 0;

  if (!g_input_stream_read_all_finish (G_INPUT_STREAM (source), result, &got, NULL) || got != sizeof incoming->size)
    {
      incoming_free (incoming);
      return;
    }
  incoming->size = GUINT32_FROM_LE (incoming->size);
  if (incoming->size == 0 || incoming->size > MAX_MESSAGE)
    {
      incoming_free (incoming);
      return;
    }
  incoming->body = g_malloc (incoming->size);
  g_input_stream_read_all_async (G_INPUT_STREAM (source), incoming->body, incoming->size,
                                 G_PRIORITY_DEFAULT, NULL, on_body, incoming);
}

static gboolean
on_incoming (GSocketService *service, GSocketConnection *connection, GObject *source, gpointer data)
{
  Incoming *incoming = g_new0 (Incoming, 1);

  incoming->listener = data;
  incoming->connection = g_object_ref (connection);
  g_input_stream_read_all_async (g_io_stream_get_input_stream (G_IO_STREAM (connection)),
                                 &incoming->size, sizeof incoming->size,
                                 G_PRIORITY_DEFAULT, NULL, on_size, incoming);
  return TRUE;
}

GSocketService *
flick_instance_listen (const char                  *app_id,
                       GApplication                *app,
                       FlickInstanceCommandLineFunc command_line)
{
  g_autofree char *path = socket_path (app_id);
  g_autoptr (GSocketAddress) address = g_unix_socket_address_new (path);
  g_autoptr (GSocketService) service = g_socket_service_new ();
  g_autoptr (GError) error = NULL;

  g_mkdir_with_parents (g_get_user_runtime_dir (), 0700);
  if (!g_socket_listener_add_address (G_SOCKET_LISTENER (service), address, G_SOCKET_TYPE_STREAM,
                                      G_SOCKET_PROTOCOL_DEFAULT, NULL, NULL, &error))
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_ADDRESS_IN_USE))
        return NULL;
      /* Taken: by a stale socket an instance left when it crashed, or by
       * one that started since the forward failed. Only the first is ours
       * to replace. */
      g_autoptr (GSocketClient) client = g_socket_client_new ();
      g_autoptr (GSocketConnection) live = g_socket_client_connect (client, G_SOCKET_CONNECTABLE (address),
                                                                    NULL, NULL);
      if (live != NULL)
        return NULL;
      g_unlink (path);
      g_clear_error (&error);
      if (!g_socket_listener_add_address (G_SOCKET_LISTENER (service), address, G_SOCKET_TYPE_STREAM,
                                          G_SOCKET_PROTOCOL_DEFAULT, NULL, NULL, &error))
        return NULL;
    }

  Listener *listener = g_new0 (Listener, 1);
  listener->app = app;
  listener->command_line = command_line;
  g_signal_connect_data (service, "incoming", G_CALLBACK (on_incoming), listener,
                         (GClosureNotify) (void (*) (void)) g_free, 0);
  g_socket_service_start (service);
  return g_steal_pointer (&service);
}

void
flick_instance_unlisten (GSocketService *service,
                         const char     *app_id)
{
  g_autofree char *path = socket_path (app_id);

  g_socket_service_stop (service);
  g_socket_listener_close (G_SOCKET_LISTENER (service));
  g_unlink (path);
}

#else /* no Unix sockets in GIO here (Windows, which has the D-Bus handoff) */

gboolean
flick_instance_use_socket (void)
{
  return FALSE;
}

gboolean
flick_instance_forward (const char *app_id, GVariant *arguments, GVariant *options,
                        GVariant *platform_data, int *exit_status)
{
  return FALSE;
}

GSocketService *
flick_instance_listen (const char *app_id, GApplication *app, FlickInstanceCommandLineFunc command_line)
{
  return NULL;
}

void
flick_instance_unlisten (GSocketService *service, const char *app_id)
{
}

#endif
