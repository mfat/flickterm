# The plugin catalog

Preferences > Plugins > Browse Plugins lists the plugins in the `catalog`
folder of this repository. The user can install, update and remove them there.

Plugins are not confined: one can do anything its user can. So each version of
a plugin is read by a person before it gets in. This is about the catalog only;
Flickterm runs any plugin a user puts in their plugins folder.

## Submitting a plugin

1. Put it in `catalog/<module>`, where `<module>` is the `Module` in its
   `.plugin` file, with these keys: `Name`, `Description`, `Authors`,
   `Version`, `Website`, `Loader=python`, and `X-Flickterm-Api` if it needs
   more than version 1.
2. Run `scripts/plugin-catalog.py`. It checks the plugin and writes
   `catalog/index.ini`.
3. Open a pull request that says what the plugin does and what you tried it on.

An update is the same, with a new `Version`. Users see it as an update the next
time they browse.

## What is looked at

- **It is all there to read**: Python source, not compiled, packed or fetched
  later. No plugins in C for now, as nobody can tell what a library was built
  from.
- **It does what it says**, and nothing the description leaves out. Anything
  sent over the network, and anything run or written outside its own folders,
  is in the description.
- **It leaves nothing behind**: turned off and on, in several windows, with a
  window closed and a tab moved, without errors in the output. Timers, threads
  and signal handlers end in `unload`.
- **It does not block**: slow work is asynchronous.
- **It uses the documented interface**, not the widgets around its own.
- **Its texts are for users**: short and plain.
- **Its licence** lets Flickterm pass it on, and is stated in the source.

A plugin that turns out to do harm is taken out. That stops new installations;
it does not reach those who have it.

## How it works

`index.ini` has a group for each plugin with its details, its files and their
SHA-256 sums. Flickterm fetches it over HTTPS from the main branch, with `curl`,
when the user presses the button and not before. It fetches a plugin's files the
same way and compares each with the index; unless all are as listed, nothing is
installed. The index itself is as safe as this repository and the connection to
GitHub: there is no separate signature.

What was installed is noted in a file in the plugin's folder. Removing a plugin
removes those files, and leaves others in the folder alone. A plugin with the
same name that the user put there is never replaced.

To try a catalog of your own, set `FLICKTERM_PLUGIN_CATALOG` to the address of
its folder, `file://` or `https://`, before starting Flickterm.
