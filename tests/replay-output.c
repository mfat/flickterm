/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * For tests/replay_output.py: shows each file named on standard input as
 * the output of a program, in a terminal of its own in a window, and then
 * does what a user might: resize, scroll, select, copy, search, point at
 * links. Nothing here checks what is shown: it must not crash, nor warn.
 *
 * A line is "bytes FILE", "whole FILE" or "osc FILE" (what comes between an
 * OSC's start and its end). Each is printed first, so the last one printed
 * is the one that crashed. */
#include <gtk/gtk.h>
#include "gtkghostty.h"

static void
draw (GtkWidget *terminal, int width, int height)
{
  GtkSnapshot *snapshot = gtk_snapshot_new ();
  GskRenderNode *node;

  gtk_widget_measure (terminal, GTK_ORIENTATION_HORIZONTAL, -1, NULL, NULL, NULL, NULL);
  gtk_widget_measure (terminal, GTK_ORIENTATION_VERTICAL, width, NULL, NULL, NULL, NULL);
  gtk_widget_allocate (terminal, width, height, -1, NULL);
  GTK_WIDGET_GET_CLASS (terminal)->snapshot (terminal, snapshot);
  node = gtk_snapshot_free_to_node (snapshot);
  g_clear_pointer (&node, gsk_render_node_unref);
}

static void
replay (GtkWindow *window, const char *how, const guint8 *data, gsize length)
{
  GtkWidget *widget = gtk_ghostty_terminal_new ();
  GtkGhosttyTerminal *terminal = GTK_GHOSTTY_TERMINAL (widget);

  gtk_window_set_child (window, widget);
  draw (widget, 640, 400);
  if (g_str_equal (how, "osc"))
    gtk_ghostty_terminal_feed_data (terminal, (const guint8 *) "\033]", 2);
  if (g_str_equal (how, "bytes"))
    for (gsize i = 0; i < length; i++)
      gtk_ghostty_terminal_feed_data (terminal, data + i, 1);
  else
    gtk_ghostty_terminal_feed_data (terminal, data, length);
  if (g_str_equal (how, "osc"))
    gtk_ghostty_terminal_feed_data (terminal, (const guint8 *) "\033\\", 2);
  draw (widget, 640, 400);

  gtk_ghostty_terminal_select_all (terminal);
  gtk_ghostty_terminal_copy_clipboard (terminal);
  draw (widget, 200, 90);
  gtk_ghostty_terminal_scroll_lines (terminal, -5);
  gtk_ghostty_terminal_scroll_to_prompt (terminal, -1);
  for (int y = 5; y < 90; y += 20)
    for (int x = 5; x < 200; x += 40)
      {
        guint start, end;
        g_free (gtk_ghostty_terminal_hyperlink_at (terminal, x, y));
        g_free (gtk_ghostty_terminal_get_line_at (terminal, x, y, NULL));
        gtk_ghostty_terminal_hyperlink_extent_at (terminal, x, y, &start, &end);
      }
  g_free (gtk_ghostty_terminal_get_text (terminal));
  g_free (gtk_ghostty_terminal_get_selected_text (terminal));
  if (gtk_ghostty_terminal_search_set_pattern (terminal, "a", FALSE, FALSE))
    gtk_ghostty_terminal_search_find (terminal, TRUE);
  draw (widget, 900, 700);
  /* More output after whatever state the file left, then a clean slate. */
  gtk_ghostty_terminal_feed_data (terminal, (const guint8 *) "\r\nmore\r\n", 8);
  draw (widget, 640, 400);
  gtk_ghostty_terminal_reset (terminal);
  draw (widget, 640, 400);
  while (g_main_context_iteration (NULL, FALSE))
    ;
  gtk_window_set_child (window, NULL);
}

int
main (void)
{
  char line[4096];
  GtkWidget *window;

  gtk_init ();
  window = gtk_window_new ();
  gtk_window_present (GTK_WINDOW (window));
  while (fgets (line, sizeof line, stdin) != NULL)
    {
      char *file = strchr (g_strchomp (line), ' ');
      char *data;
      gsize length;
      GError *error = NULL;

      puts (line);
      fflush (stdout);
      if (file == NULL)
        return 2;
      *file++ = '\0';
      if (!g_file_get_contents (file, &data, &length, &error))
        {
          fprintf (stderr, "%s\n", error->message);
          return 2;
        }
      replay (GTK_WINDOW (window), line, (const guint8 *) data, length);
      g_free (data);
    }
  gtk_window_destroy (GTK_WINDOW (window));
  return 0;
}
