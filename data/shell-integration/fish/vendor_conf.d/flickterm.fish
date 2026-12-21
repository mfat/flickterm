# SPDX-License-Identifier: GPL-3.0-or-later
# flickterm shell integration for fish: prompt marks and command status
# (OSC 133) and the working directory (OSC 7). fish finds this through the
# entry flickterm put first in XDG_DATA_DIRS; the entry goes again here.
if set -q FLICKTERM_XDG_DATA_DIRS
    if test -n "$FLICKTERM_XDG_DATA_DIRS"
        set -gx XDG_DATA_DIRS $FLICKTERM_XDG_DATA_DIRS
    else
        set -e XDG_DATA_DIRS
    end
    set -e FLICKTERM_XDG_DATA_DIRS
end

status is-interactive; or exit

function __flickterm_urlencode
    string escape --style=url -- $argv[1]
end

function __flickterm_prompt --on-event fish_prompt
    printf '\e]7;file://%s%s\a' (prompt_hostname) (__flickterm_urlencode $PWD)
    # fish 4 marks its prompts itself (OSC 133): the rest only for fish 3.
    string match -qr '^[0-3]\.' -- $version; or return
    if set -q __flickterm_running
        printf '\e]133;D;%s\a' $__flickterm_status
        set -e __flickterm_running
    end
    printf '\e]133;A\a'
end

function __flickterm_preexec --on-event fish_preexec
    string match -qr '^[0-3]\.' -- $version; or return
    set -g __flickterm_running 1
    printf '\e]133;C;cmdline_url=%s\a' (__flickterm_urlencode $argv[1])
end

function __flickterm_postexec --on-event fish_postexec
    set -g __flickterm_status $status
end
