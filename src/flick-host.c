/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-host.h"

#ifdef __linux__

#include <fcntl.h>
#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define FLATPAK_BUS "org.freedesktop.Flatpak"
#define FLATPAK_PATH "/org/freedesktop/Flatpak/Development"
#define FLATPAK_IFACE "org.freedesktop.Flatpak.Development"
#define WATCH_BUS 2   /* FLATPAK_HOST_COMMAND_FLAGS_WATCH_BUS: ends with our connection */
#define HOST_PID "flick-host-pid"

/* The host's idea of the user's shell, chosen on the host: the sandbox's
 * $SHELL is the runtime's. */
static const char *const user_shell[] = {
  "/bin/sh", "-c",
  "s=$(getent passwd \"$(id -un)\" | cut -d: -f7); s=${s:-${SHELL:-/bin/sh}}\n"
  /* A login shell if flickterm asked: flick_shell_make_login()'s list. */
  "l=${FLICKTERM_LOGIN_SHELL:+-l}; unset FLICKTERM_LOGIN_SHELL\n"
  "case \"${s##*/}\" in bash|zsh|fish|sh|dash|ksh|mksh|tcsh|csh|nu) ;; *) l= ;; esac\n"
  /* Shell integration, as src/flick-shell-integration.c sets it up, when
   * flickterm passed the scripts' directory (which the host sees). */
  "d=${FLICKTERM_SHELL_INTEGRATION-}; unset FLICKTERM_SHELL_INTEGRATION\n"
  "if [ -n \"$d\" ]; then case \"${s##*/}\" in\n"
  "  bash) export ENV=\"$d/bash/flickterm.bash\" FLICKTERM_BASH_INJECT=1; exec \"$s\" --posix $l ;;\n"
  "  zsh) export FLICKTERM_ZDOTDIR=\"${ZDOTDIR-}\" ZDOTDIR=\"$d/zsh\" ;;\n"
  "  fish) export FLICKTERM_XDG_DATA_DIRS=\"${XDG_DATA_DIRS-}\""
  " XDG_DATA_DIRS=\"$d:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}\" ;;\n"
  "esac; fi\n"
  "exec \"$s\" $l",
  NULL
};

static GDBusConnection *bus;
static GHashTable *by_pid;   /* host pid -> GtkGhosttyPty (weak) */

gboolean
flick_host_is_sandboxed (void)
{
  static int sandboxed = -1;

  if (sandboxed < 0)
    sandboxed = g_file_test ("/.flatpak-info", G_FILE_TEST_EXISTS);
  return sandboxed;
}

static void
on_host_command_exited (GDBusConnection *connection, const char *sender, const char *path,
                        const char *iface, const char *signal_name, GVariant *parameters, gpointer data)
{
  guint32 pid, wait_status;
  GtkGhosttyPty *pty;

  g_variant_get (parameters, "(uu)", &pid, &wait_status);
  pty = g_hash_table_lookup (by_pid, GUINT_TO_POINTER (pid));
  if (pty == NULL)
    return;
  g_hash_table_remove (by_pid, GUINT_TO_POINTER (pid));
  gtk_ghostty_pty_child_exited (pty, WIFEXITED (wait_status) ? WEXITSTATUS (wait_status)
                                     : WIFSIGNALED (wait_status) ? 128 + WTERMSIG (wait_status) : 1);
}

static void
on_pty_gone (gpointer data, GObject *where_it_was)
{
  g_hash_table_remove (by_pid, data);
}

static GDBusConnection *
get_bus (GError **error)
{
  if (bus == NULL)
    {
      bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, error);
      if (bus == NULL)
        return NULL;
      by_pid = g_hash_table_new (NULL, NULL);
      g_dbus_connection_signal_subscribe (bus, FLATPAK_BUS, FLATPAK_IFACE, "HostCommandExited",
                                          FLATPAK_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                          on_host_command_exited, NULL, NULL);
    }
  return bus;
}

