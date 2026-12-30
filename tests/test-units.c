/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Profiles and how a shell is started. No display needed. */
#include <glib/gstdio.h>

#include "flick-diagnostics.h"
#include "flick-link.h"
#include "flick-path.h"
#include "flick-profile.h"
#include "flick-shell-integration.h"
#include "flick-shortcuts.h"
#include "flick-version.h"

static void
test_version_of_release (void)
{
  g_autofree char *url = flick_version_redirect ("HTTP/2 302\r\nserver: x\r\n"
                                                 "Location: https://github.com/a/b/releases/tag/v0.1.20\r\n\r\n");
  g_autofree char *version = flick_version_of_release (url);

  g_assert_cmpstr (version, ==, "0.1.20");
  g_assert_null (flick_version_redirect ("HTTP/2 200\r\n\r\n"));
  /* No release yet, and what is not a version. */
  g_assert_null (flick_version_of_release ("https://github.com/a/b/releases"));
  g_assert_null (flick_version_of_release ("https://github.com/a/b/releases/tag/v1.2-rc1"));
  g_assert_null (flick_version_of_release ("https://github.com/a/b/releases/tag/v1.2\n"));
  g_assert_null (flick_version_of_release ("https://github.com/a/b/releases/tag/v"));
}

static void
test_version_is_newer (void)
{
  g_assert_true (flick_version_is_newer ("0.1.20", "0.1.19"));
  g_assert_true (flick_version_is_newer ("0.1.10", "0.1.9"));
  g_assert_true (flick_version_is_newer ("0.2", "0.1.19"));
  g_assert_true (flick_version_is_newer ("0.2.1", "0.2"));
  g_assert_false (flick_version_is_newer ("0.2.0", "0.2"));
  g_assert_false (flick_version_is_newer ("0.1.20", "0.1.20"));
  g_assert_false (flick_version_is_newer ("0.1.19", "0.1.20"));
  g_assert_false (flick_version_is_newer ("", "0.1.20"));
  g_assert_false (flick_version_is_newer ("new", "0.1.20"));
}

/* A Mac's shortcuts: each is one, none is there twice, and what is Ctrl+Shift
 * elsewhere, as shells want plain Ctrl, is Command. */
static void
test_shortcuts_for_macos (void)
{
  g_autoptr (GHashTable) taken = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  gsize n = 0;
  const FlickShortcut *all = flick_shortcuts_table (&n);

  for (gsize i = 0; i < n; i++)
    {
      g_autofree char *accels = flick_shortcuts_for_macos (all[i].action, all[i].accels);
      g_auto (GStrv) each = g_strsplit (accels, "|", -1);
      for (char **accel = each; *accel != NULL && **accel != '\0'; accel++)
        {
          guint key = 0;
          GdkModifierType mods = 0;
          g_assert_true (gtk_accelerator_parse (*accel, &key, &mods));
          g_assert_cmpuint (key, !=, 0);
          if ((mods & GDK_CONTROL_MASK) && !(mods & GDK_META_MASK) && key != GDK_KEY_Tab && key != GDK_KEY_ISO_Left_Tab
              && key != GDK_KEY_Page_Up && key != GDK_KEY_Page_Down)
            g_error ("%s has %s on a Mac", all[i].action, *accel);
          g_autofree char *name = gtk_accelerator_name (gdk_keyval_to_lower (key), mods);
          if (g_hash_table_contains (taken, name))
            g_error ("%s is there twice, also for %s", name, all[i].action);
          g_hash_table_add (taken, g_steal_pointer (&name));
        }
    }
  g_autofree char *plugin = flick_shortcuts_for_macos ("win.plugin.x.y", "<Control><Shift>l|F9");
  g_assert_cmpstr (plugin, ==, "<Meta><Shift>l|F9");
}

static gboolean
only_30_runs (int pid)
{
  return pid == 30;
}

