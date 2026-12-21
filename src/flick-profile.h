/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Profiles: named sets of settings a terminal can start with. Each may set
 * a command (empty: the user's shell), a directory (empty: as usual), a
 * font and the light and dark themes (empty: the global ones), and whether
 * the shell is a login shell. Stored in
 * the "profiles" setting (aa{sv}); "default-profile" names the one new
 * terminals use. */
#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

typedef struct {
  char *id;            /* stable, generated */
  char *name;
  char *command;       /* a shell command line, or "" */
  char *directory;
  char *font;
  char *theme_light;
  char *theme_dark;
  gboolean login_shell;   /* the user's shell, when it runs, as a login shell */
} FlickProfile;

/* Whether shells are login shells unless a profile says otherwise: as
 * terminals do on macOS, where setups count on it (an app there starts with
 * a bare PATH, and /etc/zprofile and ~/.zprofile add the rest). */
#ifdef __APPLE__
# define FLICK_LOGIN_SHELL_DEFAULT TRUE
#else
# define FLICK_LOGIN_SHELL_DEFAULT FALSE
#endif

FlickProfile *flick_profile_new        (const char *name);
FlickProfile *flick_profile_copy       (const FlickProfile *profile);
void          flick_profile_free       (FlickProfile *profile);

/* All profiles, in order (FlickProfile, owned by the array). */
GPtrArray    *flick_profiles_load      (GSettings *settings);
void          flick_profiles_save      (GSettings *settings,
                                        GPtrArray *profiles);
/* By id, or by name if no id matches; NULL if none or @settings is NULL. */
FlickProfile *flick_profiles_find      (GSettings  *settings,
                                        const char *id_or_name);
/* The default profile for new terminals, or NULL. */
FlickProfile *flick_profiles_default   (GSettings  *settings);

/* The profile's command as an argv, or NULL for the user's shell. */
GStrv         flick_profile_argv       (const FlickProfile *profile);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (FlickProfile, flick_profile_free)

G_END_DECLS
