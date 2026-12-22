/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The catalog of reviewed plugins (catalog/ in flickterm's repository,
 * docs/PLUGIN-CATALOG.md): an index with each plugin's files and their
 * SHA-256, fetched over HTTPS with curl when the user asks for it, and the
 * plugins installed from it in the user's plugins folder. */
#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

typedef struct {
  char *module;
  char *name;
  char *description;
  char *authors;
  char *version;
  char *website;
  guint api;           /* the version of the plugin interface it needs */
  GStrv files;         /* paths in the plugin's folder */
  GStrv hashes;        /* SHA-256, one for each file */
} FlickCatalogPlugin;

void       flick_plugin_catalog_load_async    (GCancellable        *cancellable,
                                               GAsyncReadyCallback  callback,
                                               gpointer             user_data);
/* FlickCatalogPlugin, owned by the array. */
GPtrArray *flick_plugin_catalog_load_finish   (GAsyncResult        *result,
                                               GError             **error);

/* Put @plugin in the plugins folder, in place of an older one from the
 * catalog. Nothing changes there unless every file came as listed. */
void       flick_plugin_catalog_install_async  (const FlickCatalogPlugin *plugin,
                                                GCancellable             *cancellable,
                                                GAsyncReadyCallback       callback,
                                                gpointer                  user_data);
gboolean   flick_plugin_catalog_install_finish (GAsyncResult             *result,
                                                GError                  **error);

/* The version installed from the catalog, or NULL if it did not come from
 * there. */
char      *flick_plugin_catalog_get_installed  (const char  *module);
/* Remove one that came from the catalog: the files it came with. */
gboolean   flick_plugin_catalog_remove         (const char  *module,
                                                GError     **error);

/* The index, read; for the tests too. */
GPtrArray *flick_plugin_catalog_parse          (const char  *data,
                                                gsize        length,
                                                GError     **error);

G_END_DECLS
