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
  GtkCssProvider *window_css;     /* the window in the theme's colours */
  gboolean cursor_blink;
  guint scrollback_lines;
  guint padding;
  guint wheel_lines, touchpad_speed;   /* the latter in percent */
  gboolean scroll_on_keystroke, scroll_on_output;
  gboolean copy_on_select, right_click_paste;
  GtkGhosttyEraseBinding backspace, delete;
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

static void update_window_css (FlickAppearance *self);

/* Follow the settings (and the style: light or dark). */
static GtkGhosttyEraseBinding
erase_binding (FlickAppearance *self, const char *key)
{
  g_autofree char *value = get_string (self, key, "auto");
  return g_str_equal (value, "ascii-backspace") ? GTK_GHOSTTY_ERASE_ASCII_BACKSPACE
         : g_str_equal (value, "ascii-delete") ? GTK_GHOSTTY_ERASE_ASCII_DELETE
         : g_str_equal (value, "delete-sequence") ? GTK_GHOSTTY_ERASE_DELETE_SEQUENCE
         : GTK_GHOSTTY_ERASE_AUTO;
}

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
  gboolean same = self->settings != NULL && g_settings_get_boolean (self->settings, "theme-same");
  g_autofree char *name = dark && !same ? get_string (self, "theme-dark", FLICK_DEFAULT_DARK_THEME)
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
  self->padding = self->settings != NULL ? g_settings_get_uint (self->settings, "padding") : 8;
  self->scroll_on_keystroke = self->settings == NULL || g_settings_get_boolean (self->settings, "scroll-on-keystroke");
  self->scroll_on_output = self->settings != NULL && g_settings_get_boolean (self->settings, "scroll-on-output");
  self->wheel_lines = self->settings != NULL ? g_settings_get_uint (self->settings, "wheel-scroll-lines") : 3;
  self->touchpad_speed = self->settings != NULL ? g_settings_get_uint (self->settings, "touchpad-scroll-speed") : 100;
  self->copy_on_select = self->settings != NULL && g_settings_get_boolean (self->settings, "copy-on-select");
  self->right_click_paste = self->settings != NULL && g_settings_get_boolean (self->settings, "right-click-paste");
  self->backspace = erase_binding (self, "backspace-binding");
  self->delete = erase_binding (self, "delete-binding");
  self->scrollback_lines = self->settings != NULL ? g_settings_get_uint (self->settings, "scrollback-lines")
                                                  : 10000;
  update_window_css (self);
}

static char *
css_color (const GdkRGBA *color)
{
  return g_strdup_printf ("rgb(%d,%d,%d)", (int) (color->red * 255 + 0.5),
                          (int) (color->green * 255 + 0.5), (int) (color->blue * 255 + 0.5));
}

/* The window's bars in the theme's colours (as Ptyxis does): the
 * background a shade off the terminal's, towards its text, so bars and
 * terminal read as one surface but still part. */
static void
update_window_css (FlickAppearance *self)
{
  gboolean follow = self->settings == NULL || g_settings_get_boolean (self->settings, "window-follows-theme");
  const FlickTheme *theme = self->theme;
  g_autofree char *css = NULL;

  if (self->window_css == NULL)
    {
      self->window_css = gtk_css_provider_new ();
      gtk_style_context_add_provider_for_display (gdk_display_get_default (), GTK_STYLE_PROVIDER (self->window_css),
                                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
  if (follow && theme != NULL && theme->has_background && theme->has_foreground)
    {
      GdkRGBA bar = theme->background;
      double shade = flick_theme_is_dark (theme) ? 0.07 : 0.05;
      bar.red += (theme->foreground.red - bar.red) * shade;
      bar.green += (theme->foreground.green - bar.green) * shade;
      bar.blue += (theme->foreground.blue - bar.blue) * shade;
      g_autofree char *bg = css_color (&bar);
      g_autofree char *term = css_color (&theme->background);
      g_autofree char *fg = css_color (&theme->foreground);
      css = g_strdup_printf (
        "window.flick-window headerbar, window.flick-window tabbar .box,"
        " window.flick-window .window-bar, window.flick-window .pane-header { background-color: %s; color: %s; box-shadow: none; }"
        " window.flick-window toolbarview, window.flick-window tabview { background-color: %s; }"
        " window.flick-window headerbar:backdrop, window.flick-window tabbar .box:backdrop,"
        " window.flick-window .window-bar:backdrop { color: alpha(%s, 0.6); }",
        bg, fg, term, fg);
    }
  gtk_css_provider_load_from_string (self->window_css, css != NULL ? css : "");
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
    "color-scheme", "theme-same", "theme-light", "theme-dark", "font", "cursor-shape", "cursor-blink",
    "scrollback-lines", "window-follows-theme", "padding", "scroll-on-keystroke", "scroll-on-output",
    "wheel-scroll-lines", "touchpad-scroll-speed", "copy-on-select", "right-click-paste",
    "backspace-binding", "delete-binding", NULL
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
  gtk_ghostty_terminal_set_padding (terminal, self->padding, self->padding);
  gtk_ghostty_terminal_set_scroll_on_keystroke (terminal, self->scroll_on_keystroke);
  gtk_ghostty_terminal_set_scroll_on_output (terminal, self->scroll_on_output);
  gtk_ghostty_terminal_set_wheel_scroll_lines (terminal, self->wheel_lines);
  gtk_ghostty_terminal_set_touchpad_scroll_speed (terminal, self->touchpad_speed / 100.0);
  gtk_ghostty_terminal_set_copy_on_select (terminal, self->copy_on_select);
  gtk_ghostty_terminal_set_right_click_paste (terminal, self->right_click_paste);
  gtk_ghostty_terminal_set_backspace_binding (terminal, self->backspace);
  gtk_ghostty_terminal_set_delete_binding (terminal, self->delete);
}

void
flick_appearance_apply_profile (FlickAppearance    *self,
                                GtkGhosttyTerminal *terminal,
                                const char         *font,
                                const char         *theme_light,
                                const char         *theme_dark)
{
  gboolean dark = adw_style_manager_get_dark (adw_style_manager_get_default ());
  const char *name = dark ? theme_dark : theme_light;
  g_autoptr (FlickTheme) theme = name != NULL && *name != '\0' ? flick_theme_load (name) : NULL;

  flick_appearance_apply (self, terminal);
  if (theme != NULL)
    gtk_ghostty_terminal_set_colors (terminal,
                                     theme->has_foreground ? &theme->foreground : NULL,
                                     theme->has_background ? &theme->background : NULL,
                                     theme->has_cursor ? &theme->cursor : NULL,
                                     theme->palette_size > 0 ? theme->palette : NULL,
                                     theme->palette_size);
  if (font != NULL && *font != '\0')
    {
      PangoFontDescription *desc = pango_font_description_from_string (font);
      gtk_ghostty_terminal_set_font_desc (terminal, desc);
      pango_font_description_free (desc);
    }
}

void
flick_appearance_add_display (FlickAppearance *self,
                              GdkDisplay      *display)
{
  g_return_if_fail (FLICK_IS_APPEARANCE (self));
  update_window_css (self);   /* makes the provider if needed */
  gtk_style_context_add_provider_for_display (display, GTK_STYLE_PROVIDER (self->window_css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}
