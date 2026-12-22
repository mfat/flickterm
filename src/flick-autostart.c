/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-autostart.h"
#include "flick-host.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib/gstdio.h>

#ifdef G_OS_WIN32
# include <windows.h>
#endif
#ifdef __APPLE__
# include <mach-o/dyld.h>
#endif

char *
flick_autostart_program_path (void)
{
#if defined(G_OS_WIN32)
  /* The portable .exe runs a copy it unpacked: start the .exe itself. */
  const char *portable = g_getenv ("FLICKTERM_PORTABLE");
  if (portable != NULL && g_path_is_absolute (portable))
    return g_strdup (portable);
  wchar_t path[MAX_PATH];
  DWORD length = GetModuleFileNameW (NULL, path, G_N_ELEMENTS (path));
  return length > 0 && length < G_N_ELEMENTS (path)
         ? g_utf16_to_utf8 ((const gunichar2 *) path, length, NULL, NULL, NULL) : NULL;
#elif defined(__APPLE__)
  char path[4096];
  uint32_t size = sizeof path;
  return _NSGetExecutablePath (path, &size) == 0 ? g_canonicalize_filename (path, NULL) : NULL;
#elif defined(__linux__)
  /* An AppImage runs from a mount that goes away: start the image itself. */
  const char *appimage = g_getenv ("APPIMAGE");
  if (appimage != NULL && g_path_is_absolute (appimage))
    return g_strdup (appimage);
  return g_file_read_link ("/proc/self/exe", NULL);
#else
  return NULL;
#endif
}

#if defined(G_OS_WIN32)

gboolean
flick_autostart_set (const char *app_id, gboolean enabled, GError **error)
{
  static const wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
  g_autofree gunichar2 *name = g_utf8_to_utf16 (app_id, -1, NULL, NULL, NULL);
  LSTATUS status;

  if (enabled)
    {
      g_autofree char *program = flick_autostart_program_path ();
      g_autofree char *command = NULL;
      g_autofree gunichar2 *wide = NULL;

      if (program == NULL)
        {
          g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "cannot find flickterm's path");
          return FALSE;
        }
      command = g_strdup_printf ("\"%s\" --background", program);
      wide = g_utf8_to_utf16 (command, -1, NULL, NULL, NULL);
      status = RegSetKeyValueW (HKEY_CURRENT_USER, run_key, (const wchar_t *) name, REG_SZ, wide,
                                (DWORD) ((wcslen ((const wchar_t *) wide) + 1) * sizeof (wchar_t)));
    }
  else
    {
      status = RegDeleteKeyValueW (HKEY_CURRENT_USER, run_key, (const wchar_t *) name);
      if (status == ERROR_FILE_NOT_FOUND)
        status = ERROR_SUCCESS;
    }
  if (status != ERROR_SUCCESS)
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "Run key: error %ld", (long) status);
      return FALSE;
    }
  return TRUE;
}

#else /* XDG autostart (Linux, BSD) or a LaunchAgent (macOS): a file */

static char *
entry_path (const char *app_id)
{
#ifdef __APPLE__
  g_autofree char *name = g_strconcat (app_id, ".plist", NULL);
  return g_build_filename (g_get_home_dir (), "Library", "LaunchAgents", name, NULL);
#else
  g_autofree char *name = g_strconcat (app_id, ".desktop", NULL);
  return g_build_filename (g_get_user_config_dir (), "autostart", name, NULL);
#endif
}

static char *
entry_contents (const char *app_id, const char *program)
{
#ifdef __APPLE__
  g_autofree char *escaped = g_markup_escape_text (program, -1);
  return g_strdup_printf (
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n<dict>\n"
    "  <key>Label</key><string>%s</string>\n"
    "  <key>ProgramArguments</key><array><string>%s</string><string>--background</string></array>\n"
    "  <key>RunAtLoad</key><true/>\n"
    "</dict>\n</plist>\n", app_id, escaped);
#else
  g_autofree char *quoted = g_shell_quote (program);
  return g_strdup_printf (
    "[Desktop Entry]\n"
    "Type=Application\n"
    "Name=flickterm\n"
    "Comment=Keeps flickterm running, so its windows open at once\n"
    "Exec=%s --background\n"
    "Icon=%s\n"
    "NoDisplay=true\n"
    "X-GNOME-Autostart-enabled=true\n", quoted, app_id);
#endif
}

/* In a Flatpak sandbox an autostart file would name a path inside it: the
 * Background portal makes the login item instead. Its answer comes later,
 * as a Response signal; nothing here waits for it. */
static gboolean
portal_set (gboolean enabled, GError **error)
{
  g_autoptr (GDBusConnection) bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, error);
  GVariantBuilder options;
  const char *commandline[] = { "flickterm", "--background", NULL };

  if (bus == NULL)
    return FALSE;
  g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&options, "{sv}", "reason",
                         g_variant_new_string ("Keep flickterm running, so its windows open at once"));
  g_variant_builder_add (&options, "{sv}", "autostart", g_variant_new_boolean (enabled));
  g_variant_builder_add (&options, "{sv}", "commandline", g_variant_new_strv (commandline, -1));
  g_autoptr (GVariant) reply = g_dbus_connection_call_sync (
    bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
    "org.freedesktop.portal.Background", "RequestBackground",
    g_variant_new ("(sa{sv})", "", &options), G_VARIANT_TYPE ("(o)"),
    G_DBUS_CALL_FLAGS_NONE, -1, NULL, error);
  return reply != NULL;
}

gboolean
flick_autostart_set (const char *app_id, gboolean enabled, GError **error)
{
  g_autofree char *path = entry_path (app_id);

  if (flick_host_is_sandboxed ())
    return portal_set (enabled, error);

  if (!enabled)
    {
      if (g_unlink (path) != 0 && errno != ENOENT)
        {
          g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno), "%s: %s", path, g_strerror (errno));
          return FALSE;
        }
      return TRUE;
    }

  g_autofree char *program = flick_autostart_program_path ();
  if (program == NULL)
    program = g_build_filename (BINDIR, "flickterm", NULL);
  g_autofree char *dir = g_path_get_dirname (path);
  g_autofree char *contents = entry_contents (app_id, program);
  if (g_mkdir_with_parents (dir, 0700) != 0)
    {
      g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno), "%s: %s", dir, g_strerror (errno));
      return FALSE;
    }
  return g_file_set_contents (path, contents, -1, error);
}

#endif
