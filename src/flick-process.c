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

/* What the shell runs, or 0; its name without ".exe". Git Bash runs a program
 * from a copy of itself: that one's program, then. */
static DWORD
child_of (DWORD shell, char **name)
{
  PROCESSENTRY32W entry = { .dwSize = sizeof entry };
  HANDLE snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
  g_autoptr (GArray) all = g_array_new (FALSE, FALSE, sizeof entry);
  const wchar_t *parent = L"";
  DWORD found = 0;
  const wchar_t *exe = NULL;

  *name = NULL;
  if (snapshot == INVALID_HANDLE_VALUE)
    return 0;
  for (BOOL more = Process32FirstW (snapshot, &entry); more; more = Process32NextW (snapshot, &entry))
    g_array_append_val (all, entry);
  CloseHandle (snapshot);
  for (guint i = 0; i < all->len; i++)
    if (g_array_index (all, PROCESSENTRY32W, i).th32ProcessID == shell)
      parent = g_array_index (all, PROCESSENTRY32W, i).szExeFile;
  for (int depth = 0; depth < 4; depth++)
    {
      const PROCESSENTRY32W *child = NULL;
      for (guint i = 0; i < all->len && child == NULL; i++)
        {
          const PROCESSENTRY32W *one = &g_array_index (all, PROCESSENTRY32W, i);
          if (one->th32ParentProcessID == shell && one->th32ProcessID != shell && !is_console_host (one->szExeFile))
            child = one;
        }
      if (child == NULL)
        break;
      found = shell = child->th32ProcessID;
      exe = child->szExeFile;
      if (_wcsicmp (exe, parent) != 0)
        break;
    }
  if (found != 0)
    *name = g_utf16_to_utf8 ((const gunichar2 *) exe, -1, NULL, NULL, NULL);
  gsize length = *name != NULL ? strlen (*name) : 0;
  if (length > 4 && g_ascii_strcasecmp (*name + length - 4, ".exe") == 0)
    (*name)[length - 4] = '\0';   /* "PING.EXE" -> "PING" */
  return found;
}

gboolean
flick_process_is_busy (GtkGhosttyPty *pty,
                       char         **program)
{
  DWORD shell = (DWORD) gtk_ghostty_pty_get_pid (pty);
  g_autofree char *name = NULL;
  gboolean busy = shell != 0 && gtk_ghostty_pty_is_running (pty) && child_of (shell, &name) != 0;

  if (program != NULL)
    *program = busy ? g_steal_pointer (&name) : NULL;
  return busy;
}

/* Windows has no call for another process's directory, but cmd.exe, which
 * does not report it, can be read: the process's block (PEB) has its
 * parameters at 0x20, and those the directory at 0x38. So on every 64-bit
 * Windows since Vista. PowerShell's stays where it was started. */
