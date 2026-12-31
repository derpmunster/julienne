# Code that both products use

Read this before you change any of it. A change for one product reaches the other in the next build, and both are built from the same commit.

| Shared | Used by Julienne for | Used by Tahdistin for |
| --- | --- | --- |
| `engine/AudioData.h`, `engine/Kernel.h`, `engine/Fft.h`, `engine/Simd.h` | everything | audio, reading between samples, analysis |
| `engine/SliceVoice.h` and the players and layers under it | every note | **The grid, in projects up to 0.6.0** (`Rules`)**:** `Stretcher` in `guitar/Corrected.h` makes a `Sample` with the strums as its hits and plays it with a `SliceVoice` |
| `app/Pcm.h` | loop to FLAC and back | take to FLAC and back |
| `LoopFile::extensions()` in `app/LoopFile.h` | dialog and drop | the same list, plus phone files on Windows |
| `ui/Look.h` (`Look`, `Field`) | the look, IBM Plex | base of `CaseLook`, with National Park |
| `ui/OpenDialog.h` | Load | Load, Save As |
| `installer/windows/common.iss`, `installer/windows/test-installer.ps1` | Setup | Setup, with the page for app and plugin (`WithApp`) |
| `fl/CMakeLists.txt`, `fl/version.rc.in`, `tests/FlSide.h`, `tests/Check.h`, `tools/Wav.h` | build, tests, tools | build, tests, tools |
| `CMakeLists.txt`, `.github/workflows/build.yml`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.md` | all | all |

In CMake `tahdistin_ui` links `julienne_ui`, Julienne's session and window included, so what breaks that library breaks Tahdistin's build. Tahdistin's `Session` and `Window` are its own, in the namespace `julienne::tahdistin`; mind which one you mean.

**Not shared:** version, installer ID, name, font, colors, website page, guide, saved state, parameters.

**Written twice:** `copyText`, `fromFl`, `readAll` and `showMenu` in both FL wrappers, and the checksum in both sessions. Mend a fault in both.

## Steps

1. Find the users: `git grep -n <name> -- engine app ui guitar tahdistin fl standalone tests tools`.
2. Make the change so that the other product keeps its behavior, or say what changes there. `ui/Look.h` gives a second font through a protected constructor; that is the pattern: a parameter with the old behavior as its default.
3. Run the tests of both ([which](build-and-test.md#which-test-for-which-code)).
4. A change in the sound of `SliceVoice` reaches finished songs of both products, at once and without a switch.
5. `app/Pcm.h`: what is analyzed, played and saved is the same to the last bit, in both. `pack` gives nothing if the result would be larger than the limit it gets (16 MB in Julienne, 600 MB in Tahdistin), and the callers have to say so.
6. Commit it by itself, and name both products in the message.

## Third parties

JUCE 8.0.15 (`CMakeLists.txt`) and the FL SDK from the crate fpsdk 1.0.3 (`fl/CMakeLists.txt`, with its hash) are pinned. Another version of either: all tests, both installers, `THIRD_PARTY_NOTICES.md`, and the owner's yes, since JUCE's license is chosen by the owner. The FL SDK's C++ header calls a note's volume an int, but FL reads a float ([TRAPS](../TRAPS.md)).

## A complete answer or change also covers

- Both products' tests, windows and versions; both guides if users see it.
- The macOS build without JUCE, for `engine/` and `guitar/`.
- Load of eight voices (`budget`).
- ÄfÄX, if the fault is in the FL wrapper, the installer or the dev release: name it in your report.
