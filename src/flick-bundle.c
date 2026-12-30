/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <string.h>

#include "flick-bundle.h"

#ifdef __APPLE__
# include <mach-o/dyld.h>
#endif

/* Where flickterm's prefix is now: the folder above bin/ (Linux, Windows),
 * or Contents/Resources of a macOS .app. */
static char *
runtime_prefix (void)
{
#if defined(G_OS_WIN32)
  return g_win32_get_package_installation_directory_of_module (NULL);
#else
  g_autofree char *exe = NULL;
  g_autofree char *bin = NULL;
# if defined(__APPLE__)
  char path[4096];
  uint32_t size = sizeof path;
  exe = _NSGetExecutablePath (path, &size) == 0 ? g_canonicalize_filename (path, NULL) : NULL;
# elif defined(__linux__)
  exe = g_file_read_link ("/proc/self/exe", NULL);
# endif
  if (exe == NULL)
    return NULL;
  bin = g_path_get_dirname (exe);
# if defined(__APPLE__)
  if (g_str_has_suffix (bin, ".app/Contents/MacOS"))
    return g_build_filename (bin, "..", "Resources", NULL);
# endif
  return g_path_get_dirname (bin);
#endif
}

char *
flick_bundle_installed_path (const char *path)
{
  g_autofree char *prefix = runtime_prefix ();

  if (prefix != NULL && g_str_has_prefix (path, PREFIX) && g_strcmp0 (prefix, PREFIX) != 0)
    {
      g_autofree char *moved = g_strconcat (prefix, path + strlen (PREFIX), NULL);
      if (g_file_test (moved, G_FILE_TEST_IS_DIR))
        return g_steal_pointer (&moved);
    }
  return g_strdup (path);
}

void
flick_bundle_setenv (const char *name, const char *value)
{
  const char *changed = g_getenv ("FLICKTERM_BUNDLE_CHANGED");
  g_auto (GStrv) names = g_strsplit (changed != NULL ? changed : "", ":", -1);
  const char *old = g_getenv (name);

  if (!g_strv_contains ((const char * const *) names, name))
    {
      g_autofree char *saved = g_strconcat ("FLICKTERM_BUNDLE_ORIG_", name, NULL);
      g_autofree char *more = g_strconcat (changed != NULL ? changed : "", ":", name, NULL);
      if (old != NULL)
        g_setenv (saved, old, TRUE);
      g_setenv ("FLICKTERM_BUNDLE_CHANGED", more, TRUE);
    }
  g_setenv (name, value, TRUE);
}

/* @dir before what @name lists. */
static void
prepend_path (const char *name, const char *dir)
{
  const char *old = g_getenv (name);
  g_autofree char *value = old != NULL && *old != '\0' ? g_strconcat (dir, G_SEARCHPATH_SEPARATOR_S, old, NULL)
                                                       : g_strdup (dir);
  flick_bundle_setenv (name, value);
}

void
flick_bundle_setup_plugins (const char *typelibs)
{
  prepend_path ("GI_TYPELIB_PATH", typelibs);
  /* The Python in the bundle (packaging/), with its modules and the
   * typelibs of the GTK beside it, whatever Python the user has. */
  g_autofree char *prefix = runtime_prefix ();
  g_autofree char *mark = prefix != NULL ? g_build_filename (prefix, "lib", "flickterm", "python-bundled", NULL) : NULL;

  if (mark != NULL && g_file_test (mark, G_FILE_TEST_EXISTS))
    {
      g_autofree char *home = g_canonicalize_filename (prefix, NULL);
      g_autofree char *gir = g_build_filename (home, "lib", "girepository-1.0", NULL);
      g_autofree char *loaders = g_build_filename (home, "lib", "libpeas-2", "loaders", NULL);

      flick_bundle_setenv ("PYTHONHOME", home);
      flick_bundle_setenv ("PYTHONNOUSERSITE", "1");
      flick_bundle_setenv ("PYTHONDONTWRITEBYTECODE", "1");
      prepend_path ("GI_TYPELIB_PATH", gir);
#ifndef G_OS_WIN32
      flick_bundle_setenv ("PEAS_PLUGIN_LOADERS_DIR", loaders);
#endif
    }
}