GtkGhosttyPty *
flick_host_spawn (const char * const *argv,
                  const char * const *env,
                  const char         *cwd,
                  guint               columns,
                  guint               rows,
                  GError            **error)
{
  GDBusConnection *connection = get_bus (error);
  g_autoptr (GtkGhosttyPty) pty = NULL;
  g_autoptr (GUnixFDList) fds = NULL;
  g_autoptr (GVariant) reply = NULL;
  GVariantBuilder fd_map, env_map;
  int peer = -1;
  guint32 pid = 0;

  if (connection == NULL)
    return NULL;
  pty = gtk_ghostty_pty_open (columns, rows, &peer, error);
  if (pty == NULL)
    return NULL;

  /* The terminal side as the program's stdin, stdout and stderr; the host
   * side makes it the controlling terminal of the new session. */
  fds = g_unix_fd_list_new ();
  g_variant_builder_init (&fd_map, G_VARIANT_TYPE ("a{uh}"));
  for (guint32 i = 0; i < 3; i++)
    {
      int handle = g_unix_fd_list_append (fds, peer, error);
      if (handle < 0)
        {
          close (peer);
          g_variant_builder_clear (&fd_map);
          return NULL;
        }
      g_variant_builder_add (&fd_map, "{uh}", i, handle);
    }
  close (peer);   /* the list holds copies; ours would keep the terminal from ever closing */

  g_variant_builder_init (&env_map, G_VARIANT_TYPE ("a{ss}"));
  for (gsize i = 0; env != NULL && env[i] != NULL; i++)
    {
      g_auto (GStrv) pair = g_strsplit (env[i], "=", 2);
      if (pair[0] != NULL && pair[1] != NULL)
        g_variant_builder_add (&env_map, "{ss}", pair[0], pair[1]);
    }

  reply = g_dbus_connection_call_with_unix_fd_list_sync (
    connection, FLATPAK_BUS, FLATPAK_PATH, FLATPAK_IFACE, "HostCommand",
    g_variant_new ("(^ay^aay@a{uh}@a{ss}u)", cwd != NULL ? cwd : g_get_home_dir (),
                   argv != NULL && argv[0] != NULL ? argv : user_shell,
                   g_variant_builder_end (&fd_map), g_variant_builder_end (&env_map), (guint32) WATCH_BUS),
    G_VARIANT_TYPE ("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, fds, NULL, NULL, error);
  if (reply == NULL)
    return NULL;

  g_variant_get (reply, "(u)", &pid);
  /* Not gtk_ghostty_pty_set_pid(): a host pid is not ours to signal. */
  g_object_set_data (G_OBJECT (pty), HOST_PID, GUINT_TO_POINTER (pid));
  g_hash_table_insert (by_pid, GUINT_TO_POINTER (pid), pty);
  g_object_weak_ref (G_OBJECT (pty), on_pty_gone, GUINT_TO_POINTER (pid));
  return g_steal_pointer (&pty);
}

/* What the host knows about a host program's terminal, which the sandbox
 * cannot see (its own pid namespace and /proc): asked by running this on
 * the host with the shell's host pid. The 6th field after the command name
 * in /proc/PID/stat is the terminal's foreground process group (tpgid);
 * the name can hold spaces and ")", hence the last ") ". */
static const char inspect_script[] =
  "p=$1\n"
  "stat=$(cat /proc/$p/stat 2>/dev/null) || exit 1\n"
  "set -- ${stat##*) }\n"
  "fg=$6\n"
  "echo \"fg=$fg\"\n"
  "[ \"$fg\" -gt 0 ] 2>/dev/null && echo \"comm=$(cat /proc/$fg/comm 2>/dev/null)\" || fg=$p\n"
  "echo \"cwd=$(readlink /proc/$fg/cwd 2>/dev/null || readlink /proc/$p/cwd 2>/dev/null)\"\n";

#define INSPECT_TIMEOUT_MS 1000

gboolean
flick_host_inspect (GtkGhosttyPty *pty,
                    gboolean      *busy,
                    char         **program,
                    char         **cwd)
{
  guint32 pid = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (pty), HOST_PID));
  g_autoptr (GUnixFDList) fds = NULL;
  g_autoptr (GVariant) reply = NULL;
  g_autofree char *pid_arg = NULL;
  g_autoptr (GString) out = g_string_new (NULL);
  GVariantBuilder fd_map, env_map;
  int pipe_fds[2];
  gint64 deadline;

  if (busy != NULL)
    *busy = FALSE;
  if (program != NULL)
    *program = NULL;
  if (cwd != NULL)
    *cwd = NULL;
  if (bus == NULL || pid == 0 || !gtk_ghostty_pty_is_running (pty) || !g_unix_open_pipe (pipe_fds, FD_CLOEXEC, NULL))
    return FALSE;

  fds = g_unix_fd_list_new ();
  g_variant_builder_init (&fd_map, G_VARIANT_TYPE ("a{uh}"));
  g_variant_builder_add (&fd_map, "{uh}", (guint32) 1, g_unix_fd_list_append (fds, pipe_fds[1], NULL));
  close (pipe_fds[1]);
  g_variant_builder_init (&env_map, G_VARIANT_TYPE ("a{ss}"));
  pid_arg = g_strdup_printf ("%u", pid);
  const char *argv[] = { "/bin/sh", "-c", inspect_script, "flickterm-inspect", pid_arg, NULL };

  reply = g_dbus_connection_call_with_unix_fd_list_sync (
    bus, FLATPAK_BUS, FLATPAK_PATH, FLATPAK_IFACE, "HostCommand",
    g_variant_new ("(^ay^aay@a{uh}@a{ss}u)", "/", argv, g_variant_builder_end (&fd_map),
                   g_variant_builder_end (&env_map), (guint32) WATCH_BUS),
    G_VARIANT_TYPE ("(u)"), G_DBUS_CALL_FLAGS_NONE, INSPECT_TIMEOUT_MS, fds, NULL, NULL, NULL);
  g_clear_object (&fds);   /* our copy of the write end: EOF comes when the script's goes */
  if (reply == NULL)
    {
      close (pipe_fds[0]);
      return FALSE;
    }

  /* Read to EOF, but never hold the window up for long. */
  deadline = g_get_monotonic_time () + INSPECT_TIMEOUT_MS * 1000;
  for (;;)
    {
      GPollFD poll_fd = { pipe_fds[0], G_IO_IN | G_IO_HUP, 0 };
      int left = (int) ((deadline - g_get_monotonic_time ()) / 1000);
      char buffer[512];
      gssize n;

      if (left <= 0 || g_poll (&poll_fd, 1, left) <= 0)
        break;
      n = read (pipe_fds[0], buffer, sizeof buffer);
      if (n <= 0)
        break;
      g_string_append_len (out, buffer, n);
    }
  close (pipe_fds[0]);

  long foreground = 0;
  g_auto (GStrv) lines = g_strsplit (out->str, "\n", -1);
  for (char **line = lines; *line != NULL; line++)
    {
      if (g_str_has_prefix (*line, "fg="))
        foreground = strtol (*line + 3, NULL, 10);
      else if (g_str_has_prefix (*line, "comm=") && program != NULL && (*line)[5] != '\0')
        *program = g_strdup (*line + 5);
      else if (g_str_has_prefix (*line, "cwd=") && cwd != NULL && (*line)[4] == '/')
        *cwd = g_strdup (*line + 4);
    }
  /* The shell leads its session, so its process group is its pid. */
  if (busy != NULL)
    *busy = foreground > 0 && foreground != (long) pid;
  if (busy != NULL && !*busy && program != NULL)
    g_clear_pointer (program, g_free);
  return foreground > 0 || (cwd != NULL && *cwd != NULL);
}