static void
test_diagnostics_describe (void)
{
  g_autofree char *text = flick_diagnostics_describe (
    "@1798306249 10 started, version 1\n@1798306250 10 closed\n"
    "@1798306251 20 started, version 1\n"
    "@1798306252 30 started, version 1\n"
    "@1798306253 40 started, version 1\n@1798306254 40 crashed: signal 11\nflickterm(+0x12)[0x34]\n"
    "@1798306255 50 started, version 1\n@1798306256 50 started, version 1\n@1798306257 50 closed\n"
    "@\n@x\n@1\n@1 2\nhalf a li", only_30_runs);

  g_assert_nonnull (strstr (text, "[10] closed\n"));
  g_assert_null (strstr (text, "(10 ended"));
  g_assert_nonnull (strstr (text, "(20 ended without closing"));
  g_assert_null (strstr (text, "(30 ended"));
  g_assert_nonnull (strstr (text, "[40] crashed: signal 11\nflickterm(+0x12)[0x34]\n"));
  g_assert_null (strstr (text, "(40 ended"));
  g_assert_nonnull (strstr (text, "(50 ended without closing"));   /* the first of the two */
  g_assert_nonnull (strstr (text, "half a li"));
}

static void
test_diagnostics_redact (void)
{
  g_autofree char *text = flick_diagnostics_redact ("/home/ann/x /home/anna/y /home/ann ann@box.lan box Ann's annex boxes",
                                                    "/home/ann", "ann", "box.lan");
  g_assert_cmpstr (text, ==, "~/x /home/anna/y ~ (user)@(computer) (computer) (user)'s annex boxes");
  g_autofree char *windows = flick_diagnostics_redact ("C:\\Users\\Ann B\\x C:/Users/Ann B/x \"C:\\\\Users\\\\Ann B\\\\x\"",
                                                       "C:\\Users\\Ann B", "Ann B", NULL);
  g_assert_cmpstr (windows, ==, "~\\x ~/x \"~\\\\x\"");
  g_autofree char *same = flick_diagnostics_redact ("root at localhost, al", "/", "al", "localhost");
  g_assert_cmpstr (same, ==, "root at localhost, al");
}

static gboolean
stop_loop (gpointer loop)
{
  g_main_loop_quit (loop);
  return G_SOURCE_REMOVE;
}

static void
run_for (guint ms)
{
  g_autoptr (GMainLoop) loop = g_main_loop_new (NULL, FALSE);
  g_timeout_add (ms, stop_loop, loop);
  g_main_loop_run (loop);
}

static gboolean
busy (gpointer data)
{
  g_usleep (1000);
  return G_SOURCE_CONTINUE;
}

static gboolean
stand_still (gpointer data)
{
  g_usleep (1500 * 1000);
  return G_SOURCE_REMOVE;
}

/* What the record says once it says @text: the watcher is a thread. */
static char *
events_with (const char *text)
{
  for (int i = 0; i < 100; i++)
    {
      g_autofree char *events = flick_diagnostics_events (G_MAXSIZE);
      if (strstr (events, text) != NULL)
        return g_steal_pointer (&events);
      run_for (50);
    }
  g_error ("the record does not say “%s”", text);
}

static void
test_diagnostics_freeze (void)
{
  flick_diagnostics_set_patience (100, 700);
  flick_diagnostics_start ("test");
  flick_diagnostics_watch (TRUE);
  run_for (1200);
  g_autofree char *quiet = flick_diagnostics_events (G_MAXSIZE);
  g_assert_nonnull (strstr (quiet, "started, version test"));
  g_assert_null (strstr (quiet, "not responding"));
  g_assert_null (strstr (quiet, "too busy"));

  g_usleep (1500 * 1000);   /* the main loop stands still */
  g_autofree char *frozen = events_with ("well again");
  g_assert_nonnull (strstr (frozen, "not responding"));
  g_assert_null (strstr (frozen, "too busy"));

  /* Again, before the drawing that follows a beat. */
  g_timeout_add_full (GDK_PRIORITY_REDRAW - 1, 250, stand_still, NULL, NULL);
  run_for (2500);
  g_autofree char *again = flick_diagnostics_events (G_MAXSIZE);
  g_assert_null (strstr (again, "too busy"));

  /* It runs, but nothing is drawn: as with a program that prints for ever. */
  guint source = g_idle_add_full (G_PRIORITY_DEFAULT, busy, NULL, NULL);
  g_autofree char *starved = events_with ("too busy to draw");
  g_source_remove (source);
  flick_diagnostics_stop ();
  g_autofree char *end = events_with ("closed");
  g_assert_null (strstr (end, "ended without closing"));
}

