# SPDX-License-Identifier: GPL-3.0-or-later
# flickterm shell integration for zsh: prompt marks and command status
# (OSC 133) and the working directory (OSC 7).
[[ -n "${__flickterm_loaded-}" ]] && return
typeset -g __flickterm_loaded=1 __flickterm_running=""

__flickterm_urlencode() {
    emulate -L zsh
    setopt extendedglob
    local LC_ALL=C
    REPLY="${1//(#m)[^a-zA-Z0-9\/._~-]/%${(l:2::0:)$(( [##16] #MATCH ))}}"
}

__flickterm_precmd() {
    local ret=$?   # not "status": read-only in zsh
    if [[ -n "$__flickterm_running" ]]; then
        builtin print -nr -- $'\e]133;D;'"$ret"$'\a'
        __flickterm_running=""
    fi
    __flickterm_urlencode "$PWD"
    builtin print -nr -- $'\e]7;file://'"${HOST}${REPLY}"$'\a\e]133;A\a'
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
