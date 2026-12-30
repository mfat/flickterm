/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>

#include <glib/gstdio.h>

#include "flick-bundle.h"
#include "flick-plugin-catalog.h"

#define CATALOG_URL "https://raw.githubusercontent.com/mfat/flickterm/main/catalog"
#define MARKER ".flickterm-catalog"   /* in a plugin's folder: its version and files */

static void
plugin_free (gpointer data)
{
  FlickCatalogPlugin *plugin = data;

  g_free (plugin->module);
  g_free (plugin->name);
  g_free (plugin->description);
  g_free (plugin->authors);
  g_free (plugin->version);
  g_free (plugin->website);
  g_strfreev (plugin->files);
  g_strfreev (plugin->hashes);
  g_free (plugin);
}

static FlickCatalogPlugin *
plugin_copy (const FlickCatalogPlugin *plugin)
{
  FlickCatalogPlugin *copy = g_new0 (FlickCatalogPlugin, 1);

  copy->module = g_strdup (plugin->module);
  copy->version = g_strdup (plugin->version);
  copy->files = g_strdupv (plugin->files);
  copy->hashes = g_strdupv (plugin->hashes);
  return copy;
}

/* A module's name, or a path within its folder: nothing that leads out of
 * it, on any system. */
static gboolean
is_plain_name (const char *name, gboolean path)
{
  g_auto (GStrv) parts = g_strsplit (name, "/", -1);

  if (parts[0] == NULL || (!path && parts[1] != NULL))
    return FALSE;
  for (char **part = parts; *part != NULL; part++)
    {
      if (**part == '\0' || **part == '.' || g_str_has_suffix (*part, "."))
        return FALSE;
      for (const char *c = *part; *c != '\0'; c++)
        if (!g_ascii_isalnum (*c) && strchr ("._-", *c) == NULL)
          return FALSE;
    }
  return TRUE;
}

GPtrArray *
flick_plugin_catalog_parse (const char *data, gsize length, GError **error)
{
  g_autoptr (GKeyFile) index = g_key_file_new ();
  g_autoptr (GPtrArray) plugins = g_ptr_array_new_with_free_func (plugin_free);
  g_auto (GStrv) groups = NULL;

  if (!g_key_file_load_from_data (index, data, length, G_KEY_FILE_NONE, error))
    return NULL;
  /* Another layout one day: not one to guess at. */
  if (g_key_file_get_integer (index, "Catalog", "Format", NULL) != 1)
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "not a plugin catalog of format 1");
      return NULL;
    }
  groups = g_key_file_get_groups (index, NULL);
  for (char **group = groups; *group != NULL; group++)
    {
      g_autoptr (GPtrArray) guard = NULL;
      FlickCatalogPlugin *plugin;
      gboolean good;

      if (g_str_equal (*group, "Catalog"))
        continue;
      plugin = g_new0 (FlickCatalogPlugin, 1);
      plugin->module = g_strdup (*group);
      plugin->name = g_key_file_get_locale_string (index, *group, "Name", NULL, NULL);
      plugin->description = g_key_file_get_locale_string (index, *group, "Description", NULL, NULL);
      plugin->authors = g_key_file_get_string (index, *group, "Authors", NULL);
      plugin->version = g_key_file_get_string (index, *group, "Version", NULL);
      plugin->website = g_key_file_get_string (index, *group, "Website", NULL);
      plugin->api = MAX (1, g_key_file_get_integer (index, *group, "Api", NULL));
      plugin->files = g_key_file_get_string_list (index, *group, "Files", NULL, NULL);
      plugin->hashes = g_key_file_get_string_list (index, *group, "Sha256", NULL, NULL);
      good = is_plain_name (plugin->module, FALSE) && plugin->name != NULL && plugin->version != NULL
             && plugin->files != NULL && plugin->hashes != NULL && plugin->files[0] != NULL
             && g_strv_length (plugin->files) == g_strv_length (plugin->hashes);
      for (guint i = 0; good && plugin->files[i] != NULL; i++)
        good = is_plain_name (plugin->files[i], TRUE) && strlen (plugin->hashes[i]) == 64;
      if (good)
        g_ptr_array_add (plugins, plugin);
      else
        {
          g_message ("plugin catalog: entry “%s” left out", *group);
          plugin_free (plugin);
        }
    }
  return g_steal_pointer (&plugins);
}