static void
test_profile_round_trip (void)
{
  g_autoptr (GSettings) settings = g_settings_new ("io.github.mfat.flickterm");   /* the memory backend */
  g_autoptr (GPtrArray) profiles = g_ptr_array_new_with_free_func ((GDestroyNotify) flick_profile_free);
  FlickProfile *work = flick_profile_new ("Work");

  g_assert_cmpint (work->login_shell, ==, FLICK_LOGIN_SHELL_DEFAULT);
  g_free (work->command);
  work->command = g_strdup ("htop -d 5");
  work->login_shell = !FLICK_LOGIN_SHELL_DEFAULT;
  g_ptr_array_add (profiles, work);
  g_ptr_array_add (profiles, flick_profile_new ("Zweites “Profil”"));
  flick_profiles_save (settings, profiles);

  g_autoptr (GPtrArray) loaded = flick_profiles_load (settings);
  g_assert_cmpuint (loaded->len, ==, 2);
  g_autoptr (FlickProfile) by_name = flick_profiles_find (settings, "Work");
  g_autoptr (FlickProfile) by_id = flick_profiles_find (settings, work->id);
  g_assert_cmpstr (by_name->id, ==, work->id);
  g_assert_cmpstr (by_id->command, ==, "htop -d 5");
  g_assert_cmpint (by_id->login_shell, ==, !FLICK_LOGIN_SHELL_DEFAULT);
  g_assert_null (flick_profiles_find (settings, "nobody"));
  g_assert_null (flick_profiles_default (settings));
  g_settings_set_string (settings, "default-profile", work->id);
  g_autoptr (FlickProfile) chosen = flick_profiles_default (settings);
  g_assert_cmpstr (chosen->name, ==, "Work");
}

/* Settings from an older version have fewer keys; one without an id is no
 * profile. */
static void
test_profile_from_older_settings (void)
{
  g_autoptr (GSettings) settings = g_settings_new ("io.github.mfat.flickterm");

  g_settings_set_value (settings, "profiles",
                        g_variant_new_parsed ("[{'id': <'a'>, 'name': <'Old'>}, {'name': <'No id'>}]"));
  g_autoptr (GPtrArray) loaded = flick_profiles_load (settings);
  g_assert_cmpuint (loaded->len, ==, 1);
  const FlickProfile *old = loaded->pdata[0];
  g_assert_cmpstr (old->command, ==, "");
  g_assert_cmpint (old->login_shell, ==, FLICK_LOGIN_SHELL_DEFAULT);
}

static void
test_windows_paths (void)
{
  static const char * const paths[][2] = {
    { "C:\\Users\\me", "C:\\Users\\me" }, { "c:/Users/me", "C:\\Users\\me" }, { "C:", "C:\\" },
    { "/c/Users/me", "C:\\Users\\me" }, { "\\c\\Users\\me", "C:\\Users\\me" }, { "/d", "D:\\" }, { "/d/", "D:\\" },
    { "/cygdrive/c/x", "C:\\x" }, { "/mnt/c/x y", "C:\\x y" },
    { "/home/me", NULL }, { "/mnt/data/x", NULL }, { "/cc/x", NULL }, { "/", NULL }, { "", NULL }, { "c:x", NULL },
    { "\\\\server\\share", NULL },
  };

  for (gsize i = 0; i < G_N_ELEMENTS (paths); i++)
    {
      g_autofree char *windows = flick_path_to_windows (paths[i][0]);
      g_assert_cmpstr (windows, ==, paths[i][1]);
    }
  g_assert_null (flick_path_to_windows (NULL));
}

static void
test_cd_input (void)
{
  static const struct { const char *argv[4], *path, *input; } cases[] = {
    { { "/bin/bash" }, "/a b", "\x05 \x15" "cd '/a b'\r" },
    { { "zsh", "-l" }, "/it's", "\x05 \x15" "cd '/it'\\''s'\r" },
    { { "/bin/bash", "--rcfile" }, "/$(x)", "\x05 \x15" "cd '/$(x)'\r" },
    { { "C:\\Program Files\\Git\\bin\\bash.exe", "--login", "-i" }, "C:\\x y", "\x05 \x15" "cd 'C:\\x y'\r" },
    { { "C:\\Windows\\system32\\cmd.exe" }, "D:\\x & y", "\x1b" "cd /d \"D:\\x & y\"\r" },
    { { "PowerShell.exe" }, "C:\\it's", "\x1b" "Set-Location -LiteralPath 'C:\\it''s'\r" },
    { { "pwsh" }, "/it\u2019s", "\x1b" "Set-Location -LiteralPath '/it\u2019\u2019s'\r" },
    { { "cmd.exe" }, "C:\\%PATH%", NULL }, { { "cmd.exe", "/c", "dir" }, "C:\\", NULL },
    { { "sh", "-c", "read x" }, "/", NULL }, { { "sh", "-ic", "x" }, "/", NULL }, { { "bash", "script" }, "/", NULL },
    { { "htop" }, "/", NULL }, { { "ssh", "host" }, "/", NULL }, { { NULL }, "/", NULL },
    { { "bash" }, "/a\nb", NULL }, { { "bash" }, "/a\x1b", NULL }, { { "bash" }, "/\xff", NULL }, { { "bash" }, "", NULL },
  };

  for (gsize i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *input = flick_path_cd_input (cases[i].argv, cases[i].path);
      g_assert_cmpstr (input, ==, cases[i].input);
    }
}

