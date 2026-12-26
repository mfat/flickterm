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

# flickterm's key for a folder: there without a command, the prompt drawn
# again in its place. The folder is in a file flickterm names, which is made
# here to say that the key is read, and emptied once the folder is.
if set -q FLICKTERM_CD_FILE
    set -g __flickterm_cd_file $FLICKTERM_CD_FILE
    set -e FLICKTERM_CD_FILE   # this shell's alone
end

function __flickterm_cd
    set -l dir
    test -s "$__flickterm_cd_file"; and read dir <$__flickterm_cd_file
    true >$__flickterm_cd_file
    # The user's own cd, if they have one: without "--", which theirs may not take.
    test -n "$dir"; and cd $dir 2>/dev/null; or return 0
    printf '\e]7;file://%s%s\a' (prompt_hostname) (__flickterm_urlencode $PWD)
    commandline -f repaint
end

function __flickterm_prompt --on-event fish_prompt
    printf '\e]7;file://%s%s\a' (prompt_hostname) (__flickterm_urlencode $PWD)
    # Now, after the user's startup files, which can set the keys anew.
    if set -q __flickterm_cd_file; and not set -q __flickterm_cd_bound
        set -g __flickterm_cd_bound 1
        for mode in default insert visual
            bind -M $mode \e\[63742u __flickterm_cd
        end
        true >$__flickterm_cd_file
    end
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
