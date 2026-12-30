/* SPDX-License-Identifier: GPL-3.0-or-later */
/* flickterm in a bundle: an AppImage, a macOS .app, a Windows install
 * folder, or any relocated copy. Where its files really are, GTK pointed at
 * them, and the user's own environment for the shells it starts. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* macOS .app: points GLib and GTK at Contents/Resources (schemas, icons,
 * image loaders) before either starts. Elsewhere nothing (AppRun does it
 * for an AppImage; Windows GLib finds its folder itself). */
void   flick_bundle_setup              (void);

/* Set @name for flickterm itself, not for the shells it starts. */
void   flick_bundle_setenv             (const char *name,
                                        const char *value);
/* Before the first plugin: where Python plugins find flickterm's typelib
 * (@typelibs, a folder), and the bundled Python on Windows and macOS and in
 * the AppImage. */
void   flick_bundle_setup_plugins      (const char *typelibs);
/* The same for @modules, a folder with Python modules of flickterm's own. */
void   flick_bundle_setup_python       (const char *modules);

/* The curl to run: the AppImage has its own. */
char  *flick_bundle_curl               (void);

/* @path, an installed path under PREFIX, where it is now. */
char  *flick_bundle_installed_path     (const char *path);

/* @env (taken) with the values the bundle changed given back: listed in
 * FLICKTERM_BUNDLE_CHANGED, the old ones in FLICKTERM_BUNDLE_ORIG_<name>. */
char **flick_bundle_child_environment  (char **env);

G_END_DECLS