static void
test_profile_argv (void)
{
  g_autoptr (FlickProfile) p = flick_profile_new ("x");

  g_assert_null (flick_profile_argv (p));   /* the user's shell */
  g_free (p->command);
  p->command = g_strdup ("sh -c 'echo \"a b\"'");
  g_auto (GStrv) argv = flick_profile_argv (p);
  g_assert_cmpstrv (argv, ((const char *[]) { "sh", "-c", "echo \"a b\"", NULL }));
  g_free (p->command);
  p->command = g_strdup ("sh -c 'not closed");
  g_assert_null (flick_profile_argv (p));
}

static void
check_login (const char *shell, gboolean expected)
{
  g_auto (GStrv) argv = g_strdupv ((char *[]) { (char *) shell, NULL });

  flick_shell_make_login (&argv);
  g_assert_cmpstr (argv[0], ==, shell);
  g_assert_cmpstr (argv[1], ==, expected ? "-l" : NULL);
}

static void
test_login_shells (void)
{
  check_login ("/bin/zsh", TRUE);
  check_login ("/usr/bin/bash", TRUE);
  check_login ("fish", TRUE);
  check_login ("/usr/bin/elvish", FALSE);   /* not known to take -l */
}

static void
test_integration (void)
{
  const char *dir = flick_shell_integration_dir ();
  g_assert_nonnull (dir);

  /* bash: long options first, and what was there kept. */
  g_auto (GStrv) bash = g_strdupv ((char *[]) { "/usr/bin/bash", "-l", NULL });
  g_auto (GStrv) env = g_strdupv ((char *[]) { "HOME=/h", NULL });
  g_autofree char *script = g_build_filename (dir, "bash", "flickterm.bash", NULL);
  g_assert_true (flick_shell_integration_apply (&bash, &env));
  g_assert_cmpstrv (bash, ((const char *[]) { "/usr/bin/bash", "--posix", "-l", NULL }));
  g_assert_cmpstr (g_environ_getenv (env, "ENV"), ==, script);
  g_assert_true (g_file_test (script, G_FILE_TEST_IS_REGULAR));

  /* zsh: the user's ZDOTDIR is passed on. */
  g_auto (GStrv) zsh = g_strdupv ((char *[]) { "/bin/zsh", NULL });
  g_auto (GStrv) zenv = g_strdupv ((char *[]) { "ZDOTDIR=/mine", NULL });
  g_assert_true (flick_shell_integration_apply (&zsh, &zenv));
  g_assert_cmpstr (zsh[1], ==, NULL);
  g_assert_cmpstr (g_environ_getenv (zenv, "FLICKTERM_ZDOTDIR"), ==, "/mine");
  g_assert_cmpstr (g_environ_getenv (zenv, "ZDOTDIR"), !=, "/mine");

  /* A shell it does not know is left alone. */
  g_auto (GStrv) other = g_strdupv ((char *[]) { "/bin/dash", NULL });
  g_auto (GStrv) oenv = g_strdupv ((char *[]) { "HOME=/h", NULL });
  g_assert_false (flick_shell_integration_apply (&other, &oenv));
  g_assert_cmpstr (other[1], ==, NULL);
  g_assert_cmpstr (oenv[1], ==, NULL);

#ifdef __APPLE__
  /* Apple's bash has no $ENV start-up. */
  g_auto (GStrv) apple = g_strdupv ((char *[]) { "/bin/bash", "-l", NULL });
  g_assert_false (flick_shell_integration_apply (&apple, &oenv));
  g_assert_cmpstrv (apple, ((const char *[]) { "/bin/bash", "-l", NULL }));
#endif
}