gboolean
flick_host_owns (GtkGhosttyPty *pty)
{
  return g_object_get_data (G_OBJECT (pty), HOST_PID) != NULL;
}

void
flick_host_terminate (GtkGhosttyPty *pty)
{
  guint32 pid = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (pty), HOST_PID));

  if (bus == NULL || pid == 0 || !gtk_ghostty_pty_is_running (pty))
    return;
  g_dbus_connection_call (bus, FLATPAK_BUS, FLATPAK_PATH, FLATPAK_IFACE, "HostCommandSignal",
                          g_variant_new ("(uub)", pid, (guint32) SIGHUP, TRUE),
                          NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

#else /* Flatpak is Linux only */

gboolean
flick_host_is_sandboxed (void)
{
  return FALSE;
}

GtkGhosttyPty *
flick_host_spawn (const char * const *argv, const char * const *env, const char *cwd,
                  guint columns, guint rows, GError **error)
{
  g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "no Flatpak here");
  return NULL;
}

gboolean
flick_host_owns (GtkGhosttyPty *pty)
{
  return FALSE;
}

gboolean
flick_host_inspect (GtkGhosttyPty *pty, gboolean *busy, char **program, char **cwd)
{
  return FALSE;
}

void
flick_host_terminate (GtkGhosttyPty *pty)
{
}

#endif