char *
flick_bundle_curl (void)
{
#ifdef __linux__
  g_autofree char *prefix = runtime_prefix ();
  g_autofree char *curl = prefix != NULL ? g_build_filename (prefix, "libexec", "flickterm", "curl", NULL) : NULL;

  if (curl != NULL && g_file_test (curl, G_FILE_TEST_IS_EXECUTABLE))
    return g_steal_pointer (&curl);
#endif
  return g_strdup ("curl");
}

void
flick_bundle_setup_python (const char *modules)
{
  prepend_path ("PYTHONPATH", modules);
}

void
flick_bundle_setup (void)
{
#ifdef __APPLE__
  g_autofree char *resources = runtime_prefix ();
  g_autofree char *schemas = NULL;
  g_autofree char *template = NULL;
  g_autofree char *contents = NULL;
  g_autofree char *share = NULL;
  const char *data_dirs = g_getenv ("XDG_DATA_DIRS");

  if (resources == NULL || !g_str_has_suffix (resources, "Contents/MacOS/../Resources"))
    return;   /* not a .app */
  share = g_strconcat (resources, "/share:", data_dirs != NULL ? data_dirs : "/usr/local/share:/usr/share", NULL);
  flick_bundle_setenv ("XDG_DATA_DIRS", share);
  schemas = g_build_filename (resources, "share", "glib-2.0", "schemas", NULL);
  flick_bundle_setenv ("GSETTINGS_SCHEMA_DIR", schemas);

  /* The image loaders' cache names absolute paths: written for this place. */
  template = g_build_filename (resources, "lib", "gdk-pixbuf-2.0", "2.10.0", "loaders.cache.in", NULL);
  if (g_file_get_contents (template, &contents, NULL, NULL))
    {
      g_autoptr (GString) cache = g_string_new (contents);
      g_autofree char *dir = g_build_filename (g_get_user_cache_dir (), "flickterm", NULL);
      g_autofree char *file = g_build_filename (dir, "loaders.cache", NULL);
      g_autofree char *modules = g_build_filename (resources, "lib", "gdk-pixbuf-2.0", "2.10.0", "loaders", NULL);

      g_string_replace (cache, "@RESOURCES@", resources, 0);
      if (g_mkdir_with_parents (dir, 0700) == 0 && g_file_set_contents (file, cache->str, cache->len, NULL))
        {
          flick_bundle_setenv ("GDK_PIXBUF_MODULEDIR", modules);
          flick_bundle_setenv ("GDK_PIXBUF_MODULE_FILE", file);
        }
    }
#endif
}

char **
flick_bundle_child_environment (char **env)
{
  const char *list = g_environ_getenv (env, "FLICKTERM_BUNDLE_CHANGED");
  g_auto (GStrv) names = list != NULL ? g_strsplit (list, ":", -1) : NULL;

  if (names == NULL)
    return env;
  for (char **name = names; *name != NULL; name++)
    {
      g_autofree char *saved = NULL;
      const char *value;

      if (**name == '\0')
        continue;
      saved = g_strconcat ("FLICKTERM_BUNDLE_ORIG_", *name, NULL);
      value = g_environ_getenv (env, saved);
      env = value != NULL ? g_environ_setenv (env, *name, value, TRUE) : g_environ_unsetenv (env, *name);
      env = g_environ_unsetenv (env, saved);
    }
  env = g_environ_unsetenv (env, "FLICKTERM_BUNDLE_CHANGED");
  /* The AppImage runtime's own. */
  for (const char * const *name = (const char * const[]) { "APPDIR", "APPIMAGE", "ARGV0", "OWD", NULL };
       *name != NULL; name++)
    env = g_environ_unsetenv (env, *name);
  return env;
}
