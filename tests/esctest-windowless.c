/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * For tests/esctest.py: runs a program in a bare libghostty-vt terminal of
 * 80x25, with nothing of gtkghostty or flickterm. What esctest finds here is
 * the library's; what it finds only in flickterm is ours.
 *
 *   esctest-windowless PROGRAM [ARGUMENTS...]     (needs esctest-checksums preloaded) */
#include <errno.h>
#include <pty.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ghostty/vt.h>

enum { COLUMNS = 80, ROWS = 25, CELL_WIDTH = 10, CELL_HEIGHT = 20 };

static void
on_write_pty (GhosttyTerminal terminal, void *userdata, const uint8_t *data, size_t length)
{
  (void) terminal;
  while (length > 0)
    {
      ssize_t n = write (*(int *) userdata, data, length);
      if (n < 0 && errno == EINTR)
        continue;
      if (n < 0)
        return;
      data += n;
      length -= (size_t) n;
    }
}

static bool
on_size (GhosttyTerminal terminal, void *userdata, GhosttySizeReportSize *out)
{
  (void) terminal;
  (void) userdata;
  *out = (GhosttySizeReportSize) { ROWS, COLUMNS, CELL_WIDTH, CELL_HEIGHT };
  return true;
}

/* As gtkghostty: the library's own answer. */
static bool
on_device_attributes (GhosttyTerminal terminal, void *userdata, GhosttyDeviceAttributes *out)
{
  (void) terminal;
  (void) userdata;
  (void) out;
  return false;
}

int
main (int argc, char **argv)
{
  struct winsize size = { ROWS, COLUMNS, COLUMNS * CELL_WIDTH, ROWS * CELL_HEIGHT };
  GhosttyTerminal terminal;
  uint8_t buffer[4096];
  int pty, status;
  pid_t child;

  if (argc < 2)
    return 2;
  child = forkpty (&pty, NULL, NULL, &size);
  if (child < 0)
    return 2;
  if (child == 0)
    {
      execvp (argv[1], argv + 1);
      _exit (127);
    }
  if (ghostty_terminal_new (NULL, &terminal, COLUMNS, ROWS) != GHOSTTY_SUCCESS)
    return 2;
  ghostty_terminal_set (terminal, GHOSTTY_TERMINAL_OPT_USERDATA, &pty);
  ghostty_terminal_set (terminal, GHOSTTY_TERMINAL_OPT_WRITE_PTY, (const void *) on_write_pty);
  ghostty_terminal_set (terminal, GHOSTTY_TERMINAL_OPT_SIZE, (const void *) on_size);
  ghostty_terminal_set (terminal, GHOSTTY_TERMINAL_OPT_DEVICE_ATTRIBUTES, (const void *) on_device_attributes);
  for (;;)
    {
      ssize_t n = read (pty, buffer, sizeof buffer);
      if (n < 0 && errno == EINTR)
        continue;
      if (n <= 0)   /* EIO on Linux when the program is gone */
        break;
      ghostty_terminal_vt_write (terminal, buffer, (size_t) n);
    }
  ghostty_terminal_free (terminal);
  if (waitpid (child, &status, 0) != child || !WIFEXITED (status))
    return 2;
  return WEXITSTATUS (status);
}