char *
flick_process_get_cwd (GtkGhosttyPty *pty)
{
#ifdef _WIN64
  typedef LONG (WINAPI *QueryProcess) (HANDLE, int, void *, ULONG, ULONG *);
  struct { void *status; char *peb; void *more[4]; } info = { 0 };   /* PROCESS_BASIC_INFORMATION */
  struct { USHORT length, size; char *text; } directory = { 0 };     /* UNICODE_STRING, in bytes */
  HMODULE ntdll = GetModuleHandleW (L"ntdll.dll");
  QueryProcess query = ntdll != NULL ? (QueryProcess) (void *) GetProcAddress (ntdll, "NtQueryInformationProcess") : NULL;
  DWORD pid = (DWORD) gtk_ghostty_pty_get_pid (pty);
  g_autofree gunichar2 *text = NULL;
  char *parameters = NULL, *path = NULL;
  SIZE_T got = 0;
  HANDLE process;

  if (query == NULL || pid == 0 || !gtk_ghostty_pty_is_running (pty))
    return NULL;
  process = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
  if (process == NULL)
    return NULL;
  if (query (process, 0, &info, sizeof info, NULL) == 0 && info.peb != NULL
      && ReadProcessMemory (process, info.peb + 0x20, &parameters, sizeof parameters, &got) && parameters != NULL
      && ReadProcessMemory (process, parameters + 0x38, &directory, sizeof directory, &got)
      && directory.length > 0 && directory.length % 2 == 0)
    {
      text = g_malloc0 (directory.length + 2);
      if (ReadProcessMemory (process, directory.text, text, directory.length, &got) && got == directory.length)
        path = g_utf16_to_utf8 (text, -1, NULL, NULL, NULL);
    }
  CloseHandle (process);

  /* It ends in a backslash; only a drive's own ("C:\\") keeps it. */
  gsize length = path != NULL ? strlen (path) : 0;
  if (length > 3 && path[length - 1] == '\\')
    path[length - 1] = '\0';
  if (path != NULL && !g_file_test (path, G_FILE_TEST_IS_DIR))
    g_clear_pointer (&path, g_free);
  return path;
#else
  return NULL;
#endif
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

int
flick_process_foreground (GtkGhosttyPty *pty, char **name, guint64 *started)
{
  *name = NULL;
  *started = 0;
#if defined(__linux__) || defined(__APPLE__)
  if (pty == NULL || flick_host_owns (pty))
    return 0;
  int pid = gtk_ghostty_pty_get_foreground_pid (pty);
  if (pid <= 0)
    return 0;
#ifdef __linux__
  g_autofree char *path = g_strdup_printf ("/proc/%d/stat", pid);
  g_autofree char *stat = NULL;
  if (!g_file_get_contents (path, &stat, NULL, NULL))
    return 0;
  /* Field 2 (comm) may itself contain spaces and parentheses. */
  char *first = strchr (stat, '('), *last = strrchr (stat, ')');
  if (first == NULL || last == NULL || last <= first || last[1] != ' ')
    return 0;
  const char *field = last + 2;
  for (int i = 3; i < 22; i++)
    {
      field = strchr (field, ' ');
      if (field == NULL)
        return 0;
      field++;
    }
  *started = g_ascii_strtoull (field, NULL, 10);
  *name = g_strndup (first + 1, last - first - 1);
#else
  struct proc_bsdinfo info;
  if (proc_pidinfo (pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) != sizeof info)
    return 0;
  *started = info.pbi_start_tvsec * G_USEC_PER_SEC + info.pbi_start_tvusec;
  *name = process_name (pid);
#endif
  if (*started != 0 && *name != NULL)
    return pid;
#elif defined(G_OS_WIN32)
  DWORD shell = pty != NULL ? (DWORD) gtk_ghostty_pty_get_pid (pty) : 0;
  if (shell == 0 || !gtk_ghostty_pty_is_running (pty))
    return 0;
  DWORD pid = child_of (shell, name);
  HANDLE process = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid != 0 ? pid : shell);
  FILETIME created = { 0 }, ended, kernel, user;
  if (process == NULL)
    return 0;
  if (GetProcessTimes (process, &created, &ended, &kernel, &user))
    *started = (guint64) created.dwHighDateTime << 32 | created.dwLowDateTime;
  if (pid == 0)
    {
      /* Nothing in it: itself, which can be a profile's ssh. */
      wchar_t path[1024];
      DWORD length = G_N_ELEMENTS (path);
      if (QueryFullProcessImageNameW (process, 0, path, &length))
        {
          g_autofree char *full = g_utf16_to_utf8 ((const gunichar2 *) path, -1, NULL, NULL, NULL);
          *name = full != NULL ? g_path_get_basename (full) : NULL;
          if (*name != NULL && g_str_has_suffix (*name, ".exe"))
            (*name)[strlen (*name) - 4] = '\0';
        }
      pid = shell;
    }
  CloseHandle (process);
  if (*started != 0 && *name != NULL)
    return (int) pid;
#endif
  return 0;
}
