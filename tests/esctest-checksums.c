/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * For tests/esctest.py, preloaded into flickterm: every terminal it makes
 * answers DECRQCRA, with which esctest reads the screen. Programs could read
 * everything on it that way, so flickterm itself has no switch for this. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <ghostty/vt.h>

GhosttyResult
ghostty_terminal_new (const GhosttyAllocator *allocator, GhosttyTerminal *terminal, uint16_t cols, uint16_t rows)
{
  GhosttyResult (*real) (const GhosttyAllocator *, GhosttyTerminal *, uint16_t, uint16_t);
  bool on = true;
  uint8_t as_xterm = 23;   /* what esctest expects with --xterm-checksum=411 */
  GhosttyResult result;

  *(void **) &real = dlsym (RTLD_NEXT, "ghostty_terminal_new");
  if (real == NULL)
    abort ();
  result = real (allocator, terminal, cols, rows);
  if (result == GHOSTTY_SUCCESS
      && (ghostty_terminal_set (*terminal, GHOSTTY_TERMINAL_OPT_XT_CHECKSUM_REPORT, &on) != GHOSTTY_SUCCESS
          || ghostty_terminal_set (*terminal, GHOSTTY_TERMINAL_OPT_XT_CHECKSUM_EXTENSION, &as_xterm) != GHOSTTY_SUCCESS))
    {
      fputs ("esctest-checksums: libghostty-vt refused the checksum settings\n", stderr);
      abort ();
    }
  return result;
}
