# Julienne and Tahdistin

Two freeware products for Windows (64-bit) in one repository. They share code, build, tests, installer scripts and one dev release. Each has its own version number, window, guide, saved state and page on the website.

- **Julienne**, a sample slicer: a native FL Studio generator. VST3, a standalone app and macOS are **planned** (owner, 2026-12-31); no code for them exists. Start at [docs/julienne/README.md](docs/julienne/README.md).
- **Tahdistin**, an editor for recorded guitar takes: a native FL Studio effect and a Windows app. Start at [docs/tahdistin/README.md](docs/tahdistin/README.md).

C++20, CMake, JUCE and the FL SDK headers at pinned versions, downloaded by CMake. No samples, presets or reels. The owner is GitHub `derpmunster`. Work goes on in `main`, by pull request. State and open questions: [docs/STATUS.md](docs/STATUS.md).

## Read this for that task

| Task | Read |
| --- | --- |
| Anything in Julienne: what it is, its rules, its code | [docs/julienne/README.md](docs/julienne/README.md) |
| Add or change a Julienne parameter, its range or its default | [docs/julienne/parameters.md](docs/julienne/parameters.md) |
| Change how Julienne cuts, stretches, guesses tempo or loads files | [docs/julienne/sound-and-cuts.md](docs/julienne/sound-and-cuts.md) |
| VST3, standalone or Mac for Julienne | [docs/julienne/formats.md](docs/julienne/formats.md) |
| Anything in Tahdistin | [docs/tahdistin/README.md](docs/tahdistin/README.md) |
| A saved key of Tahdistin, or an old project that sounds old after an update | [docs/tahdistin/saved-state.md](docs/tahdistin/saved-state.md) |
| Add a Tahdistin setting, something saved with a take, or a purpose | [docs/tahdistin/settings.md](docs/tahdistin/settings.md) |
| Change how Tahdistin hears, corrects, cleans or trims | [docs/tahdistin/hearing-and-correcting.md](docs/tahdistin/hearing-and-correcting.md) |
| The app: recording, sound card, keeping the take | [docs/tahdistin/app.md](docs/tahdistin/app.md) |
| Change either window, its texts, keys or pictures, a font, an icon | [docs/playbooks/windows.md](docs/playbooks/windows.md) |
| Change code that both use: `engine/`, `app/Pcm.h`, `ui/Look.h`, `common.iss`, CMake, CI | [docs/playbooks/shared-code.md](docs/playbooks/shared-code.md) |
| Build and test; what each test program does | [docs/playbooks/build-and-test.md](docs/playbooks/build-and-test.md) |
| Version, installer, files of a release, guide, dev build, website | [docs/playbooks/release.md](docs/playbooks/release.md) |
| Something is wrong | [docs/TRAPS.md](docs/TRAPS.md), by symptom |
| Why is it like this? Before you undo a choice | [docs/DECISIONS.md](docs/DECISIONS.md) |

## Rules for both products

**When a request goes against one of these rules,** the owner's too, change nothing yet. Say what would be lost, offer the nearest safe way, and go on only after a second yes. (Owner, 2026-12-31.)

Each product has more of its own in its README. "No test" means that only you can catch the mistake.