static void
test_path_as_word (void)
{
#ifdef G_OS_WIN32
  static const char * const cases[][2] = { { "C:\\a.txt", "C:\\a.txt" }, { "C:\\a b", "\"C:\\a b\"" } };
#else
  static const char * const cases[][2] = {
    { "/srv/a-b_1.txt", "/srv/a-b_1.txt" }, { "/a b", "'/a b'" }, { "/it's", "'/it'\\''s'" }, { "/$(x)", "'/$(x)'" },
    { "/~", "'/~'" }, { "/\xc3\xa9", "'/\xc3\xa9'" },
  };
#endif
  for (gsize i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *word = flick_path_as_word (cases[i][0]);
      g_assert_cmpstr (word, ==, cases[i][1]);
    }
  g_assert_null (flick_path_as_word (""));
  g_assert_null (flick_path_as_word ("/\xff"));
}

static char *
first_link (const char *text)
{
  gsize start, end;
  return flick_link_find (text, 0, &start, &end) == FLICK_LINK_NONE ? NULL : g_strndup (text + start, end - start);
}

#include "ghostty-links.h"

static void
test_links_as_ghostty (void)
{
  for (guint i = 0; i < G_N_ELEMENTS (ghostty_links); i++)
    {
      g_autofree char *link = first_link (ghostty_links[i].text);
      if (g_strcmp0 (link, ghostty_links[i].link) != 0)
        {
          g_test_message ("\"%s\": \"%s\", not \"%s\"", ghostty_links[i].text, link, ghostty_links[i].link);
          g_test_fail ();
        }
    }
  for (guint i = 0; i < G_N_ELEMENTS (ghostty_no_links); i++)
    {
      g_autofree char *link = first_link (ghostty_no_links[i]);
      if (link != NULL)
        {
          g_test_message ("\"%s\": \"%s\", not none", ghostty_no_links[i], link);
          g_test_fail ();
        }
    }
}

static void
test_more_links (void)
{
  static const struct { const char *text, *link; } cases[] = {
    { "see https://en.wikipedia.org/wiki/Foo_(a-b).", "https://en.wikipedia.org/wiki/Foo_(a-b)" },
    { "(see https://en.wikipedia.org/wiki/Foo_(a))", "https://en.wikipedia.org/wiki/Foo_(a)" },
    { "https://example.com/{id}|x", "https://example.com/{id}|x" },
    { "<https://ja.wikipedia.org/wiki/日本>", "https://ja.wikipedia.org/wiki/日本" },
    { "hotel:5 profile:x http://", NULL },
    { "", NULL },
  };
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *link = first_link (cases[i].text);
      g_assert_cmpstr (link, ==, cases[i].link);
    }
}

/* It is looked for at every movement of the pointer. */
static void
test_link_in_a_long_line (void)
{
  static const char * const parts[] = { "a", "a/", "a ", "/", "./a ", "$", "$a/", "a.", "(", "https://" };
  for (guint i = 0; i < G_N_ELEMENTS (parts); i++)
    {
      g_autoptr (GString) line = g_string_new (NULL);
      gint64 before = g_get_monotonic_time ();
      gsize from = 0, start, end;
      while (line->len < 1000)
        g_string_append (line, parts[i]);
      while (flick_link_find (line->str, from, &start, &end) != FLICK_LINK_NONE)
        from = MAX (end, start + 1);
      g_test_message ("%s: %d ms", parts[i], (int) ((g_get_monotonic_time () - before) / 1000));
      g_assert_cmpint (g_get_monotonic_time () - before, <, 500 * 1000);
    }
}

