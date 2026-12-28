# Working on Flickterm

## Tests

Before changing behavior or tests, read [Building and development](docs/DEVELOPMENT.md) and [Testing Flickterm](docs/TESTING.md). Use the existing Meson tests and drivers for the affected feature.

- Reproduce the reported action and check its effect on the intended window, pane or child process. For input bugs, deliver the actual key or pointer gesture.
- Check required wait results. A timeout must fail the relevant step. Avoid fixed delays and retries that can hide the first failure.
- On Linux, run GUI tests through `tests/run-headless.sh` with a private D-Bus session as shown in the guide. Keep input automation off the developer’s desktop.
- Register new Linux cases in Meson and `tests/ci_complete.py`. Run the smallest relevant selection first and report exact commands, results, skips and untested platforms.

## CI and releases

- Before pushing, run the affected Meson tests locally. Review every failed job and its logs, fix related failures together and rerun the affected cases. Report anything you could not exercise.
- Code pushes to `main` and pull requests run Linux, Windows and Flatpak CI. Documentation-only changes skip CI and Packages. [macOS checks](.github/workflows/macos-checks.yml) selects native paths for focused tests. Extend the paths and tests when adding Mac integration.
- For changes to shared code that can affect macOS, use **Actions → CI → Run workflow** on the working ref. Select `macos` and enter space-separated Meson names such as `units smoke-socket`. Get names with `meson test -C build --list`. Leave the field blank for all Mac tests. The field only narrows macOS.
- Mac tests of pushes and releases run on GetMac (`mac_runner`: `getmac-tahoe`), as GitHub's Macs are often all taken. Those of pull requests, the nightly run and the DMG are on GitHub's.
- The full Mac suite runs nightly. Use **Packages** manually for a DMG check. Release tags must pass full CI and all package checks before publication. A focused run cannot certify a release.
