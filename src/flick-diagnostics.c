/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sigaltstack and SA_*: hidden by strict C11. */
#ifndef _WIN32
# define _DEFAULT_SOURCE 1
# define _DARWIN_C_SOURCE 1
#endif

#include "flick-diagnostics.h"

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <signal.h>
#include <string.h>
#include <time.h>

#ifdef G_OS_WIN32
# include <io.h>
# include <windows.h>
#else
# include <pthread.h>
# include <unistd.h>
# if defined(__APPLE__) || defined(__GLIBC__)
#  include <execinfo.h>
#  define HAVE_BACKTRACE 1
# endif
#endif

#if defined(__SANITIZE_ADDRESS__)
# define SANITIZED 1
#elif defined(__has_feature)
# if __has_feature(address_sanitizer)
#  define SANITIZED 1
# endif
#endif

#ifndef O_CLOEXEC
# define O_CLOEXEC 0
#endif
#ifndef O_BINARY
# define O_BINARY 0
#endif

#define RECORD_MAX (128 * 1024)      /* then a new file; the last one is kept too */
#define MESSAGE_MAX 400              /* bytes of one message */
#define MESSAGES_MAX 200             /* in one run */
#define FRAMES 48

static int record = -1;              /* the file */

/* ---------------------------------------------- writing */

/* A line is "@<unix time> <pid> <text>". Only calls that are allowed in a
 * signal handler. */
static void
put (const char *text, gsize length)
{
  while (length > 0)
    {
      int n = (int) write (record, text, length);
      if (n <= 0)
        return;
      text += n;
      length -= (gsize) n;
    }
}

static char *
put_number (char *end, guint64 number)
{
  do
    *--end = (char) ('0' + number % 10);
  while ((number /= 10) != 0);
  return end;
}

static void
put_line (const char *text)
{
  char line[64 + MESSAGE_MAX + 112], *start = line + 64, *at = start;
  gsize length = MIN (strlen (text), sizeof line - 65);

  if (record < 0)
    return;
#ifdef G_OS_WIN32
  guint64 pid = GetCurrentProcessId ();
#else
  guint64 pid = (guint64) getpid ();
#endif
  *--at = ' ';
  at = put_number (at, pid);
  *--at = ' ';
  at = put_number (at, (guint64) time (NULL));
  *--at = '@';
  memcpy (start, text, length);
  start[length] = '\n';
  put (at, (gsize) (start + length + 1 - at));   /* at once: other threads write too */
}

/* ---------------------------------------------- warnings */

static GMutex lock;                  /* early, last, repeats, messages */
static GPtrArray *early;             /* before the record was open */
static char *last;
static guint repeats, messages;

static void
note_repeats (void)
{
  if (repeats > 0)
    {
      g_autofree char *line = g_strdup_printf ("(%u more times)", repeats);
      put_line (line);
    }
  repeats = 0;
}

static GLogWriterOutput
write_log (GLogLevelFlags level, const GLogField *fields, gsize n_fields, gpointer data)
{
  const char *domain = NULL, *message = NULL;

  for (gsize i = 0; i < n_fields; i++)
    if (g_str_equal (fields[i].key, "GLIB_DOMAIN"))
      domain = fields[i].value;
    else if (g_str_equal (fields[i].key, "MESSAGE") && fields[i].length < 0)
      message = fields[i].value;

  if (message != NULL && (level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING)
                          || (level & G_LOG_LEVEL_MESSAGE && g_strcmp0 (domain, "flickterm") == 0)))
    {
      const char *kind = level & G_LOG_LEVEL_ERROR ? "error" : level & G_LOG_LEVEL_CRITICAL ? "critical"
                         : level & G_LOG_LEVEL_WARNING ? "warning" : "message";
      g_autofree char *line = g_strdup_printf ("%s: %s: %.*s", kind, domain != NULL ? domain : "-", MESSAGE_MAX, message);
      g_strdelimit (line, "\r\n", ' ');   /* one line each */

      g_mutex_lock (&lock);
      if (g_strcmp0 (line, last) == 0)
        repeats++;
      else if (messages < MESSAGES_MAX)
        {
          messages++;
          if (record >= 0)
            {
              note_repeats ();
              put_line (line);
            }
          else
            {
              if (early == NULL)
                early = g_ptr_array_new_with_free_func (g_free);
              g_ptr_array_add (early, g_strdup (line));
            }
          g_free (last);
          last = g_steal_pointer (&line);
        }
      g_mutex_unlock (&lock);
    }
  return g_log_writer_default (level, fields, n_fields, data);
}

