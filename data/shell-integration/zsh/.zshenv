# SPDX-License-Identifier: GPL-3.0-or-later
# flickterm shell integration for zsh. flickterm points ZDOTDIR here; this
# puts the user's ZDOTDIR back (so .zprofile, .zshrc and the rest come from
# there), reads their .zshenv, and adds the integration.
if [[ -n "${FLICKTERM_ZDOTDIR+set}" ]]; then
    if [[ -n "$FLICKTERM_ZDOTDIR" ]]; then
        ZDOTDIR="$FLICKTERM_ZDOTDIR"
    else
        unset ZDOTDIR
    fi
    unset FLICKTERM_ZDOTDIR
fi
__flickterm_dir="${${(%):-%x}:A:h}"
[[ -r "${ZDOTDIR:-$HOME}/.zshenv" ]] && builtin source "${ZDOTDIR:-$HOME}/.zshenv"
[[ -o interactive ]] && builtin source "$__flickterm_dir/flickterm.zsh"
unset __flickterm_dir
