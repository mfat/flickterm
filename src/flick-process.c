/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-host.h"
#include "flick-process.h"

#include <string.h>

#ifdef G_OS_WIN32
# include <windows.h>
# include <tlhelp32.h>
#endif
#ifdef __APPLE__
# include <libproc.h>
#endif

#ifdef G_OS_WIN32

/* Children that belong to the pseudo console itself, not to the user. */
static gboolean
is_console_host (const wchar_t *exe)
{
  return _wcsicmp (exe, L"conhost.exe") == 0 || _wcsicmp (exe, L"OpenConsole.exe") == 0;
}

gboolean
flick_process_is_busy (GtkGhosttyPty *pty,
                       char         **program)
{
  DWORD shell = (DWORD) gtk_ghostty_pty_get_pid (pty);
  PROCESSENTRY32W entry = { .dwSize = sizeof entry };
  gboolean busy = FALSE;
  HANDLE snapshot;

  if (program != NULL)
    *program = NULL;
  if (shell == 0 || !gtk_ghostty_pty_is_running (pty))
    return FALSE;

  snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE)
    return FALSE;
  for (BOOL more = Process32FirstW (snapshot, &entry); more && !busy;
       more = Process32NextW (snapshot, &entry))
    {
      if (entry.th32ParentProcessID != shell || is_console_host (entry.szExeFile))
        continue;
      busy = TRUE;
      if (program != NULL)
        {
          char *name = g_utf16_to_utf8 ((const gunichar2 *) entry.szExeFile, -1, NULL, NULL, NULL);
          gsize length = name != NULL ? strlen (name) : 0;
          if (length > 4 && g_ascii_strcasecmp (name + length - 4, ".exe") == 0)
            name[length - 4] = '\0';   /* "PING.EXE" -> "PING" */
          *program = name;
        }
    }
  CloseHandle (snapshot);
  return busy;
}

char *
flick_process_get_cwd (GtkGhosttyPty *pty)
{
  return NULL;  /* another process's directory is not readable on Windows */
}

#else /* POSIX */

static char *
process_name (int pid)
{
#if defined(__linux__)
  g_autofree char *path = g_strdup_printf ("/proc/%d/comm", pid);
  char *comm = NULL;

  if (g_file_get_contents (path, &comm, NULL, NULL))
    g_strchomp (comm);
  return comm;
#elif defined(__APPLE__)
  char name[2 * MAXCOMLEN] = { 0 };
  return proc_name (pid, name, sizeof name) > 0 ? g_strdup (name) : NULL;
#else
  return NULL;
#endif
}

gboolean
flick_process_is_busy (GtkGhosttyPty *pty,
                       char         **program)
{
  /* A Flatpak host program: its processes are the host's to see. */
  if (flick_host_owns (pty))
    {
      gboolean busy = FALSE;
      flick_host_inspect (pty, &busy, program, NULL);
      return busy;
    }

  int foreground = gtk_ghostty_pty_get_foreground_pid (pty);
  gboolean busy = foreground > 0 && foreground != gtk_ghostty_pty_get_pid (pty);

  if (program != NULL)
    *program = busy ? process_name (foreground) : NULL;
  return busy;
}

char *
flick_process_get_cwd (GtkGhosttyPty *pty)
{
  if (flick_host_owns (pty))
    {
      char *cwd = NULL;
      flick_host_inspect (pty, NULL, NULL, &cwd);
      return cwd;
    }

  int pid = gtk_ghostty_pty_get_foreground_pid (pty);

  if (pid <= 0)
    pid = gtk_ghostty_pty_get_pid (pty);
  if (pid <= 0)
    return NULL;
#if defined(__linux__)
  g_autofree char *link = g_strdup_printf ("/proc/%d/cwd", pid);
  return g_file_read_link (link, NULL);
#elif defined(__APPLE__)
  struct proc_vnodepathinfo info;
  if (proc_pidinfo (pid, PROC_PIDVNODEPATHINFO, 0, &info, sizeof info) == sizeof info)
    return g_strdup (info.pvi_cdir.vip_path);
  return NULL;
#else
  return NULL;
#endif
}

#endif