void
flick_diagnostics_init (void)
{
  g_log_set_writer_func (write_log, NULL, NULL);
}

/* ---------------------------------------------- crashes */

#ifdef G_OS_WIN32

static LPTOP_LEVEL_EXCEPTION_FILTER next_filter;

static void
put_hex (guint64 number)
{
  char text[18], *at = text + sizeof text;
  do
    *--at = "0123456789abcdef"[number % 16];
  while ((number /= 16) != 0);
  *--at = 'x';
  put ("0", 1);
  put (at, (gsize) (text + sizeof text - at));
}

/* The module an address is in, and how far into it. */
static void
put_address (void *address)
{
  HMODULE module = NULL;
  char path[MAX_PATH] = "?";
  const char *name;

  if (GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (const char *) address, &module))
    GetModuleFileNameA (module, path, sizeof path - 1);
  name = strrchr (path, '\\');
  name = name != NULL ? name + 1 : path;
  put ("  ", 2);
  put (name, strlen (name));
  put ("+", 1);
  put_hex ((guint64) ((char *) address - (char *) module));
  put ("\n", 1);
}

static LONG WINAPI
on_crash (EXCEPTION_POINTERS *info)
{
  void *frames[FRAMES];
  USHORT n = CaptureStackBackTrace (0, FRAMES, frames, NULL);

  put_line ("crashed");
  put ("  exception ", 12);
  put_hex (info->ExceptionRecord->ExceptionCode);
  put ("\n", 1);
  put_address (info->ExceptionRecord->ExceptionAddress);
  put ("  from\n", 7);
  for (USHORT i = 0; i < n; i++)
    put_address (frames[i]);
  return next_filter != NULL ? next_filter (info) : EXCEPTION_CONTINUE_SEARCH;
}

static void
catch_crashes (void)
{
  next_filter = SetUnhandledExceptionFilter (on_crash);
}

static void
put_main_thread (void)
{
}

#else /* POSIX */

static pthread_t main_thread;
static gboolean can_ask;             /* SIGUSR2 is ours */

static void
put_backtrace (void)
{
#ifdef HAVE_BACKTRACE
  void *frames[FRAMES];
  int n = backtrace (frames, FRAMES);
  backtrace_symbols_fd (frames, n, record);
#endif
}

G_GNUC_UNUSED static void   /* unused in a sanitizer build */
on_crash (int number)
{
  /* The flag set for this signal (SA_RESETHAND) gives the system's own crash
   * report its turn: it sees the signal again. */
  char text[] = "crashed: signal 00";
  text[sizeof text - 3] = (char) ('0' + number / 10 % 10);
  text[sizeof text - 2] = (char) ('0' + number % 10);
  put_line (text);
  put_backtrace ();
  raise (number);
}

static void
on_asked (int number)
{
  int saved = errno;
  put_backtrace ();
  errno = saved;
}

