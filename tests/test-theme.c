/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Ghostty theme parsing and the bundled collection. No display needed. */
#include <glib/gstdio.h>
#include "flick-theme.h"

static void
test_parse (void)
{
  const char *text =
    "# a comment\n"
    "palette = 0=#000000\n"
    "palette = 1 = #ff0000\n"
    "palette = 15=ffffff\n"
    "background = #1e1e2e\n"
    "foreground = cdd6f4\n"
    "cursor-color = #f5e0dc\n"
    "font-family = ignored\n"
    "palette = 300=#123456\n";
  g_autoptr (FlickTheme) theme = flick_theme_parse ("Test", text, -1);

  g_assert_cmpuint (theme->palette_size, ==, 16);
  g_assert_cmpfloat (theme->palette[1].red, ==, 1.0);
  g_assert_cmpfloat (theme->palette[1].green, ==, 0.0);
  g_assert_cmpfloat (theme->palette[15].blue, ==, 1.0);
  g_assert_true (theme->has_background && theme->has_foreground && theme->has_cursor);
  g_assert_cmpfloat_with_epsilon (theme->background.red, 0x1e / 255.0, 1e-6);
  g_assert_cmpfloat_with_epsilon (theme->foreground.blue, 0xf4 / 255.0, 1e-6);
  g_assert_true (flick_theme_is_dark (theme));
}

static void
test_bundled (void)
{
  g_auto (GStrv) names = flick_theme_list ();
  g_autoptr (FlickTheme) dark = flick_theme_load ("Adwaita Dark");
  g_autoptr (FlickTheme) light = flick_theme_load ("Adwaita");
  g_autoptr (FlickTheme) first = flick_theme_load (names[0]);

  g_assert_cmpuint (g_strv_length (names), >=, 900);
  g_assert_true (g_strv_contains ((const char * const *) names, "Adwaita Dark"));
  g_assert_nonnull (dark);
  g_assert_nonnull (light);
  g_assert_nonnull (first);   /* the first section, right after the header comment */
  g_assert_cmpuint (dark->palette_size, ==, 16);
  g_assert_true (flick_theme_is_dark (dark));
  g_assert_false (flick_theme_is_dark (light));
  g_assert_null (flick_theme_load ("No Such Theme"));
  g_assert_null (flick_theme_load ("../escape"));
}

static void
test_crlf (void)
{
  /* A theme file saved on Windows. */
  g_autoptr (FlickTheme) theme = flick_theme_parse ("Crlf", "background = #102030\r\npalette = 2=#00ff00\r\n", -1);
  g_assert_true (theme->has_background);
  g_assert_cmpfloat_with_epsilon (theme->background.blue, 0x30 / 255.0, 1e-6);
  g_assert_cmpuint (theme->palette_size, ==, 3);
  g_assert_cmpfloat (theme->palette[2].green, ==, 1.0);
}

static void
test_user_themes_come_first (void)
{
  g_autofree char *dir = g_build_filename (g_get_user_config_dir (), "flickterm", "themes", NULL);
  g_autofree char *path = g_build_filename (dir, "Adwaita Dark", NULL);

  g_assert_cmpint (g_mkdir_with_parents (dir, 0700), ==, 0);
  g_assert_true (g_file_set_contents (path, "background = #010203\n", -1, NULL));
  g_autoptr (FlickTheme) theme = flick_theme_load ("Adwaita Dark");
  g_assert_cmpfloat_with_epsilon (theme->background.blue, 3 / 255.0, 1e-6);
  g_assert_cmpuint (theme->palette_size, ==, 0);
}

/* The files and folders under @path too. */
static void
remove_folder (const char *path)
{
  GDir *dir = g_file_test (path, G_FILE_TEST_IS_SYMLINK) ? NULL : g_dir_open (path, 0, NULL);

  if (dir != NULL)
    {
      const char *name;
      while ((name = g_dir_read_name (dir)) != NULL)
        {
          g_autofree char *child = g_build_filename (path, name, NULL);
          remove_folder (child);
        }
      g_dir_close (dir);
    }
  g_remove (path);
}

int
main (int argc, char *argv[])
{
  /* A throwaway config directory: the user's themes are not read. */
  g_autofree char *home = g_dir_make_tmp ("flickterm-test-XXXXXX", NULL);
  g_assert_nonnull (home);
  g_setenv ("XDG_CONFIG_HOME", home, TRUE);

  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/theme/parse", test_parse);
  g_test_add_func ("/theme/bundled", test_bundled);
  g_test_add_func ("/theme/crlf", test_crlf);
  g_test_add_func ("/theme/user-themes-come-first", test_user_themes_come_first);
  int status = g_test_run ();
  remove_folder (home);
  return status;
}
