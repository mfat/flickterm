" SPDX-License-Identifier: GPL-3.0-or-later
" Local Vim companion. Only fixed operations, never execute received text.
if exists('g:loaded_flickterm') || $TERM_PROGRAM !=# 'flickterm' ||
      \ empty($XDG_RUNTIME_DIR) || !has('channel') || !has('timers') || !exists('*state')
  finish
endif
" The plugin knows the companion by this name: keep it.
let g:loaded_flickterm = 1
let s:path = $XDG_RUNTIME_DIR .. '/flickterm-vim-' .. getpid()
let s:channel = v:null

" In the order of COMMANDS in vimcontrols.py. None of them forces anything.
let s:actions = [
      \ ['save', 'write'],
      \ ['save-close', 'wq'],
      \ ['close', 'quit'],
      \ ['undo', 'undo'],
      \ ['redo', 'redo'],
      \ ['select-all', 'normal! ggVG'],
      \ ['copy', 'normal! "+y'],
      \ ['paste', 'normal! "+gP'],
      \ ['find', 'call feedkeys("/", "in")'],
      \ ['next-match', 'normal! nzv'],
      \ ['previous-match', 'normal! Nzv'],
      \ ['clear-highlighting', ''],
      \ ['split', 'split'],
      \ ['next-window', 'wincmd w'],
      \ ['next-file', 'bnext'],
      \ ['numbers', 'setlocal number!'],
      \ ['wrap', 'setlocal wrap!'],
      \ ]

" Whether the + register is the system's clipboard. Without this it can be
" missing, and Vim would use another register in its place.
function! s:clipboard() abort
  return has('clipboard_working') || index(['', 'none'], get(v:, 'clipmethod', '')) < 0
endfunction

" [buffer, window, change, numbers, wrap], then for each action 1 if it can
" run now, 0 if not, and -1 if this Vim never can.
function! s:state() abort
  let idle = empty(state('moaxwS')) && empty(&buftype)
  let normal = idle && mode(1) ==# 'n'
  let visual = idle && index(['v', 'V', "\<C-v>"], mode(1)) >= 0
  let writable = normal && &modified && !&readonly && !empty(bufname()) && &write
  " Building the whole undo tree on every timer tick gets expensive.
  if get(s:, 'revision', []) !=# [bufnr(), b:changedtick]
    let s:revision = [bufnr(), b:changedtick]
    let tree = undotree()
    let s:undo = tree.seq_cur > 0
    let s:redo = tree.seq_cur < tree.seq_last
  endif
  let search = normal && !empty(@/)
  let clipboard = s:clipboard()
  let files = len(filter(range(1, bufnr('$')), 'buflisted(v:val)'))
  return [bufnr(), win_getid(), b:changedtick, &number, &wrap,
        \ writable, writable, normal,
        \ normal && &modifiable && s:undo, normal && &modifiable && s:redo,
        \ normal, clipboard ? visual : -1, clipboard ? (normal || visual) && &modifiable : -1,
        \ normal, search, search, search && v:hlsearch,
        \ normal, normal && winnr('$') > 1, normal && files > 1,
        \ normal, normal]
endfunction

" Vim puts the highlighting back when a function returns: change it after that.
function! s:highlight(on) abort
  call timer_start(0, function('execute', ['let v:hlsearch = ' .. a:on]))
endfunction

function! s:publish() abort
  let current = s:state()
  if current !=# s:last
    " The user can switch panes while we are sending this update.
    silent! call ch_sendraw(s:channel, json_encode([s:reply] + current) .. "\n")
    let s:last = current
  endif
endfunction

function! s:command(channel, line) abort
  let [request, action, expected] = json_decode(a:line)
  let current = s:state()
  try
    let index = index(map(copy(s:actions), 'v:val[0]'), action)
    if current ==# expected && index >= 0 && current[5 + index] == 1
      execute s:actions[index][1]
      if action =~# '-match$'
        call s:highlight(1)
      elseif action ==# 'clear-highlighting'
        call s:highlight(0)
      endif
    endif
  catch
    echohl ErrorMsg
    echomsg v:exception
    echohl None
  finally
    let s:reply = request
    let s:last = []
    call s:publish()
  endtry
endfunction

function! s:tick(timer) abort
  if s:channel is v:null || ch_status(s:channel) !=# 'open'
    if getftype(s:path) !=# 'socket'
      return
    endif
    silent! let s:channel = ch_open('unix:' .. s:path, {'mode': 'nl',
          \ 'callback': function('s:command')})
    if s:channel is v:null || ch_status(s:channel) !=# 'open'
      return
    endif
    let s:last = []
    let s:reply = 0
  endif
  call s:publish()
endfunction

call timer_start(200, function('s:tick'), {'repeat': -1})
