# Build and test

Read this to build, to choose the tests for your change, or when a test fails. All commands start from the root of the repository.

## Without JUCE: engine, guitar, Tahdistin's engine

The four commands in [CLAUDE.md](../../CLAUDE.md#build-and-test-linux-without-juce). 31 tests, on Linux, macOS and Windows.

## Everything

```sh
cmake -S . -B build-all -DCMAKE_BUILD_TYPE=Release -DJULIENNE_LTO=OFF    # downloads JUCE and the FL SDK: about 3 minutes the first time
cmake --build build-all -j1
ctest --test-dir build-all                                               # 38 tests on Linux, 43 on Windows
xvfb-run build-all/julienne_window_tests
xvfb-run build-all/tahdistin_window_tests
```

Linux needs the packages listed in `.github/workflows/build.yml`. `JULIENNE_LTO` only matters for the DLLs and the app on Windows. A full build was not run for these notes; the numbers of tests are from CI on `83b202b`.

**On Linux the FL wrappers are linked into their test and driven; on Windows the real DLL is loaded.** What only Windows can show: the DLL, clicks in the FL window, the file dialog, M4A and MP3, the finished app, the installers. Open a pull request for those: CI runs them, and puts pictures of the windows among its files (`Windows-x64`).

## Which test for which code

| Change in | Run (names in ctest) |
| --- | --- |
| `engine/` | all without `tahdistin` in the name, then `guitar`, and `tahdistin_workshop` |
| `app/Session.cpp`, `app/LoopFile.cpp` | `session`, `fl_plugin`; for the list of formats `tahdistin_session` too |
| `app/Pcm.cpp` | `session`, `tahdistin_session`, `tahdistin_app_take` |
| `ui/` | the window tests of both products |
| `fl/JulienneFl.cpp` / `fl/TahdistinFl.cpp` | `fl_plugin` / `tahdistin_fl_plugin` |
| `guitar/` | `guitar`, `guitar_takes`, `tahdistin_workshop`, `tahdistin_session`; then [measure](../tahdistin/hearing-and-correcting.md) |
| `tahdistin/` without JUCE | `tahdistin_clean`, `_cuts`, `_ends`, `_player`, `_recording`, `_workshop` |
| `tahdistin/Session.cpp` | `tahdistin_session`, `tahdistin_session_takes`, `tahdistin_app_take`, `tahdistin_fl_plugin` |
| Tahdistin's window, `tahdistin/Purposes.cpp` | `tahdistin_window_tests`, `tahdistin_app_take`, `tahdistin_app_card` |
| `tahdistin/PhoneFile.cpp` | `tahdistin_session` and the window tests, on Windows |
| `standalone/` | `tahdistin_app_take`, `tahdistin_app_card` |
| `installer/` | only in CI |

One group: `build/julienne_tests clicks`, `build/julienne_instrument_tests slices`, `build/tahdistin_tests ends`, `build-all/tahdistin_window_tests tasks` (or `takes`, `plugin`, `app`), `build-all/julienne_window_tests 1.25` (only at that scale). They print `pass` or `FAIL` for each check, and all but `drummers` and the measuring modes make their own sounds.

- **A misspelled group** gives an error from `julienne_tests` and `julienne_instrument_tests`, but `tahdistin_tests` and both window tests say "0 failed" and pass, and `tahdistin_app_tests` runs everything: look for `pass` lines.
- `budget` and `instrument_budget` measure time. On a busy machine they fail at 5.2 to 6.6 % (limit 5). Run them alone, look at CI, and only then for a cause.
- `julienne_guitar_tests` has measuring modes whose exit code is 0 whatever they find.

## Danger

`installer/windows/test-installer.ps1` writes to Program Files and removes `Image-Line` there. `tests/tahdistin/plug-in-cable.ps1` installs a driver. `tahdistin_card_tests CABLE` turns sound devices off and on. Throwaway machines only, never the owner's PC.

## CI

- **Build & Validate:** every pull request, and every push to `main`. Windows builds, tests, checks that no C++ runtime is needed, builds and tests both installers; Linux builds and tests everything but the windows; macOS only what needs no JUCE.
- **A push to `main` that is green on Windows replaces the public `dev` release.** Linux and macOS do not hold it up. A second push cancels the run before it.
- **A red cross on `main` with all else green** is often the macOS job, canceled for lack of a machine. Read which job it is.
- `[skip ci]` in the message of the newest commit stops all of that, the dev release too. In a squash merge the message is the one you give then.
- `gh pr` and other GraphQL commands are refused in some agent sessions; `gh api repos/derpmunster/julienne/pulls/24 --jq .body` works. The descriptions say what was measured and what nobody tried.

## A complete answer or change also covers

- Which tests ran here, which only in CI, and which cannot run at all (real FL Studio, a real sound card).
- Both products, if shared code changed.
- A new test program or group: into `CMakeLists.txt`, and into the table above.
