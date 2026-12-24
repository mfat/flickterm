" SPDX-License-Identifier: GPL-3.0-or-later
" Local Vim companion. Only fixed operations, never execute received text.
if exists('g:loaded_flickterm') || $TERM_PROGRAM !=# 'flickterm' ||
      \ empty($XDG_RUNTIME_DIR) || !has('channel') || !has('timers') || !exists('*state')
  finish
endif
" The plugin's settings know the companion by this name: keep it.
let g:loaded_flickterm = 1
let s:path = $XDG_RUNTIME_DIR .. '/flickterm-vim-' .. getpid()
let s:channel = v:null

function! s:state() abort
  let ready = mode(1) ==# 'n' && empty(state('moaxwS')) && empty(&buftype)
  let writable = &modified && !&readonly && !empty(bufname()) && &write
  " Building the whole undo tree on every timer tick gets expensive.
  if get(s:, 'revision', []) !=# [bufnr(), b:changedtick]
    let s:revision = [bufnr(), b:changedtick]
    let tree = undotree()
    let s:undo = tree.seq_cur > 0
    let s:redo = tree.seq_cur < tree.seq_last
  endif
  return [bufnr(), win_getid(), b:changedtick, ready, writable,
        \ &modifiable && s:undo, &modifiable && s:redo, &number, &wrap]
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
    if current ==# expected && current[3]
      if action ==# 'save' && current[4]
        write
      elseif action ==# 'undo' && current[5]
        undo
      elseif action ==# 'redo' && current[6]
        redo
      elseif action ==# 'numbers'
        setlocal number!
      elseif action ==# 'wrap'
        setlocal wrap!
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
