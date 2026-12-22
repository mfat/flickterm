#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# For the package checks in .github/workflows/packages.yml. "! grep" does not
# stop a script under set -e; this does, and shows the lines.
#
#   check-text.sh require PATTERN FILE    fail unless a line matches
#   check-text.sh forbid PATTERN FILE     fail if a line matches
#
# PATTERN is an extended regular expression. A missing or empty FILE fails
# both: nothing was inspected.
set -eu

[ $# -eq 3 ] || { echo "usage: $0 require|forbid PATTERN FILE" >&2; exit 2; }
mode=$1 pattern=$2 file=$3

if [ ! -s "$file" ]; then
  echo "check-text: $file is missing or empty" >&2
  exit 1
fi
status=0
lines=$(grep -E -e "$pattern" "$file") || status=$?
[ "$status" -le 1 ] || { echo "check-text: grep failed on $file" >&2; exit 1; }

case "$mode" in
  require)
    if [ "$status" -ne 0 ]; then
      echo "check-text: nothing in $file matches: $pattern" >&2
      cat "$file" >&2
      exit 1
    fi ;;
  forbid)
    if [ "$status" -eq 0 ]; then
      echo "check-text: $file has what it must not ($pattern):" >&2
      printf '%s\n' "$lines" >&2
      exit 1
    fi ;;
  *) echo "check-text: unknown mode $mode" >&2; exit 2 ;;
esac
