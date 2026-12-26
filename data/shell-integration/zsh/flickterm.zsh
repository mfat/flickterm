# SPDX-License-Identifier: GPL-3.0-or-later
# flickterm shell integration for zsh: prompt marks and command status
# (OSC 133) and the working directory (OSC 7).
[[ -n "${__flickterm_loaded-}" ]] && return
typeset -g __flickterm_loaded=1 __flickterm_running="" __flickterm_quiet="" __flickterm_cd_bound=""
typeset -g __flickterm_cd_file="${FLICKTERM_CD_FILE-}"
unset FLICKTERM_CD_FILE   # this shell's alone

__flickterm_urlencode() {
    emulate -L zsh
    setopt extendedglob
    local LC_ALL=C
    REPLY="${1//(#m)[^a-zA-Z0-9\/._~-]/%${(l:2::0:)$(( [##16] #MATCH ))}}"
}

# flickterm's key for a folder: there without a command, the prompt drawn
# again in its place. The folder is in a file flickterm names, which is made
# here to say that the key is read, and emptied once the folder is.
__flickterm_cd() {
    local dir="" hook
    [[ -s "$__flickterm_cd_file" ]] && dir="$(<"$__flickterm_cd_file")"
    : >| "$__flickterm_cd_file"
    # The user's own cd, if they have one, as a typed command would run it:
    # not an alias, and without "--", which theirs may not take.
    [[ -n "$dir" ]] && \cd "$dir" 2>/dev/null || return 0
    # What themes work out before a prompt.
    __flickterm_quiet=1
    for hook in precmd "${precmd_functions[@]}"; do
        (( $+functions[$hook] )) && "$hook"
    done
    __flickterm_quiet=""
    zle reset-prompt
}

__flickterm_precmd() {
    local ret=$?   # not "status": read-only in zsh
    local map
    __flickterm_urlencode "$PWD"
    if [[ -n "$__flickterm_quiet" ]]; then   # the same prompt, in another folder
        builtin print -nr -- $'\e]7;file://'"${HOST}${REPLY}"$'\a'
        return $ret
    fi
    if [[ -n "$__flickterm_running" ]]; then
        builtin print -nr -- $'\e]133;D;'"$ret"$'\a'
        __flickterm_running=""
    fi
    builtin print -nr -- $'\e]7;file://'"${HOST}${REPLY}"$'\a\e]133;A\a'
    # Now, after the user's startup files, which can set the keys anew.
    if [[ -n "$__flickterm_cd_file" && -z "$__flickterm_cd_bound" ]]; then
        __flickterm_cd_bound=1
        zle -N __flickterm_cd
        for map in emacs viins vicmd; do
            bindkey -M $map '^[[63742u' __flickterm_cd
        done
        : >| "$__flickterm_cd_file"
    fi
    # The prompt's end, where input starts; re-added if a theme resets PS1.
    [[ "$PS1" == *$'\e]133;B\a'* ]] || PS1+=$'%{\e]133;B\a%}'
    return $ret
}

__flickterm_preexec() {
    __flickterm_running=1
    __flickterm_urlencode "$1"
    builtin print -nr -- $'\e]133;C;cmdline_url='"$REPLY"$'\a'
}

# First, to see the command's status before other hooks change it.
precmd_functions=(__flickterm_precmd $precmd_functions)
preexec_functions=(__flickterm_preexec $preexec_functions)