static void
catch_crashes (void)
{
#ifndef SANITIZED   /* it reports crashes itself */
  static const int crashes[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
  static char room[64 * 1024];       /* a stack to report a stack overflow on */
  stack_t stack = { .ss_sp = room, .ss_size = sizeof room };
  struct sigaction action = { .sa_handler = on_crash, .sa_flags = (int) (SA_RESETHAND | SA_ONSTACK) }, old;

  sigaltstack (&stack, NULL);
  sigemptyset (&action.sa_mask);
  for (gsize i = 0; i < G_N_ELEMENTS (crashes); i++)
    if (sigaction (crashes[i], NULL, &old) == 0 && old.sa_handler == SIG_DFL)
      sigaction (crashes[i], &action, NULL);
#endif
#ifdef HAVE_BACKTRACE
  struct sigaction ask = { .sa_handler = on_asked, .sa_flags = SA_RESTART }, before;
  void *frame;

  backtrace (&frame, 1);   /* it loads a library the first time: not in a handler */
  main_thread = pthread_self ();
  sigemptyset (&ask.sa_mask);
  can_ask = sigaction (SIGUSR2, NULL, &before) == 0 && before.sa_handler == SIG_DFL
            && sigaction (SIGUSR2, &ask, NULL) == 0;
#endif
}

/* Where the main thread is, by itself: it writes that from a signal. */
static void
put_main_thread (void)
{
  if (can_ask)
    pthread_kill (main_thread, SIGUSR2);
}

#endif

/* ---------------------------------------------- freezes */

/* The main loop says now and then that it still runs, and that drawing gets
 * its turn; a thread looks whether it did. */
static guint beat_ms = 3000, frozen_ms = 8000;
static GMutex beat_lock;
static GCond beat_changed;
static gint64 beat, drawn;           /* when, last; 0: not being watched */
static guint beat_source, drawn_source;
static GThread *watcher;

static gboolean
on_drawn (gpointer data)
{
  g_mutex_lock (&beat_lock);
  drawn = g_get_monotonic_time ();
  drawn_source = 0;
  g_mutex_unlock (&beat_lock);
  return G_SOURCE_REMOVE;
}

static gboolean
on_beat (gpointer data)
{
  g_mutex_lock (&beat_lock);
  beat = g_get_monotonic_time ();
  if (drawn_source == 0)
    drawn_source = g_idle_add_full (GDK_PRIORITY_REDRAW, on_drawn, NULL, NULL);
  g_mutex_unlock (&beat_lock);
  return G_SOURCE_CONTINUE;
}

static gpointer
watch (gpointer data)
{
  gint64 frozen_since = 0, looked = g_get_monotonic_time ();

  g_mutex_lock (&beat_lock);
  for (;;)
    {
      gint64 now;
      if (beat == 0)
        {
          frozen_since = 0;
          g_cond_wait (&beat_changed, &beat_lock);
          looked = g_get_monotonic_time ();
          continue;
        }
      g_cond_wait_until (&beat_changed, &beat_lock, g_get_monotonic_time () + beat_ms * G_GINT64_CONSTANT (1000));
      now = g_get_monotonic_time ();
      if (beat == 0)
        continue;
      if (now - looked > 2 * beat_ms * G_GINT64_CONSTANT (1000))
        {
          /* This thread slept too, so the computer did: that time does not
           * count. What passed before does, or a busy computer's short
           * pauses would hide a freeze. */
          gint64 slept = now - looked - beat_ms * G_GINT64_CONSTANT (1000);
          beat = MIN (beat + slept, now);
          drawn = MIN (drawn + slept, now);
          if (frozen_since != 0)
            frozen_since += slept;
        }
      looked = now;

      gint64 oldest = MIN (beat, drawn);
      if (frozen_since == 0 && now - oldest > frozen_ms * G_GINT64_CONSTANT (1000))
        {
          frozen_since = oldest;
          /* By whether it still says so, not by which is older: it can stop
           * between the two. */
          put_line (now - beat > 2 * beat_ms * G_GINT64_CONSTANT (1000) ? "not responding"
                                                                       : "responding, but too busy to draw");
          put_main_thread ();
        }
      else if (frozen_since != 0 && now - oldest <= frozen_ms * G_GINT64_CONSTANT (1000))
        {
          g_autofree char *line = g_strdup_printf ("well again after %d s", (int) ((oldest - frozen_since) / G_USEC_PER_SEC));
          put_line (line);
          frozen_since = 0;
        }
    }
  return NULL;
}

void
flick_diagnostics_set_patience (guint each_ms, guint most_ms)
{
  beat_ms = each_ms;
  frozen_ms = most_ms;
}

void
flick_diagnostics_watch (gboolean on)
{
  if (record < 0 || on == (beat_source != 0))
    return;
  g_mutex_lock (&beat_lock);
  beat = drawn = on ? g_get_monotonic_time () : 0;
  if (!on)
    {
      g_clear_handle_id (&beat_source, g_source_remove);
      g_clear_handle_id (&drawn_source, g_source_remove);
    }
  g_cond_signal (&beat_changed);
  g_mutex_unlock (&beat_lock);
  if (!on)
    return;
  beat_source = g_timeout_add (beat_ms, on_beat, NULL);
  if (watcher == NULL)
    watcher = g_thread_new ("diagnostics", watch, NULL);
}

/* ---------------------------------------------- the record */

static char *
record_path (const char *name)
{
  return g_build_filename (g_get_user_state_dir (), "flickterm", name, NULL);
}

void
flick_diagnostics_start (const char *version)
{
  g_autofree char *path = record_path ("diagnostics.log");
  g_autofree char *older = record_path ("diagnostics-old.log");
  g_autofree char *dir = g_path_get_dirname (path);
  g_autofree char *line = g_strdup_printf ("started, version %s", version);
  GStatBuf info;

  if (record >= 0 || g_mkdir_with_parents (dir, 0700) != 0)
    return;
  if (g_stat (path, &info) == 0 && info.st_size > RECORD_MAX)
    g_rename (path, older);
  record = g_open (path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_BINARY, 0600);
  if (record < 0)
    return;
  g_mutex_lock (&lock);
  put_line (line);
  for (guint i = 0; early != NULL && i < early->len; i++)
    put_line (early->pdata[i]);
  g_clear_pointer (&early, g_ptr_array_unref);
  note_repeats ();
  g_mutex_unlock (&lock);
  catch_crashes ();
}

void
flick_diagnostics_stop (void)
{
  flick_diagnostics_watch (FALSE);
  g_mutex_lock (&lock);
  note_repeats ();
  put_line ("closed");
  g_mutex_unlock (&lock);
}

/* ---------------------------------------------- reading it */

static gboolean
is_alive (int pid)
{
#ifdef G_OS_WIN32
  DWORD code = 0;
  HANDLE process = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) pid);
  gboolean alive = process != NULL && GetExitCodeProcess (process, &code) && code == STILL_ACTIVE;
  if (process != NULL)
    CloseHandle (process);
  return alive;
