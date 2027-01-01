# Julienne: entry point

Read this before any work on Julienne. Rules for both products are in [CLAUDE.md](../../CLAUDE.md), the shared parts in [shared-code](../playbooks/shared-code.md).

Drop a loop on it: it finds the tempo, cuts 2 to 32 slices (8 at first) that each start on a hit, puts them on keys from C5, writes the groove to FL Studio's Piano roll, and follows the song's tempo. What a user can do is in the table of the [README](../../README.md) and in `docs/Julienne Users Guide.pdf`.

**What exists:** a native FL Studio generator for 64-bit Windows. VST3, a standalone app and macOS are **planned** (owner, 2026-12-31) and not begun ([formats](formats.md)). It has no presets and no reel. Version: `project (Julienne VERSION ...)` in `CMakeLists.txt`, and nowhere else.

## For your task

| Task | Read |
| --- | --- |
| A parameter, its range, its default | [parameters.md](parameters.md) |
| Cuts, stretching, Punch, Tails, tempo, loading | [sound-and-cuts.md](sound-and-cuts.md) |
| Another plugin format | [formats.md](formats.md) |
| The window | [windows](../playbooks/windows.md) |

## Rules

1. **`enum { paramPunch, paramTails, paramPitch, paramCount }` in `fl/JulienneFl.cpp` only grows at its end.** Projects remember the numbers. Guard: `fl_plugin` checks the names of 0, 1 and 2.
2. **Pitch keeps its range of 12 semitones each way.** Automation stores it as 0 to 65536 over that range, so another `Instrument::furthestPitch` bends old clips. Guard: `fl_plugin` expects "+5 semitones" for 46000.
3. **Keys stay:** slices upward from 60 (C5 in FL), the whole loop on 59, at most 64 slices. Notes in projects depend on them. Guard: `instrument_slices`.
4. **A project keeps its cuts.** `Session::save` writes where they are, by hand (`cuts`) or found (`found`), while the notes stay. Never drop this: without `found`, `restore` cuts as 0.0.8 did (`firstCuts`, faint hits included), so new projects could change too. Guard: `session` for `cuts`. **None for `found`:** without it all session tests pass (tried on 2026-12-31), since their loops are cut alike both ways.
5. **What reads older projects is frozen:** `oldCuts`, `firstCuts` and `oldSections` in `engine/Loop.h`, and `Tails::soft`, `medium`, `strong`. Projects from before 0.0.8 have `section`, those of 0.0.8 no `found`, those before 0.0.10 `tails` as 0, 1 or 2. `firstCuts` and `oldCuts` share helpers with `makeLoop` (`cutAtHits`, `placesIn`, `dropEdges`) and use the hits of `findHits`: a change there moves old projects too. Guards: `session` ("Older projects") compares with these functions as they are now, not with cuts from then; `instrument_slices` holds `oldCuts` to the beat lines. Nothing checks where `firstCuts` cuts.
6. **At its own tempo and pitch the loop comes out bit for bit, and every hit is exactly on its beat.** Guards: `recorded`, `time`.
7. **Limits of load,** from the owner's brief (which is not in the repository): eight stretched voices under 5 % of a core, 8 % on Windows (`instrument_budget` asks for 5 everywhere); four bars ready in 500 ms; at most 50 MB. Both are tested with four bars only, not with a minute. Guards: `budget`, `instrument_budget`, `session`.
8. **Orange is only for cuts, what is selected, and Send to Piano roll** (`ui/Look.h`, pull request 1). No test.
9. **Send to Piano roll only adds notes.** The plugin cannot see what is there.

Not protected: how an old project **sounds**. The stretcher, the layers and the hits are worked out anew each time a project opens, and no version number chooses older code. `27c9654`, for example, changed the sound of every project that has soft hits. A change of that kind needs the owner's ears.

## Where things are

