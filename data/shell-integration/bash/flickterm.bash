# SPDX-License-Identifier: GPL-3.0-or-later
# flickterm shell integration for bash: prompt marks and command status
# (OSC 133) and the working directory (OSC 7).
#
# flickterm starts bash as `bash --posix` with ENV pointing here: an
# interactive bash in POSIX mode reads $ENV instead of its startup files.
# So this first leaves POSIX mode and reads them as bash would have.

if [ -n "${FLICKTERM_BASH_INJECT-}" ]; then
    builtin unset ENV FLICKTERM_BASH_INJECT
    builtin set +o posix
    # What starting in POSIX mode leaves behind: this option, and a history
    # file of its own. History is read after this script, so it's not too late.
    builtin shopt -u inherit_errexit 2>/dev/null
    if [ "${HISTFILE-}" = "$HOME/.sh_history" ]; then HISTFILE="$HOME/.bash_history"; fi
    if builtin shopt -q login_shell; then
        # The system's profile, then the first of the user's: as bash does,
        # it is for these to read .bashrc.
        if [ -r /etc/profile ]; then builtin source /etc/profile; fi
        if [ -r "$HOME/.bash_profile" ]; then builtin source "$HOME/.bash_profile"
        elif [ -r "$HOME/.bash_login" ]; then builtin source "$HOME/.bash_login"
        elif [ -r "$HOME/.profile" ]; then builtin source "$HOME/.profile"
        fi
    else
        # bash built with a system bashrc (Debian, Ubuntu, Arch) reads it
        # first; Fedora's is sourced by ~/.bashrc itself.
        if [ -r /etc/bash.bashrc ]; then builtin source /etc/bash.bashrc; fi
        if [ -r "$HOME/.bashrc" ]; then builtin source "$HOME/.bashrc"; fi
    fi
fi