/* Fetching: in a thread, with curl, which Windows, macOS and nearly every
 * Linux have (GIO reads https only with gvfs, which not all of them do). */

static GBytes *
fetch (const char *path, GCancellable *cancellable, GError **error)
{
  /* Tests: a folder, or a server of their own. */
  const char *other = g_getenv ("FLICKTERM_PLUGIN_CATALOG");
  const char *base = other != NULL ? other : CATALOG_URL;
  g_autofree char *url = g_strconcat (base, "/", path, NULL);
  g_autofree char *program = flick_bundle_curl ();
  g_autoptr (GSubprocess) curl = NULL;
  g_autoptr (GBytes) output = NULL;
  g_autoptr (GBytes) message = NULL;

  curl = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, error,
                           program, "--fail", "--silent", "--show-error", "--location",
                           "--proto", other != NULL ? "=https,file" : "=https",
                           "--max-time", "60", "--max-filesize", "10485760", url, NULL);
  if (curl == NULL || !g_subprocess_communicate (curl, NULL, cancellable, &output, &message, error))
    return NULL;
  if (!g_subprocess_get_successful (curl))
    {
      gsize length = 0;
      const char *text = g_bytes_get_data (message, &length);
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: %.*s", url, (int) length, text != NULL ? text : "");
      return NULL;
    }
  return g_steal_pointer (&output);
}

static void
load_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
  GError *error = NULL;
  g_autoptr (GBytes) index = fetch ("index.ini", cancellable, &error);
  GPtrArray *plugins = NULL;

  if (index != NULL)
    plugins = flick_plugin_catalog_parse (g_bytes_get_data (index, NULL), g_bytes_get_size (index), &error);
  if (plugins != NULL)
    g_task_return_pointer (task, plugins, (GDestroyNotify) g_ptr_array_unref);
  else
    g_task_return_error (task, error);
}

void
flick_plugin_catalog_load_async (GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data)
{
  g_autoptr (GTask) task = g_task_new (NULL, cancellable, callback, user_data);
  g_task_run_in_thread (task, load_thread);
}

GPtrArray *
flick_plugin_catalog_load_finish (GAsyncResult *result, GError **error)
{
  return g_task_propagate_pointer (G_TASK (result), error);
}

/* Installing. */

static char *
plugin_dir (const char *module)
{
  return g_build_filename (g_get_user_data_dir (), "flickterm", "plugins", module, NULL);
}

/* Remove @files and the folders they leave empty, and Python's cache of
 * them; whatever else is in @dir stays. */
static void
remove_files (const char *dir, char **files)
{
  g_autofree char *marker = g_build_filename (dir, MARKER, NULL);

  for (char **file = files; file != NULL && *file != NULL; file++)
    {
      g_autofree char *path = NULL;
      g_autofree char *parent = NULL;

      if (!is_plain_name (*file, TRUE))
        continue;
      path = g_build_filename (dir, *file, NULL);
      parent = g_path_get_dirname (path);
      g_unlink (path);
      if (g_str_has_suffix (*file, ".py"))
        {
          g_autofree char *cache = g_build_filename (parent, "__pycache__", NULL);
          g_autofree char *base = g_path_get_basename (path);
          g_autoptr (GDir) compiled = g_dir_open (cache, 0, NULL);
          const char *name;

          base[strlen (base) - strlen ("py")] = '\0';   /* "files." */
          while (compiled != NULL && (name = g_dir_read_name (compiled)) != NULL)
            if (g_str_has_prefix (name, base) && g_str_has_suffix (name, ".pyc"))
              {
                g_autofree char *old = g_build_filename (cache, name, NULL);
                g_unlink (old);
              }
          g_rmdir (cache);
        }
      while (!g_str_equal (parent, dir) && g_rmdir (parent) == 0)
        {
          char *up = g_path_get_dirname (parent);
          g_free (parent);
          parent = up;
        }
    }
  g_unlink (marker);
  g_rmdir (dir);
}

static GKeyFile *
read_marker (const char *module)
{
  g_autofree char *dir = plugin_dir (module);
  g_autofree char *path = g_build_filename (dir, MARKER, NULL);
  g_autoptr (GKeyFile) marker = g_key_file_new ();

  return g_key_file_load_from_file (marker, path, G_KEY_FILE_NONE, NULL) ? g_steal_pointer (&marker) : NULL;
}