#else
  return kill (pid, 0) == 0 || errno == EPERM;
#endif
}

static void
describe_lost (GString *text, int pid)
{
  g_string_append_printf (text, "(%d ended without closing: forced to quit, or the computer went off)\n", pid);
}

char *
flick_diagnostics_describe (const char *contents, gboolean (*alive) (int pid))
{
  GString *text = g_string_new (NULL);
  g_auto (GStrv) lines = g_strsplit (contents, "\n", -1);
  g_autoptr (GHashTable) running = g_hash_table_new (NULL, NULL);
  GHashTableIter iter;
  gpointer pid;

  for (char **line = lines; *line != NULL; line++)
    {
      char *end = NULL;
      gint64 when;

      if (**line == '\0')
        continue;
      if (**line != '@' || (when = g_ascii_strtoll (*line + 1, &end, 10)) <= 0 || *end != ' ')
        {
          g_string_append_printf (text, "%s\n", *line);
          continue;
        }
      int one = (int) g_ascii_strtoll (end + 1, &end, 10);
      const char *what = *end == ' ' ? end + 1 : end;
      g_autoptr (GDateTime) time = g_date_time_new_from_unix_local (when);
      g_autofree char *shown = time != NULL ? g_date_time_format (time, "%Y-%m-%d %H:%M:%S") : g_strdup ("?");

      if (g_str_has_prefix (what, "started"))
        {
          if (!g_hash_table_add (running, GINT_TO_POINTER (one)))
            describe_lost (text, one);   /* the number was used again */
        }
      else if (g_str_equal (what, "closed") || g_str_has_prefix (what, "crashed"))
        g_hash_table_remove (running, GINT_TO_POINTER (one));
      g_string_append_printf (text, "%s [%d] %s\n", shown, one, what);
    }
  g_hash_table_iter_init (&iter, running);
  while (g_hash_table_iter_next (&iter, &pid, NULL))
    if (!alive (GPOINTER_TO_INT (pid)))
      describe_lost (text, GPOINTER_TO_INT (pid));
  return g_string_free (text, FALSE);
}