if [[ $- == *i* && -z "${__flickterm_loaded-}" ]]; then
    __flickterm_loaded=1
    __flickterm_running=""    # a command ran since the last prompt
    __flickterm_ready=""      # the next DEBUG trap is the user's command (bash before 4.4)

    # Percent-encode $1 into __flickterm_url (bytes, not characters).
    __flickterm_urlencode() {
        local LC_ALL=C s="$1" out="" c i
        for (( i = 0; i < ${#s}; i++ )); do
            c="${s:i:1}"
            case "$c" in
                [a-zA-Z0-9/._~-]) out+="$c" ;;
                *) builtin printf -v c '%%%02X' "'$c"; out+="$c" ;;
            esac
        done
        __flickterm_url="$out"
    }

    __flickterm_precmd() {
        local status=$?
        if [[ -n "$__flickterm_running" ]]; then
            builtin printf '\e]133;D;%s\a' "$status"
            __flickterm_running=""
        fi
        if [[ -n "${__flickterm_mode_shown-}" ]]; then
            __flickterm_mode_shown=""
            builtin bind 'set show-mode-in-prompt off'
            builtin bind 'set emacs-mode-string "@"'
        fi
        __flickterm_urlencode "$PWD"
        builtin printf '\e]7;file://%s%s\a\e]133;A\a' "${HOSTNAME-}" "$__flickterm_url"
        # The prompt's end: where input starts. Re-added if a theme resets PS1.
        if [[ "$PS1" != *$'\e]133;B\a'* ]]; then PS1+=$'\[\e]133;B\a\]'; fi
        # Not where PS0 would be printed as it is written.
        if [[ -n "$__flickterm_ps0" && "${PS0-}" != *"$__flickterm_ps0"* ]] && shopt -q promptvars; then
            PS0="${PS0-}$__flickterm_ps0"
        fi
        return $status
    }

    # Tell the terminal the command line that starts.
    __flickterm_report() {
        local line
        line="$(HISTTIMEFORMAT= builtin history 1)"
        line="${line#*[0-9]*  }"
        __flickterm_urlencode "${line:-${1-}}"
        builtin printf '\e]133;C;cmdline_url=%s\a' "$__flickterm_url"
    }

    # bash 4.4 and later print PS0 before each command they run: not for an
    # empty line, and for "( ... )" too, which the DEBUG trap misses. Its
    # $( ) is a subshell; the subscript is not, so it can set the flag.
    __flickterm_ps0=""
    if (( BASH_VERSINFO[0] > 4 || (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] >= 4) )); then
        __flickterm_ps0='${__flickterm_none[__flickterm_running=1]-}$(__flickterm_report)'
    fi

    # Older: the DEBUG trap. Last in PROMPT_COMMAND: from here on, it sees
    # the user's command, not the prompt's own.
    __flickterm_prompt_ready() { __flickterm_ready=1; }

    __flickterm_preexec() {
        [[ -n "$__flickterm_ready" ]] || return
        __flickterm_ready=""
        # An empty line: the prompt's own command is the first to run.
        [[ "$BASH_COMMAND" != __flickterm_precmd ]] || return 0
        # flickterm's key for a folder, not the user's command.
        if [[ "$BASH_COMMAND" == __flickterm_cd* ]]; then __flickterm_ready=1; return 0; fi
        __flickterm_running=1
        __flickterm_report "$BASH_COMMAND"
    }

    if [[ "$(declare -p PROMPT_COMMAND 2>/dev/null)" == "declare -a"* ]]; then
        PROMPT_COMMAND=(__flickterm_precmd "${PROMPT_COMMAND[@]}" __flickterm_prompt_ready)
    else
        PROMPT_COMMAND="__flickterm_precmd${PROMPT_COMMAND:+; $PROMPT_COMMAND}; __flickterm_prompt_ready"
    fi
    # bash 5.3 before its patch 20: once the terminal was narrower than the
    # prompt and is wide again, the cursor is in the middle of the prompt. bash
    # still goes by where the narrow prompt was cut. Two of its commands put
    # that right, but only a key runs them: the terminal's answer to "are you
    # there" is that key. emacs-editing-mode works the prompt out anew if the
    # mode shows in it, so it does, as nothing, until the next prompt.
    if (( BASH_VERSINFO[0] == 5 && BASH_VERSINFO[1] == 3 && BASH_VERSINFO[2] < 20 )) && [[ -z "$(trap -p WINCH)" ]]; then
        __flickterm_resized() {
            # Not to a program that reads, nor out of vi's command mode.
            if [[ -n "$__flickterm_running" || -o vi ]]; then return; fi
            if [[ -z "${__flickterm_mode-}" ]]; then
                __flickterm_mode=off
                if [[ "$(builtin bind -v)" == *"show-mode-in-prompt on"* ]]; then __flickterm_mode=on; fi
            fi
            if [[ "$__flickterm_mode" == off && -z "${__flickterm_mode_shown-}" ]]; then
                __flickterm_mode_shown=1
                builtin bind 'set emacs-mode-string ""'
                builtin bind 'set show-mode-in-prompt on'
            fi
            builtin printf '\e[5n'
        }
        builtin bind '"\e[0n": "\e[990n\e[991n"'
        builtin bind '"\e[990n": emacs-editing-mode'
        builtin bind '"\e[991n": redraw-current-line'
        trap '__flickterm_resized' WINCH
    fi
    # flickterm's key for a folder: there without a command. bash works its
    # prompt out for a new line only, so the key enters an empty one, and
    # what was typed is put back after it. The folder is in a file flickterm
    # names, which is made here to say that the key is read, and emptied once
    # the folder is. READLINE_LINE is bash 4's.
    if [[ -n "${FLICKTERM_CD_FILE-}" ]] && (( BASH_VERSINFO[0] >= 4 )); then
        __flickterm_cd_file="$FLICKTERM_CD_FILE"
        builtin unset FLICKTERM_CD_FILE   # this shell's alone
        __flickterm_cd_line="" __flickterm_cd_point=0
        __flickterm_cd() {
            local dir=""
            if [[ -s "$__flickterm_cd_file" ]]; then IFS= builtin read -r dir < "$__flickterm_cd_file"; fi
            : >| "$__flickterm_cd_file"
            __flickterm_cd_line="$READLINE_LINE" __flickterm_cd_point="$READLINE_POINT"
            READLINE_LINE="" READLINE_POINT=0
            # The user's own cd, if they have one, as a typed command would run
            # it: not an alias, which is no part of this script, and without
            # "--", which theirs may not take.
            if [[ -n "$dir" ]]; then \cd "$dir" 2>/dev/null; fi
        }
        __flickterm_cd_typed() {
            READLINE_LINE="$__flickterm_cd_line" READLINE_POINT="$__flickterm_cd_point"
            __flickterm_cd_line="" __flickterm_cd_point=0
        }
        for __flickterm_map in emacs vi-insert vi-command; do
            builtin bind -m "$__flickterm_map" -x '"\e[7771~": __flickterm_cd'
            builtin bind -m "$__flickterm_map" '"\e[7772~": accept-line'
            builtin bind -m "$__flickterm_map" -x '"\e[7773~": __flickterm_cd_typed'
            builtin bind -m "$__flickterm_map" '"\e[63742u": "\e[7771~\e[7772~\e[7773~"'
        done
        builtin unset __flickterm_map
        : >| "$__flickterm_cd_file"
    fi
    # Not over someone else's DEBUG trap.
    if [[ -z "$__flickterm_ps0" && -z "$(trap -p DEBUG)" ]]; then
        trap '__flickterm_preexec' DEBUG
    fi
fi
