/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <adwaita.h>

#include "flick-appearance.h"
#include "flick-application.h"
#include "flick-fonts.h"
#include "flick-theme.h"

struct _FlickAppearance
{
  GObject parent_instance;

  GSettings *settings;            /* not ours: the application's, may be NULL */
  FlickTheme *theme;              /* for the current style; NULL: gtkghostty's colours */
  PangoFontDescription *font;     /* NULL: gtkghostty's default */
  GtkGhosttyCursorShape cursor_shape;
  gboolean cursor_blink;
  guint scrollback_lines;
};

G_DEFINE_FINAL_TYPE (FlickAppearance, flick_appearance, G_TYPE_OBJECT)

enum { SIGNAL_CHANGED, N_SIGNALS };
static guint signals[N_SIGNALS];

static char *
get_string (FlickAppearance *self, const char *key, const char *fallback)
{
  char *value = self->settings != NULL ? g_settings_get_string (self->settings, key) : NULL;

  if (value == NULL || *value == '\0')
    {
      g_free (value);
      value = g_strdup (fallback);
    }
  return value;
}

/* Follow the settings (and the style: light or dark). */
static void
reload (FlickAppearance *self)
{
  AdwStyleManager *style = adw_style_manager_get_default ();
  g_autofree char *scheme = get_string (self, "color-scheme", "default");
  g_autofree char *shape = get_string (self, "cursor-shape", "block");
  g_autofree char *font = get_string (self, "font", "");

  adw_style_manager_set_color_scheme (style, g_str_equal (scheme, "light") ? ADW_COLOR_SCHEME_FORCE_LIGHT
                                             : g_str_equal (scheme, "dark") ? ADW_COLOR_SCHEME_FORCE_DARK
                                             : ADW_COLOR_SCHEME_DEFAULT);

  gboolean dark = adw_style_manager_get_dark (style);
  g_autofree char *name = dark ? get_string (self, "theme-dark", FLICK_DEFAULT_DARK_THEME)
                               : get_string (self, "theme-light", FLICK_DEFAULT_LIGHT_THEME);
  g_clear_pointer (&self->theme, flick_theme_free);
  self->theme = flick_theme_load (name);
  if (self->theme == NULL)   /* gone (a user theme deleted): the default for this style */
    self->theme = flick_theme_load (dark ? FLICK_DEFAULT_DARK_THEME : FLICK_DEFAULT_LIGHT_THEME);

  g_clear_pointer (&self->font, pango_font_description_free);
  if (*font == '\0')
    flick_fonts_ensure ();   /* the default: the bundled JetBrains Mono */
  self->font = pango_font_description_from_string (*font != '\0' ? font : FLICK_DEFAULT_FONT);

  self->cursor_shape = g_str_equal (shape, "ibeam") ? GTK_GHOSTTY_CURSOR_SHAPE_IBEAM
                       : g_str_equal (shape, "underline") ? GTK_GHOSTTY_CURSOR_SHAPE_UNDERLINE
                       : GTK_GHOSTTY_CURSOR_SHAPE_BLOCK;
  self->cursor_blink = self->settings == NULL || g_settings_get_boolean (self->settings, "cursor-blink");
  self->scrollback_lines = self->settings != NULL ? g_settings_get_uint (self->settings, "scrollback-lines")
                                                  : 10000;
}

static void
on_changed (FlickAppearance *self)
{
  reload (self);
  g_signal_emit (self, signals[SIGNAL_CHANGED], 0);
}

static void
on_setting_changed (GSettings *settings, const char *key, FlickAppearance *self)
{
  static const char * const keys[] = {
    "color-scheme", "theme-light", "theme-dark", "font", "cursor-shape", "cursor-blink",
    "scrollback-lines", NULL
  };
  if (g_strv_contains (keys, key))
    on_changed (self);
}

static void
flick_appearance_finalize (GObject *object)
{
  FlickAppearance *self = FLICK_APPEARANCE (object);

  flick_theme_free (self->theme);
  g_clear_pointer (&self->font, pango_font_description_free);
  G_OBJECT_CLASS (flick_appearance_parent_class)->finalize (object);
}

static void
flick_appearance_class_init (FlickAppearanceClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = flick_appearance_finalize;
  signals[SIGNAL_CHANGED] = g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                          0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
flick_appearance_init (FlickAppearance *self)
{
}

FlickAppearance *
flick_appearance_get_default (void)
{
  static FlickAppearance *appearance;

  if (appearance == NULL)
    {
      GApplication *app = g_application_get_default ();

      appearance = g_object_new (FLICK_TYPE_APPEARANCE, NULL);
      appearance->settings = FLICK_IS_APPLICATION (app)
                             ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
      if (appearance->settings != NULL)
        g_signal_connect (appearance->settings, "changed", G_CALLBACK (on_setting_changed), appearance);
      g_signal_connect_swapped (adw_style_manager_get_default (), "notify::dark",
                                G_CALLBACK (on_changed), appearance);
      reload (appearance);
    }
  return appearance;
}

void
flick_appearance_apply (FlickAppearance    *self,
                        GtkGhosttyTerminal *terminal)
{
  const FlickTheme *theme = self->theme;

  if (theme != NULL)
    gtk_ghostty_terminal_set_colors (terminal,
                                     theme->has_foreground ? &theme->foreground : NULL,
                                     theme->has_background ? &theme->background : NULL,
                                     theme->has_cursor ? &theme->cursor : NULL,
                                     theme->palette_size > 0 ? theme->palette : NULL,
                                     theme->palette_size);
  gtk_ghostty_terminal_set_font_desc (terminal, self->font);
  gtk_ghostty_terminal_set_cursor_shape (terminal, self->cursor_shape);
  gtk_ghostty_terminal_set_cursor_blink (terminal, self->cursor_blink);
  gtk_ghostty_terminal_set_scrollback_lines (terminal, self->scrollback_lines);
}