static void
test_link_files (void)
{
  g_autofree char *folder = g_dir_make_tmp ("flickterm-links-XXXXXX", NULL);
  g_autofree char *source = g_build_filename (folder, "src", NULL);
  g_autofree char *file = g_build_filename (source, "main.c", NULL);
  g_autofree char *spaced = g_build_filename (folder, "my notes.txt", NULL);
  g_autofree char *absolute = g_strconcat (file, ":7", NULL);
  const struct { const char *text, *directory, *file; gsize skipped, used; } cases[] = {
    { "src/main.c", folder, file, 0, 10 },
    { "./src/main.c", folder, file, 0, 12 },
    { "src/main.c:12", folder, file, 0, 10 },
    { "src/main.c:12:5", folder, file, 0, 10 },
    { "b/src/main.c", folder, file, 2, 10 },
    { "./my notes.txt", folder, spaced, 0, 14 },
    { "./src/main.c is new.", folder, file, 0, 12 },
    { "./src/main.c:3 is new.", folder, file, 0, 12 },
    { "$PWD/src/main.c", folder, file, 0, 15 },
    { absolute, NULL, file, 0, strlen (file) },
    { "src/main.c", NULL, NULL, 0, 0 },
    { "src/other.c", folder, NULL, 0, 0 },
    { "src/main.c:x", folder, NULL, 0, 0 },
  };

  g_assert_cmpint (g_mkdir (source, 0700), ==, 0);
  g_assert_true (g_file_set_contents (file, "", 0, NULL));
  g_assert_true (g_file_set_contents (spaced, "", 0, NULL));
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      gsize skipped, used;
      g_autofree char *found = flick_link_find_file (cases[i].text, cases[i].directory, &skipped, &used);
      g_assert_cmpstr (found, ==, cases[i].file);
      if (found != NULL)
        {
          g_assert_cmpuint (skipped, ==, cases[i].skipped);
          g_assert_cmpuint (used, ==, cases[i].used);
        }
    }
  g_unlink (file);
  g_unlink (spaced);
  g_rmdir (source);
  g_rmdir (folder);
}

static void
test_link_verdicts (void)
{
  g_autofree char *own = g_strconcat ("file://", g_get_host_name (), "/etc/a%20b", NULL);
  g_autofree char *padding = g_strnfill (9000, 'a');
  g_autofree char *endless = g_strconcat ("https://", padding, NULL);
  const struct { const char *uri; FlickLinkVerdict verdict; const char *path; } cases[] = {
    { "https://example.com/?q=1#x", FLICK_LINK_OPEN, NULL },
    { "HTTPS://example.com", FLICK_LINK_OPEN, NULL },
    { "mailto:a@example.com", FLICK_LINK_OPEN, NULL },
#ifndef G_OS_WIN32
    { "file:///etc/hosts", FLICK_LINK_FILE, "/etc/hosts" },
    { "FILE:/etc/hosts", FLICK_LINK_FILE, "/etc/hosts" },
    { "file://localhost/etc/hosts#L3", FLICK_LINK_FILE, "/etc/hosts" },
    { own, FLICK_LINK_FILE, "/etc/a b" },
#endif
    { "file://other.example/etc/hosts", FLICK_LINK_REFUSE, NULL },
    { "file:////server/share/x", FLICK_LINK_REFUSE, NULL },
    { "file:///%5c%5cserver/share", FLICK_LINK_REFUSE, NULL },
    { "file:x", FLICK_LINK_REFUSE, NULL },
    { "ssh://-oProxyCommand=x/", FLICK_LINK_REFUSE, NULL },
    { "tel:-x", FLICK_LINK_REFUSE, NULL },
    { "ms-msdt:/id", FLICK_LINK_ASK, NULL },
    { "javascript:alert(1)", FLICK_LINK_ASK, NULL },
    { "vscode://file/x", FLICK_LINK_ASK, NULL },
    { "https://exa\nmple.com", FLICK_LINK_REFUSE, NULL },
    { "https://example.com/a b", FLICK_LINK_REFUSE, NULL },
    { "https://example.com/\u202Egpj.exe", FLICK_LINK_REFUSE, NULL },
    { "https://\xff", FLICK_LINK_REFUSE, NULL },
    { endless, FLICK_LINK_REFUSE, NULL },
    { "/etc/hosts", FLICK_LINK_REFUSE, NULL },
    { "https:", FLICK_LINK_REFUSE, NULL },
    { "", FLICK_LINK_REFUSE, NULL },
  };
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *path = NULL;
#ifdef G_OS_WIN32
      if (cases[i].verdict == FLICK_LINK_FILE)
        continue;
#endif
      g_test_message ("%.60s", cases[i].uri);
      g_assert_cmpint (flick_link_judge (cases[i].uri, &path), ==, cases[i].verdict);
      g_assert_cmpstr (path, ==, cases[i].path);
    }
}

