/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-profile.h"

FlickProfile *
flick_profile_new (const char *name)
{
  FlickProfile *profile = g_new0 (FlickProfile, 1);
  g_autofree char *uuid = g_uuid_string_random ();

  profile->id = g_strndup (uuid, 8);
  profile->name = g_strdup (name);
  profile->command = g_strdup ("");
  profile->directory = g_strdup ("");
  profile->font = g_strdup ("");
  profile->theme_light = g_strdup ("");
  profile->theme_dark = g_strdup ("");
  profile->login_shell = FLICK_LOGIN_SHELL_DEFAULT;
  return profile;
}

FlickProfile *
flick_profile_copy (const FlickProfile *p)
{
  FlickProfile *copy = g_new0 (FlickProfile, 1);
  copy->id = g_strdup (p->id);
  copy->name = g_strdup (p->name);
  copy->command = g_strdup (p->command);
  copy->directory = g_strdup (p->directory);
  copy->font = g_strdup (p->font);
  copy->theme_light = g_strdup (p->theme_light);
  copy->theme_dark = g_strdup (p->theme_dark);
  copy->login_shell = p->login_shell;
  return copy;
}

void
flick_profile_free (FlickProfile *p)
{
  if (p == NULL)
    return;
  g_free (p->id);
  g_free (p->name);
  g_free (p->command);
  g_free (p->directory);
  g_free (p->font);
  g_free (p->theme_light);
  g_free (p->theme_dark);
  g_free (p);
}

static char *
lookup (GVariantDict *dict, const char *key)
{
  const char *value = NULL;
  return g_strdup (g_variant_dict_lookup (dict, key, "&s", &value) ? value : "");
}

GPtrArray *
flick_profiles_load (GSettings *settings)
{
  GPtrArray *profiles = g_ptr_array_new_with_free_func ((GDestroyNotify) flick_profile_free);
  g_autoptr (GVariant) value = settings != NULL ? g_settings_get_value (settings, "profiles") : NULL;

  for (gsize i = 0; value != NULL && i < g_variant_n_children (value); i++)
    {
      g_autoptr (GVariant) entry = g_variant_get_child_value (value, i);
      GVariantDict dict;
      FlickProfile *p = g_new0 (FlickProfile, 1);

      g_variant_dict_init (&dict, entry);
      p->id = lookup (&dict, "id");
      p->name = lookup (&dict, "name");
      p->command = lookup (&dict, "command");
      p->directory = lookup (&dict, "directory");
      p->font = lookup (&dict, "font");
      p->theme_light = lookup (&dict, "theme-light");
      p->theme_dark = lookup (&dict, "theme-dark");
      if (!g_variant_dict_lookup (&dict, "login-shell", "b", &p->login_shell))
        p->login_shell = FLICK_LOGIN_SHELL_DEFAULT;
      g_variant_dict_clear (&dict);
      if (*p->id == '\0')
        flick_profile_free (p);
      else
        g_ptr_array_add (profiles, p);
    }
  return profiles;
}

void
flick_profiles_save (GSettings *settings,
                     GPtrArray *profiles)
{
  GVariantBuilder builder;

  g_variant_builder_init (&builder, G_VARIANT_TYPE ("aa{sv}"));
  for (guint i = 0; i < profiles->len; i++)
    {
      const FlickProfile *p = profiles->pdata[i];
      GVariantDict dict;

      g_variant_dict_init (&dict, NULL);
      g_variant_dict_insert (&dict, "id", "s", p->id);
      g_variant_dict_insert (&dict, "name", "s", p->name);
      g_variant_dict_insert (&dict, "command", "s", p->command);
      g_variant_dict_insert (&dict, "directory", "s", p->directory);
      g_variant_dict_insert (&dict, "font", "s", p->font);
      g_variant_dict_insert (&dict, "theme-light", "s", p->theme_light);
      g_variant_dict_insert (&dict, "theme-dark", "s", p->theme_dark);
      g_variant_dict_insert (&dict, "login-shell", "b", p->login_shell);
      g_variant_builder_add_value (&builder, g_variant_dict_end (&dict));
    }
  g_settings_set_value (settings, "profiles", g_variant_builder_end (&builder));
}

FlickProfile *
flick_profiles_find (GSettings  *settings,
                     const char *id_or_name)
{
  g_autoptr (GPtrArray) profiles = NULL;

  if (settings == NULL || id_or_name == NULL || *id_or_name == '\0')
    return NULL;
  profiles = flick_profiles_load (settings);
  for (guint i = 0; i < profiles->len; i++)
    if (g_str_equal (((FlickProfile *) profiles->pdata[i])->id, id_or_name))
      return flick_profile_copy (profiles->pdata[i]);
  for (guint i = 0; i < profiles->len; i++)
    if (g_utf8_collate (((FlickProfile *) profiles->pdata[i])->name, id_or_name) == 0)
      return flick_profile_copy (profiles->pdata[i]);
  return NULL;
}

FlickProfile *
flick_profiles_default (GSettings *settings)
{
  g_autofree char *id = settings != NULL ? g_settings_get_string (settings, "default-profile") : NULL;
  return flick_profiles_find (settings, id);
}

GStrv
flick_profile_argv (const FlickProfile *profile)
{
  char **argv = NULL;

  if (profile == NULL || profile->command == NULL || *profile->command == '\0'
      || !g_shell_parse_argv (profile->command, NULL, &argv, NULL))
    return NULL;
  return argv;
}