| Path | What |
| --- | --- |
| `engine/Loop.h`, `engine/HitDetector.h`, `engine/TempoGuess.h` | Slices and their keys; hits; the loop's tempo |
| `engine/Layers.h`, `engine/ShortSounds.h` | The split into bass, body and noise; which hits keep their recorded length |
| `engine/SliceVoice.h`, `engine/Clock.h` | One voice; musical time and stream. Read `Clock.h` before you touch timing |
| `engine/TonalPlayer.h`, `engine/NoisePlayer.h` | Stretch bass and body; stretch noise |
| `engine/BedPlayer.h`, `engine/WashPlayer.h`, `engine/RoomTail.h` | Loops that are "one long wash": as one stream, and drier with Tails up |
| `engine/Kernel.h`, `engine/PhaseLock.h` | Reading between samples; turning phases, for tones and washes |
| `engine/TailDecay.h`, `engine/Instrument.h` | Tails; notes in, sound out |
| `app/LoopFile.h`, `app/Pcm.h`, `app/Session.h` | A file or project to a ready loop; whole-number audio and FLAC; one instance with undo and saving |
| `ui/Window.h`, `ui/Slices.h`, `ui/Look.h`, `ui/OpenDialog.h` | The window; its two pictures of the loop; look and fields; our own file dialog on Windows |
| `fl/JulienneFl.cpp` | FL Studio's wrapper |

The comments at the top of the headers are the design notes, and they are current.

## Loading and playing

- **Loading**, on the thread "Julienne loader"; the newest file wins: `LoopFile::fromDisk` decodes, finds hits and splits layers (`Sample`), guesses the tempo from data in the file, then its name, then its length, and packs the sound as FLAC. On the message thread `Session::use` calls `makeLoop` and hands the result to `Instrument::setLoop`.
- **Playing:** FL's `TriggerVoice` -> `Instrument::noteOn` (64 slots, 32 voices sounding) -> `SliceVoice`.
- **Threads:** `setLoop` and `tidy` belong to the message thread, `render` to the mixer. `tidy` frees replaced loops once nothing plays them. FL frees a voice's levels when `Voice_Kill` returns, so that call, and never the mixer, waits until the mixer has copied them (`reading`). While `reading` is set, `Gen_Render` makes no call to FL.

## What a project holds

Mark `JULN`, a version (1), a checksum, then a JUCE tree `Julienne`: `punch`, `tailAmount`, `pitch`, `slices`, `cuts` or `found`, `bpm`; a `Shape` for each slice that was touched, by the position of its cut, and one without a position for all others if All was used; and `Sound` with `name`, `path`, `rate`, `scale` and the recording as `flac`. FL's wrapper puts its size, 4 bytes, before it. Auto is a setting of the user, in a file of its own, not in the project. Times in a `Shape` are seconds, whatever the tempo.

A project from a newer version opens without a word, and what this one does not know is lost when it is saved.

## Known faults, not fixed

- **A loop whose FLAC is over 16 MB** (`mostPackedBytes` in `app/LoopFile.cpp`) is saved as a path only, without a message. If the file is gone, so is the loop. If the project is saved while the file is missing, its cuts are lost for good: once the file is back, it is cut as 0.0.8 would (run on 2026-12-31). By estimate it takes most of a minute of 24-bit stereo at 88.2 kHz or more. Whoever raises the 16 MB meets the next limit: `fl/JulienneFl.cpp` reads no state over 64 MB (`maxStateBytes`) and returns without a word.
- **After a project is opened, double-click on Loop tempo gives 120** instead of what was found: `LoopFile::fromProject` does not set `tempo` when it has the FLAC (run on 2026-12-31). The guide promises the found tempo.
- `ProcessParam` and `valueOf` in `fl/JulienneFl.cpp` treat whatever is not Punch or Tails as Pitch ([parameters](parameters.md)).
- `JULIENNE_VERSION` is defined and never used: the window shows no version.

Whether the owner's two findings of 26 December are solved is OPEN (Q1): [STATUS](../STATUS.md).
