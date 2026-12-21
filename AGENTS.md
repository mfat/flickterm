# Notes for coding agents

## Text users see

Captions, subtitles, descriptions, tooltips, dialogs, notifications and plugin
descriptions are written for people using flickterm, not for developers.

- No file paths, programming languages, protocols, setting keys, command-line
  flags or technical terms (XWayland, regular expression, layer-shell, ...).
- No subtitle or description unless it tells the user something the title
  doesn't. When in doubt, leave it out.
- One short sentence at most, in plain words.

Technical detail belongs in the README, `docs/` or code comments.
