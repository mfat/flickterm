/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-theme.h"
#include "flick-theme-preview.h"

#define DEFAULT_FG ((GdkRGBA) { 0.85, 0.85, 0.85, 1 })
#define DEFAULT_BG ((GdkRGBA) { 0.12, 0.12, 0.12, 1 })

static GdkRGBA
fg_of (const FlickTheme *theme)
{
  return theme != NULL && theme->has_foreground ? theme->foreground : DEFAULT_FG;
}

static GdkRGBA
bg_of (const FlickTheme *theme)
{
  return theme != NULL && theme->has_background ? theme->background : DEFAULT_BG;
}

/* Palette entry @i (0-15), or the foreground where the theme has none. */
static GdkRGBA
color_of (const FlickTheme *theme, guint i)
{
  return theme != NULL && i < theme->palette_size ? theme->palette[i] : fg_of (theme);
}

static void
rounded_rect (cairo_t *cr, double x, double y, double w, double h, double r)
{
  cairo_new_sub_path (cr);
  cairo_arc (cr, x + w - r, y + r, r, -G_PI / 2, 0);
  cairo_arc (cr, x + w - r, y + h - r, r, 0, G_PI / 2);
  cairo_arc (cr, x + r, y + h - r, r, G_PI / 2, G_PI);
  cairo_arc (cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
  cairo_close_path (cr);
}

/* ------------------------------------------------ the sample terminal */

/* Text runs: palette index (-1 foreground), bold, text. A NULL text ends a line. */
typedef struct { int color; gboolean bold; const char *text; } Run;

static const Run sample[] = {
  { 2, TRUE, "you@host" }, { -1, FALSE, ":" }, { 4, TRUE, "~/project" }, { -1, FALSE, "$ ls" }, { 0, FALSE, NULL },
  { 4, TRUE, "docs" }, { -1, FALSE, "  " }, { 4, TRUE, "src" }, { -1, FALSE, "  " }, { 2, TRUE, "build.sh" },
  { -1, FALSE, "  README.md" }, { 0, FALSE, NULL },
  { 2, TRUE, "you@host" }, { -1, FALSE, ":" }, { 4, TRUE, "~/project" }, { -1, FALSE, "$ git status -s" },
  { 0, FALSE, NULL },
  { 1, FALSE, " M " }, { -1, FALSE, "src/main.c" }, { 0, FALSE, NULL },
  { 2, FALSE, "A  " }, { -1, FALSE, "docs/guide.md" }, { 0, FALSE, NULL },
  { 3, FALSE, "?? " }, { -1, FALSE, "notes.txt" }, { 0, FALSE, NULL },
};

typedef struct {
  GSettings *settings;
  const char *key;          /* "theme-light" or "theme-dark" */
  FlickTheme *theme;
} Sample;

static void
draw_sample (GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
  Sample *sample_data = data;
  const FlickTheme *theme = sample_data->theme;
  GdkRGBA bg = bg_of (theme), fg = fg_of (theme), cursor;
  PangoLayout *layout = gtk_widget_create_pango_layout (GTK_WIDGET (area), NULL);
  PangoFontDescription *font = pango_font_description_from_string ("JetBrains Mono, Monospace 9");
  double x = 10, y = 8;
  int line_height = 0;

  rounded_rect (cr, 0.5, 0.5, width - 1, height - 1, 8);
  gdk_cairo_set_source_rgba (cr, &bg);
  cairo_fill_preserve (cr);
  cairo_set_source_rgba (cr, 0.5, 0.5, 0.5, 0.3);   /* an edge, for a background like the page's */
  cairo_set_line_width (cr, 1);
  cairo_stroke (cr);
  pango_layout_set_font_description (layout, font);
  for (gsize i = 0; i < G_N_ELEMENTS (sample); i++)
    {
      GdkRGBA color;
      int w, h;

      if (sample[i].text == NULL)
        {
          x = 10;
          y += line_height;
          continue;
        }
      color = sample[i].color < 0 ? fg : color_of (theme, (guint) sample[i].color);
      pango_font_description_set_weight (font, sample[i].bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
      pango_layout_set_font_description (layout, font);
      pango_layout_set_text (layout, sample[i].text, -1);
      pango_layout_get_pixel_size (layout, &w, &h);
      line_height = MAX (line_height, h);
      gdk_cairo_set_source_rgba (cr, &color);
      cairo_move_to (cr, x, y);
      pango_cairo_show_layout (cr, layout);
      x += w;
    }
  /* A prompt with the cursor. */
  cursor = theme != NULL && theme->has_cursor ? theme->cursor : fg;
  pango_font_description_set_weight (font, PANGO_WEIGHT_BOLD);
  pango_layout_set_font_description (layout, font);
  pango_layout_set_text (layout, "$ ", -1);
  gdk_cairo_set_source_rgba (cr, &fg);
  cairo_move_to (cr, 10, y);
  pango_cairo_show_layout (cr, layout);
  {
    int w, h;
    pango_layout_get_pixel_size (layout, &w, &h);
    gdk_cairo_set_source_rgba (cr, &cursor);
    cairo_rectangle (cr, 10 + w, y + 1, h * 0.55, h - 2);
    cairo_fill (cr);
  }
  /* The 16 colors along the bottom. */
  {
    double size = (width - 20.0) / 16.0;
    double strip = MIN (size * 0.6, 10.0);   /* a wide preview must not grow it over the text */
    for (guint i = 0; i < 16; i++)
      {
        GdkRGBA color = color_of (theme, i);
        gdk_cairo_set_source_rgba (cr, &color);
        cairo_rectangle (cr, 10 + i * size, height - 8 - strip, size, strip);
        cairo_fill (cr);
      }
  }
  pango_font_description_free (font);
  g_object_unref (layout);
}

static void
sample_free (gpointer data)
{
  Sample *sample_data = data;
  g_clear_pointer (&sample_data->theme, flick_theme_free);
  g_free (sample_data);
}

static void
reload (Sample *sample_data, GtkWidget *area)
{
  gboolean same = g_settings_get_boolean (sample_data->settings, "theme-same");
  g_autofree char *name = g_settings_get_string (sample_data->settings, same ? "theme-light" : sample_data->key);
  g_clear_pointer (&sample_data->theme, flick_theme_free);
  sample_data->theme = flick_theme_load (name);
  gtk_widget_queue_draw (area);
}

static void
on_theme_changed (GSettings *settings, const char *key, GtkWidget *area)
{
  reload (g_object_get_data (G_OBJECT (area), "flick-sample"), area);
}

/* Which of the two is in use now, said in its label (colours untouched:
 * they are what is being previewed). */
static void
on_dark_changed (AdwStyleManager *style, GParamSpec *pspec, GtkWidget *card)
{
  gboolean dark = adw_style_manager_get_dark (style);
  GSettings *settings = g_object_get_data (G_OBJECT (card), "flick-settings");
  gboolean same = g_settings_get_boolean (settings, "theme-same");
  GtkLabel *light_label = g_object_get_data (G_OBJECT (card), "flick-light-label");
  GtkLabel *dark_label = g_object_get_data (G_OBJECT (card), "flick-dark-label");

  /* One theme for both: one sample. */
  gtk_widget_set_visible (gtk_widget_get_parent (GTK_WIDGET (dark_label)), !same);
  if (same)
    gtk_label_set_label (light_label, _("Light and Dark Style"));
  else
    gtk_label_set_label (light_label, dark ? _("Light Style") : _("Light Style · In Use"));
  gtk_label_set_label (dark_label, dark ? _("Dark Style · In Use") : _("Dark Style"));
}

static void
on_same_changed (GSettings *settings, const char *key, GtkWidget *card)
{
  on_dark_changed (adw_style_manager_get_default (), NULL, card);
}

static GtkWidget *
sample_box (GSettings *settings, const char *key, const char *title)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *label = gtk_label_new (title);
  GtkWidget *area = gtk_drawing_area_new ();
  Sample *sample_data = g_new0 (Sample, 1);
  g_autofree char *signal = g_strconcat ("changed::", key, NULL);

  sample_data->settings = settings;
  sample_data->key = key;
  gtk_widget_add_css_class (label, "caption-heading");
  gtk_widget_set_halign (label, GTK_ALIGN_START);
  gtk_drawing_area_set_content_height (GTK_DRAWING_AREA (area), 146);
  gtk_widget_set_hexpand (area, TRUE);
  g_object_set_data_full (G_OBJECT (area), "flick-sample", sample_data, sample_free);
  gtk_drawing_area_set_draw_func (GTK_DRAWING_AREA (area), draw_sample, sample_data, NULL);
  g_signal_connect_object (settings, signal, G_CALLBACK (on_theme_changed), area, 0);
  g_signal_connect_object (settings, "changed::theme-same", G_CALLBACK (on_theme_changed), area, 0);
  if (g_str_equal (key, "theme-dark"))   /* with "same", the light theme draws here too */
    g_signal_connect_object (settings, "changed::theme-light", G_CALLBACK (on_theme_changed), area, 0);
  reload (sample_data, area);
  gtk_box_append (GTK_BOX (box), label);
  gtk_box_append (GTK_BOX (box), area);
  g_object_set_data (G_OBJECT (box), "flick-label", label);
  return box;
}

GtkWidget *
flick_theme_preview_new (GSettings *settings)
{
  GtkWidget *card = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *light = sample_box (settings, "theme-light", _("Light Style"));
  GtkWidget *dark = sample_box (settings, "theme-dark", _("Dark Style"));
  AdwStyleManager *style = adw_style_manager_get_default ();

  gtk_box_set_homogeneous (GTK_BOX (card), TRUE);
  gtk_widget_set_margin_top (card, 12);
  gtk_box_append (GTK_BOX (card), light);
  gtk_box_append (GTK_BOX (card), dark);
  g_object_set_data (G_OBJECT (card), "flick-light-label", g_object_get_data (G_OBJECT (light), "flick-label"));
  g_object_set_data (G_OBJECT (card), "flick-dark-label", g_object_get_data (G_OBJECT (dark), "flick-label"));
  g_object_set_data (G_OBJECT (card), "flick-settings", settings);
  g_signal_connect_object (style, "notify::dark", G_CALLBACK (on_dark_changed), card, 0);
  g_signal_connect_object (settings, "changed::theme-same", G_CALLBACK (on_same_changed), card, 0);
  on_dark_changed (style, NULL, card);
  return card;
}

/* ------------------------------------------------ swatches in the list */

static void
draw_swatch (GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
  const FlickTheme *theme = g_object_get_data (G_OBJECT (area), "flick-theme");
  GdkRGBA bg = bg_of (theme), fg = fg_of (theme);
  static const guint dots[] = { 1, 2, 3, 4, 5, 6 };
  PangoLayout *layout;
  PangoFontDescription *font;
  int w, h;

  rounded_rect (cr, 0.5, 0.5, width - 1, height - 1, 4);
  gdk_cairo_set_source_rgba (cr, &bg);
  cairo_fill_preserve (cr);
  cairo_set_source_rgba (cr, 0.5, 0.5, 0.5, 0.35);
  cairo_set_line_width (cr, 1);
  cairo_stroke (cr);
  layout = gtk_widget_create_pango_layout (GTK_WIDGET (area), "Aa");
  font = pango_font_description_from_string ("Monospace Bold 8");
  pango_layout_set_font_description (layout, font);
  pango_layout_get_pixel_size (layout, &w, &h);
  gdk_cairo_set_source_rgba (cr, &fg);
  cairo_move_to (cr, 5, (height - h) / 2.0);
  pango_cairo_show_layout (cr, layout);
  for (guint i = 0; i < G_N_ELEMENTS (dots); i++)
    {
      GdkRGBA color = color_of (theme, dots[i]);
      gdk_cairo_set_source_rgba (cr, &color);
      cairo_arc (cr, 9 + w + i * 7.0, height / 2.0, 2.5, 0, 2 * G_PI);
      cairo_fill (cr);
    }
  pango_font_description_free (font);
  g_object_unref (layout);
}

static void
on_setup (GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *swatch = gtk_drawing_area_new ();
  GtkWidget *label = gtk_label_new (NULL);

  gtk_drawing_area_set_content_width (GTK_DRAWING_AREA (swatch), 72);
  gtk_drawing_area_set_content_height (GTK_DRAWING_AREA (swatch), 20);
  gtk_drawing_area_set_draw_func (GTK_DRAWING_AREA (swatch), draw_swatch, NULL, NULL);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
  gtk_box_append (GTK_BOX (box), swatch);
  gtk_box_append (GTK_BOX (box), label);
  gtk_list_item_set_child (item, box);
}

static void
on_bind (GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
  GtkWidget *box = gtk_list_item_get_child (item);
  GtkWidget *swatch = gtk_widget_get_first_child (box);
  GtkWidget *label = gtk_widget_get_next_sibling (swatch);
  const char *name = gtk_string_object_get_string (GTK_STRING_OBJECT (gtk_list_item_get_item (item)));

  gtk_label_set_label (GTK_LABEL (label), name);
  /* Loaded as rows come into view (the list is long and recycles rows). */
  g_object_set_data_full (G_OBJECT (swatch), "flick-theme", flick_theme_load (name),
                          (GDestroyNotify) flick_theme_free);
  gtk_widget_queue_draw (swatch);
}

GtkListItemFactory *
flick_theme_swatch_factory_new (void)
{
  GtkListItemFactory *factory = gtk_signal_list_item_factory_new ();
  g_signal_connect (factory, "setup", G_CALLBACK (on_setup), NULL);
  g_signal_connect (factory, "bind", G_CALLBACK (on_bind), NULL);
  return factory;
}

static const char *
current_key (GSettings *settings)
{
  return adw_style_manager_get_dark (adw_style_manager_get_default ())
         && !g_settings_get_boolean (settings, "theme-same") ? "theme-dark" : "theme-light";
}

static void
choose_theme (GtkGridView *grid, guint position, GSettings *settings)
{
  g_autoptr (GtkStringObject) item = g_list_model_get_item (G_LIST_MODEL (gtk_grid_view_get_model (grid)), position);
  if (item != NULL)
    {
      g_settings_set_string (settings, current_key (settings), gtk_string_object_get_string (item));
      gtk_popover_popdown (GTK_POPOVER (gtk_widget_get_ancestor (GTK_WIDGET (grid), GTK_TYPE_POPOVER)));
    }
}

/* A tile: the theme's background with a word of its text and its colors. Its
 * name is in the tooltip. */
static void
draw_tile (GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
  const FlickTheme *theme = g_object_get_data (G_OBJECT (area), "flick-theme");
  GdkRGBA bg = bg_of (theme), fg = fg_of (theme);
  PangoLayout *layout;
  PangoFontDescription *font;
  enum { DOTS = 6, MARGIN = 14 };
  double radius = 6, step = (width - 2 * MARGIN - 2 * radius) / (DOTS - 1);
  int text_height;

  rounded_rect (cr, 0.5, 0.5, width - 1, height - 1, 8);
  gdk_cairo_set_source_rgba (cr, &bg);
  cairo_fill_preserve (cr);
  cairo_set_source_rgba (cr, 0.5, 0.5, 0.5, 0.35);
  cairo_set_line_width (cr, 1);
  cairo_stroke (cr);
  if (g_object_get_data (G_OBJECT (area), "flick-current") != NULL)
    {
      GdkRGBA *accent = adw_style_manager_get_accent_color_rgba (adw_style_manager_get_default ());
      rounded_rect (cr, 1.5, 1.5, width - 3, height - 3, 7);
      gdk_cairo_set_source_rgba (cr, accent);
      cairo_set_line_width (cr, 3);
      cairo_stroke (cr);
      gdk_rgba_free (accent);
    }
  layout = gtk_widget_create_pango_layout (GTK_WIDGET (area), "Aa");
  font = pango_font_description_from_string ("Monospace Bold 18");
  pango_layout_set_font_description (layout, font);
  pango_layout_get_pixel_size (layout, NULL, &text_height);
  gdk_cairo_set_source_rgba (cr, &fg);
  cairo_move_to (cr, MARGIN, (height - MARGIN - 2 * radius - text_height) / 2.0);
  pango_cairo_show_layout (cr, layout);
  for (guint i = 0; i < DOTS; i++)
    {
      GdkRGBA color = color_of (theme, i + 1);   /* red to cyan */
      gdk_cairo_set_source_rgba (cr, &color);
      cairo_arc (cr, MARGIN + radius + i * step, height - MARGIN - radius, radius, 0, 2 * G_PI);
      cairo_fill (cr);
    }
  pango_font_description_free (font);
  g_object_unref (layout);
}

static void
setup_tile (GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
  GtkWidget *tile = gtk_drawing_area_new ();

  gtk_drawing_area_set_content_width (GTK_DRAWING_AREA (tile), 136);
  gtk_drawing_area_set_content_height (GTK_DRAWING_AREA (tile), 88);
  gtk_drawing_area_set_draw_func (GTK_DRAWING_AREA (tile), draw_tile, NULL, NULL);
  gtk_list_item_set_child (item, tile);
}

/* @data: the name of the theme in use, which gets a ring. */
static void
bind_tile (GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
  GtkWidget *tile = gtk_list_item_get_child (item);
  const char *name = gtk_string_object_get_string (GTK_STRING_OBJECT (gtk_list_item_get_item (item)));

  gtk_widget_set_tooltip_text (tile, name);
  g_object_set_data (G_OBJECT (tile), "flick-current", GINT_TO_POINTER (g_strcmp0 (name, data) == 0));
  gtk_list_item_set_accessible_label (item, name);
  g_object_set_data_full (G_OBJECT (tile), "flick-theme", flick_theme_load (name), (GDestroyNotify) flick_theme_free);
  gtk_widget_queue_draw (tile);
}

/* Rebuild on open so newly installed themes and style changes are reflected. */
static void
show_themes (GtkPopover *popover, GSettings *settings)
{
  g_auto (GStrv) names = flick_theme_list ();
  g_autofree char *current = g_settings_get_string (settings, current_key (settings));
  GtkStringList *strings = gtk_string_list_new ((const char * const *) names);
  GtkStringFilter *filter = gtk_string_filter_new (gtk_property_expression_new (GTK_TYPE_STRING_OBJECT, NULL, "string"));
  GtkFilterListModel *model = gtk_filter_list_model_new (G_LIST_MODEL (strings), GTK_FILTER (filter));
  GtkNoSelection *selection = gtk_no_selection_new (G_LIST_MODEL (model));
  GtkListItemFactory *factory = gtk_signal_list_item_factory_new ();
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  GtkWidget *search = gtk_search_entry_new ();
  GtkWidget *scroll = gtk_scrolled_window_new ();
  GtkWidget *grid = gtk_grid_view_new (GTK_SELECTION_MODEL (selection), factory);

  g_signal_connect (factory, "setup", G_CALLBACK (setup_tile), NULL);
  g_signal_connect_data (factory, "bind", G_CALLBACK (bind_tile), g_strdup (current), (GClosureNotify) (GCallback) g_free, 0);
  g_signal_connect_object (grid, "activate", G_CALLBACK (choose_theme), settings, 0);
  gtk_grid_view_set_min_columns (GTK_GRID_VIEW (grid), 3);
  gtk_grid_view_set_max_columns (GTK_GRID_VIEW (grid), 3);
  gtk_grid_view_set_single_click_activate (GTK_GRID_VIEW (grid), TRUE);
  gtk_search_entry_set_placeholder_text (GTK_SEARCH_ENTRY (search), _("Search themes"));
  /* It keeps Escape to itself. */
  g_signal_connect_object (search, "stop-search", G_CALLBACK (gtk_popover_popdown), popover, G_CONNECT_SWAPPED);
  g_object_bind_property (search, "text", filter, "search", G_BINDING_DEFAULT);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_size_request (scroll, -1, 400);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scroll), grid);
  gtk_box_append (GTK_BOX (box), search);
  gtk_box_append (GTK_BOX (box), scroll);
  gtk_popover_set_child (popover, box);
  for (guint i = 0; names[i] != NULL; i++)
    if (g_str_equal (names[i], current))
      gtk_grid_view_scroll_to (GTK_GRID_VIEW (grid), i, GTK_LIST_SCROLL_NONE, NULL);
  gtk_widget_grab_focus (search);
}

GtkWidget *
flick_theme_button_new (GSettings *settings)
{
  GtkWidget *button = gtk_menu_button_new ();
  GtkWidget *popover = gtk_popover_new ();
  gtk_menu_button_set_icon_name (GTK_MENU_BUTTON (button), "flickterm-brush-monitor-symbolic");
  gtk_widget_set_tooltip_text (button, _("Terminal Theme"));
  gtk_menu_button_set_popover (GTK_MENU_BUTTON (button), popover);
  g_signal_connect_object (popover, "show", G_CALLBACK (show_themes), settings, 0);
  return button;
}