1. **FL parameters are only ever added at the end,** and a released one keeps its place, range and meaning. FL Studio stores automation by number. Guard: only a few places are tested, see the parameter playbooks.
2. **Saved keys keep their name and meaning, and old projects are still read.** The tests write and read with the same code, so a renamed key passes them, except the few keys that a test names itself. Tried on 2026-12-31 with Julienne's `punch` and `cuts`: the session tests passed. No test holds a real old project.
3. **Names and IDs that Windows and FL know never change:** plugin names, `Generators/Julienne/Julienne_x64.dll`, `Effects/Tahdistin/Tahdistin_x64.dll`, and the installer IDs in `installer/windows/Julienne.iss` and `installer/windows/Tahdistin.iss`. With another ID an update no longer finds the old version; with another name projects no longer find the plugin (inferred). No test compares them with what was released.
4. **Audio thread:** no waiting, no allocation, no freeing, no files. Loops and takes never change once made: an edit makes a new one, handed over by an atomic pointer. Two exceptions on purpose: Tahdistin waits while FL renders to a file, and Julienne takes FL's own mix lock to add its sound, as FL asks. Guards: tests count allocations (`budget`, `instrument_budget`, `tahdistin_player`, `tahdistin_recording`, `tahdistin_app_card`); nothing detects a lock.
5. **`engine/` and `guitar/` stay free of JUCE,** and so do `Clean`, `Cuts`, `Ends`, `Player` and `Workshop` in `tahdistin/`. Guard: the build without JUCE, which is all that runs on macOS.
6. **A change in `engine/` can change the sound of both products:** Tahdistin projects up to 0.6.0 play the strict grid with Julienne's stretcher, and Tahdistin uses its hits and its FFT. Run both sets of tests.
7. **No runtime to install:** the C++ runtime is linked in. Guard: a step in CI.
8. **Nothing is downloaded into the repository or committed:** JUCE, FL SDK, GuitarSet, Groove MIDI Dataset, recordings of people.
9. **Users are sent to eetusalin.fi, not to GitHub** (owner, 2026-12-29). In the README, GitHub links are for building and source only (owner, 2026-12-31). US English in all text for users (owner, 2026-12-26). No test.
10. **The repository is public:** no secrets, private links or personal details. The guides' sources are private documents that the owner has.
11. **Every merge into `main` replaces the public dev build** as soon as Windows is green, unless its message has `[skip ci]`. Merging, publishing and the website need the owner's yes. Only the owner's ears approve a sound.
12. **`LICENSE.txt` is the owner's.** Report what is wrong in it, do not change it.

## Build and test (Linux, without JUCE)

```sh
cmake -S . -B build -DJULIENNE_PLUGIN=OFF
cmake --build build                          # 2 minutes on one core
ctest --test-dir build -E "guitar|budget"    # 27 tests, 2 minutes: "100% tests passed"
ctest --test-dir build -R guitar             # 2 tests; 2 minutes in CI, 6 on a busy machine
ctest --test-dir build -R budget             # 2 tests of CPU time: they fail when the machine is busy
```

That leaves out all of `app/`, `ui/`, `fl/`, `standalone/`, both sessions and both windows. For those: [build-and-test](docs/playbooks/build-and-test.md). A pull request builds and tests everything on Windows.

## Update with your change, in the same commit

| Change | Document |
| --- | --- |
| Anything a user notices | `README.md`, the guide ([how](docs/playbooks/release.md#the-guides)), pictures in `docs/` |
| A part, thread, saved key or parameter | The product's README; its playbook if the steps changed |
| How well strums and beats are found | `guitar/README.md`, with the date |
| Something replaced or renamed | Every text that `git grep -n` finds for the old name, the old way and the last version's number, in `docs/` and `guitar/` too |
| A decision, by the owner or by measurement | [docs/DECISIONS.md](docs/DECISIONS.md) |
| A mistake that cost time | [docs/TRAPS.md](docs/TRAPS.md) |
| Merged, released, or a question answered | [docs/STATUS.md](docs/STATUS.md) |

Then run `python3 tools/check_docs.py`: dead paths, missing symbols, files over their limit, in a second. Use `[skip ci]` for documentation only.

## Relatives

- **ÄfÄX** (`derpmunster/afax`): the patterns of the FL wrapper, `fl/version.rc.in`, the installer, the built-in runtime and the dev release came from there and were adapted. Nothing is kept in step, but a fault in one may be in the other, and in Poljin, whose wrapper and installer are close to ÄfÄX's.
- **No other product uses this engine.** `engine/Simd.h` only shares its name with a file of TapparSAW and NiilBongo.
- **Inside this repository** `fl/JulienneFl.cpp` and `fl/TahdistinFl.cpp` repeat the helpers `copyText`, `fromFl`, `readAll` and `showMenu`: mend a fault in both.
- Fixes to copied code are carried over by hand (owner, 2026-12-31). Name in your report the products that a fix may concern.