static void
test_link_can_run (void)
{
  g_autofree char *folder = g_dir_make_tmp ("flickterm-links-XXXXXX", NULL);
  static const struct { const char *name; int mode; gboolean runs; } cases[] = {
    { "notes.txt", 0600, FALSE }, { "App.DESKTOP", 0600, TRUE }, { "x.jar", 0600, TRUE }, { "setup.exe", 0600, TRUE },
#ifndef G_OS_WIN32
    { "tool", 0700, TRUE },
#endif
  };
  g_assert_false (flick_link_can_run (folder));
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *path = g_build_filename (folder, cases[i].name, NULL);
      g_assert_true (g_file_set_contents (path, "", 0, NULL));
      g_assert_cmpint (g_chmod (path, cases[i].mode), ==, 0);
      g_assert_cmpint (flick_link_can_run (path), ==, cases[i].runs);
#ifndef G_OS_WIN32
      g_autofree char *disguise = g_build_filename (folder, "holiday.jpg", NULL);
      g_autoptr (GFile) link = g_file_new_for_path (disguise);
      g_assert_true (g_file_make_symbolic_link (link, path, NULL, NULL));
      g_assert_cmpint (flick_link_can_run (disguise), ==, cases[i].runs);
      g_unlink (disguise);
#endif
      g_unlink (path);
    }
  g_rmdir (folder);
}

static void
test_text_shown (void)
{
  static const struct { const char *text, *shown; } cases[] = {
    { "plain", "plain" }, { "two\nlines\x1b[1m", "two lines [1m" }, { "a\u202Egpj", "agpj" },
    { "می\u200cخواهم 👨\u200d👩", "می\u200cخواهم 👨\u200d👩" }, { "0123456789ab", "0123456789…" }, { "\xff", "\uFFFD" },
  };
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *shown = flick_text_shown (cases[i].text, i < 4 ? 100 : 10);
      g_assert_cmpstr (shown, ==, cases[i].shown);
    }
}

static void
test_text_revealed (void)
{
  static const struct { const char *text, *shown; } cases[] = {
    { "<b>printf</b> 'x'\n\tdone\r\n", "<b>printf</b> 'x'\n\tdone\r\n" },
    { "echo 'سلام שלום'\n", "echo 'سلام שלום'\n" },
    { "می\u200cخواهم 👩\u200d💻 e\u0301", "می\u200cخواهم 👩\u200d💻 e\u0301" },
    { "x=\u202E;clac\n", "x=\\u202e;clac\n" },
    { "a\u2066b\u202Cc\u2069\u061C\u200E\u200F", "a\\u2066b\\u202cc\\u2069\\u061c\\u200e\\u200f" },
    { "ls\x1b[8m; rm", "ls\\u001b[8m; rm" },
  };
  for (guint i = 0; i < G_N_ELEMENTS (cases); i++)
    {
      g_autofree char *shown = flick_text_revealed (cases[i].text);
      g_assert_cmpstr (shown, ==, cases[i].shown);
    }
}

int
main (int argc, char *argv[])
{
  /* The scripts go to a throwaway cache. */
  g_test_init (&argc, &argv, G_TEST_OPTION_ISOLATE_DIRS, NULL);
  g_test_add_func ("/diagnostics/describe", test_diagnostics_describe);
  g_test_add_func ("/diagnostics/redact", test_diagnostics_redact);
  g_test_add_func ("/diagnostics/freeze", test_diagnostics_freeze);
  g_test_add_func ("/version/release", test_version_of_release);
  g_test_add_func ("/version/newer", test_version_is_newer);
  g_test_add_func ("/shortcuts/macos", test_shortcuts_for_macos);
  g_test_add_func ("/profile/round-trip", test_profile_round_trip);
  g_test_add_func ("/profile/older-settings", test_profile_from_older_settings);
  g_test_add_func ("/profile/argv", test_profile_argv);
  g_test_add_func ("/path/windows", test_windows_paths);
  g_test_add_func ("/path/cd", test_cd_input);
  g_test_add_func ("/path/word", test_path_as_word);
  g_test_add_func ("/link/ghostty", test_links_as_ghostty);
  g_test_add_func ("/link/more", test_more_links);
  g_test_add_func ("/link/long-line", test_link_in_a_long_line);
  g_test_add_func ("/link/file", test_link_files);
  g_test_add_func ("/link/judge", test_link_verdicts);
  g_test_add_func ("/link/can-run", test_link_can_run);
  g_test_add_func ("/link/shown", test_text_shown);
  g_test_add_func ("/link/revealed", test_text_revealed);
  g_test_add_func ("/shell/login", test_login_shells);
  g_test_add_func ("/shell/integration", test_integration);
  return g_test_run ();
}