char *
flick_diagnostics_events (gsize max)
{
  static const char * const names[] = { "diagnostics-old.log", "diagnostics.log" };
  g_autoptr (GString) all = g_string_new (NULL);

  g_mutex_lock (&lock);
  if (record >= 0)
    note_repeats ();
  g_mutex_unlock (&lock);
  for (gsize i = 0; i < G_N_ELEMENTS (names); i++)
    {
      g_autofree char *path = record_path (names[i]);
      g_autofree char *contents = NULL;
      if (g_file_get_contents (path, &contents, NULL, NULL))
        g_string_append (all, contents);
    }
  g_autofree char *valid = g_utf8_make_valid (all->str, (gssize) all->len);
  g_autofree char *text = flick_diagnostics_describe (valid, is_alive);
  gsize length = strlen (text);
  if (length <= max)
    return g_steal_pointer (&text);
  const char *from = strchr (text + length - max, '\n');
  return g_strconcat ("(older ones left out)\n", from != NULL ? from + 1 : "", NULL);
}

/* @what replaced where @pattern (made with its escaped form) finds it. */
static void
replace (GString *text, const char *pattern, const char *what, const char *with)
{
  g_autofree char *escaped = g_regex_escape_string (what, -1);
  g_autofree char *full = g_strdup_printf (pattern, escaped);
  g_autoptr (GRegex) regex = g_regex_new (full, G_REGEX_CASELESS, 0, NULL);
  g_autofree char *result = regex != NULL ? g_regex_replace_literal (regex, text->str, -1, 0, with, 0, NULL) : NULL;

  if (result != NULL)
    g_string_assign (text, result);
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
static void
replace_folder (GString *text, const char *folder, const char *separator)
{
  g_autoptr (GString) form = g_string_new (folder);

  /* Written with this separator: "/", "\\", or either as in a JSON file. */
  g_string_replace (form, "\\", "/", 0);
  g_string_replace (form, "/", separator, 0);
  replace (text, "%s(?![\\w.-])", form->str, "~");
}

static void
replace_name (GString *text, const char *name, const char *with)
{
  /* Too short or too common a name would only make the text unreadable. */
  if (name != NULL && strlen (name) >= 3 && !g_str_equal (name, "root") && !g_str_equal (name, "localhost")
      && g_ascii_strcasecmp (name, "flickterm") != 0)
    replace (text, "(?<!\\w)%s(?!\\w)", name, with);
}
#pragma GCC diagnostic pop

char *
flick_diagnostics_redact (const char *text, const char *home, const char *user, const char *host)
{
  GString *out = g_string_new (text);
  g_auto (GStrv) parts = g_strsplit (host != NULL ? host : "", ".", 2);

  if (home != NULL && strlen (home) > 1)
    {
      replace_folder (out, home, "/");
      replace_folder (out, home, "\\/");
      replace_folder (out, home, "\\");
      replace_folder (out, home, "\\\\");
    }
  replace_name (out, user, "(user)");
  replace_name (out, host, "(computer)");
  replace_name (out, parts[0], "(computer)");
  return g_string_free (out, FALSE);
}