static gboolean
write_file (const char *dir, const char *file, const char *data, gsize length, GError **error)
{
  g_autofree char *path = g_build_filename (dir, file, NULL);
  g_autofree char *parent = g_path_get_dirname (path);

  if (g_mkdir_with_parents (parent, 0755) != 0)
    {
      g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (errno), "%s: %s", parent, g_strerror (errno));
      return FALSE;
    }
  return g_file_set_contents (path, data, (gssize) length, error);
}

static gboolean
install (const FlickCatalogPlugin *plugin, GCancellable *cancellable, GError **error)
{
  g_autofree char *dir = plugin_dir (plugin->module);
  g_autoptr (GKeyFile) old = read_marker (plugin->module);
  g_autoptr (GPtrArray) contents = g_ptr_array_new_with_free_func ((GDestroyNotify) g_bytes_unref);
  g_autoptr (GKeyFile) marker = g_key_file_new ();
  g_autofree char *text = NULL;
  gsize length = 0;

  if (old == NULL && g_file_test (dir, G_FILE_TEST_EXISTS))
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_EXISTS, "%s is there already, and not from the catalog", dir);
      return FALSE;
    }
  for (guint i = 0; plugin->files[i] != NULL; i++)
    {
      g_autofree char *path = g_strconcat (plugin->module, "/", plugin->files[i], NULL);
      g_autofree char *hash = NULL;
      GBytes *bytes = fetch (path, cancellable, error);

      if (bytes == NULL)
        return FALSE;
      g_ptr_array_add (contents, bytes);
      hash = g_compute_checksum_for_bytes (G_CHECKSUM_SHA256, bytes);
      if (g_ascii_strcasecmp (hash, plugin->hashes[i]) != 0)
        {
          g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "%s is not the file the catalog lists", path);
          return FALSE;
        }
    }
  if (old != NULL)
    {
      g_auto (GStrv) files = g_key_file_get_string_list (old, "Plugin", "Files", NULL, NULL);
      remove_files (dir, files);
    }
  g_key_file_set_string (marker, "Plugin", "Version", plugin->version);
  g_key_file_set_string_list (marker, "Plugin", "Files", (const char * const *) plugin->files,
                              g_strv_length (plugin->files));
  text = g_key_file_to_data (marker, &length, NULL);
  if (!write_file (dir, MARKER, text, length, error))   /* first: what is there can be removed */
    return FALSE;
  for (guint i = 0; i < contents->len; i++)
    {
      gsize size = 0;
      const char *data = g_bytes_get_data (contents->pdata[i], &size);
      if (!write_file (dir, plugin->files[i], data != NULL ? data : "", size, error))
        {
          remove_files (dir, plugin->files);
          return FALSE;
        }
    }
  return TRUE;
}

static void
install_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
  GError *error = NULL;

  if (install (data, cancellable, &error))
    g_task_return_boolean (task, TRUE);
  else
    g_task_return_error (task, error);
}

void
flick_plugin_catalog_install_async (const FlickCatalogPlugin *plugin, GCancellable *cancellable,
                                    GAsyncReadyCallback callback, gpointer user_data)
{
  g_autoptr (GTask) task = g_task_new (NULL, cancellable, callback, user_data);
  g_task_set_task_data (task, plugin_copy (plugin), plugin_free);
  g_task_run_in_thread (task, install_thread);
}

gboolean
flick_plugin_catalog_install_finish (GAsyncResult *result, GError **error)
{
  return g_task_propagate_boolean (G_TASK (result), error);
}

char *
flick_plugin_catalog_get_installed (const char *module)
{
  g_autoptr (GKeyFile) marker = is_plain_name (module, FALSE) ? read_marker (module) : NULL;
  return marker != NULL ? g_key_file_get_string (marker, "Plugin", "Version", NULL) : NULL;
}

gboolean
flick_plugin_catalog_remove (const char *module, GError **error)
{
  g_autoptr (GKeyFile) marker = is_plain_name (module, FALSE) ? read_marker (module) : NULL;
  g_autofree char *dir = plugin_dir (module);
  g_auto (GStrv) files = NULL;

  if (marker == NULL)
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s did not come from the catalog", module);
      return FALSE;
    }
  files = g_key_file_get_string_list (marker, "Plugin", "Files", NULL, NULL);
  remove_files (dir, files);
  return TRUE;
}
