# Working on Flickterm

## Tests

Before changing behavior or tests, read [Building and development](docs/DEVELOPMENT.md) and [Testing Flickterm](docs/TESTING.md). Use the existing Meson tests and drivers for the affected feature.

- Reproduce the reported action and check its effect on the intended window, pane or child process. For input bugs, deliver the actual key or pointer gesture.
- Check required wait results. A timeout must fail the relevant step. Avoid fixed delays and retries that can hide the first failure.
- On Linux, run GUI tests through `tests/run-headless.sh` with a private D-Bus session as shown in the guide. Keep input automation off the developer’s desktop.
- Register new Linux cases in Meson and `tests/ci_complete.py`. Run the smallest relevant selection first and report exact commands, results, skips and untested platforms.
