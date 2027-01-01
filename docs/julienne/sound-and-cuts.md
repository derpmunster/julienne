# Julienne: cuts, stretching, tempo, loading

Read this before you change how a loop is cut, how it sounds when slowed down or sped up, how its tempo is guessed, or which files load. The headers named in the [README of Julienne](README.md#where-things-are) explain the methods; start with `engine/Clock.h` and `engine/Layers.h`.

## What reaches old projects

| Change | New loops | Projects saved before |
| --- | --- | --- |
| Where `makeLoop` cuts | yes | no: the cuts are saved. Only those before 0.0.9 are cut again, by `oldCuts` and `firstCuts` |
| `findHits`, `pickSlices` | yes | cuts no (but see the line above); the sound yes, since layers are split at the hits; where a dragged cut snaps, yes |
| Layers, short sounds, players, Punch, Tails | yes | **yes, at once.** Nothing keeps an older sound |
| `guessTempo` | yes | no: the tempo is saved |

There is no switch for an older sound. If the owner wants one, save a number with the project and choose by it, with "missing" meaning today's sound.

## Change how it cuts

1. `makeLoop` in `engine/Loop.cpp` uses `cutAtHits`, `placesIn`, `beginningOf` and `dropEdges`. **`firstCuts` and `oldCuts` use some of these too.** Give a changed helper a parameter, or copy it, so that those two still cut as they did. `alsoFaint` is an example: true for `firstCuts`, false for new loops.
2. Keep what users are promised: every slice starts on a hit, one slice more leaves the other cuts where they are, a held sound is cut on the beats, at most 64 slices.
3. Tests: `instrument_slices`. It checks these promises on made-up drums, and `oldCuts` by its lines. Nothing checks where `firstCuts` cuts: compare its cuts before and after your change on some loops.

## Change how it sounds

1. Listen first, with and without the change, on the loop the complaint is about:

   ```sh
   build/julienne_stretch loop.wav slow.wav --bpm 128 --to 98
   ```

   It reads WAV only and also takes `--punch 0`, `--tails 50`, `--pitch 3`, `--click`, `--beats 48`, `--rate 48000`, and a list for `--to` such as `"0:133 8:133 24:66"`. It overwrites the result without asking, and prints how many hits it took for kicks, plucks, other drums and held sounds.
2. Find the part: a kick or pluck that is drawn out or cut short is `engine/ShortSounds.cpp`; a tone that flutters or is out of tune, `TonalPlayer`; hiss that sounds like water, `NoisePlayer`; a click at a hit, the players' edges or `SliceVoice::cross`; a loop with a hit on every sixteenth in a big room, `BedPlayer`. Which loops count as such a wash is decided in `findShortSounds`.
3. When in doubt whether a sound is held, treat it as held: a hole in a chord is worse than a pluck that rings too long (`engine/ShortSounds.h`).
4. Tests by name: `build/julienne_tests clicks`. The others are `hits recorded time smooth short held tails decay bed wash slices files budget`; it takes one name at a time, or none for all of them, in about a minute. A wrong name says NOT GOOD.
5. Real drummers, if you have a folder of the Groove MIDI Dataset (outside the repository): `build/julienne_tests drummers groove/drummer1`.
6. Tahdistin's grid uses the same voices: `ctest --test-dir build -R "guitar|tahdistin"`.

The owner found on 26 December that 128 to 98 BPM was "not as good as hoped". `0537e1e` of the same day keeps up to 100 ms of each hit as recorded instead of 30 (`SliceVoice::restartLayers`); whether that solved it is OPEN (Q1). Only the owner's ears can close it.

## Tempo and files

- `guessTempo` in `engine/TempoGuess.cpp`: data in the file, then its name, then its length. Half or double is the usual mistake, and the window has buttons for it. Tests: `instrument_tempo`, `session` ("Files").
- Formats and limits are in `LoopFile::fromDisk`: WAV, AIFF, MP3, FLAC, OGG, one minute. `LoopFile::extensions()` is the list for dialogs and drops, **and Tahdistin uses it too.** Messages for the user are the texts given to `failed`.
- **Another format:** `LoopFile::extensions()`, and the texts in `LoopFile::fromDisk`, `DropZone` in `ui/Window.cpp`, `Session::unreadable` in `tahdistin/Session.cpp`, `tahdistin/Trace.cpp` and both guides.
- **A longer loop** (`longestSeconds` in `app/LoopFile.h`): the texts in `LoopFile::fromDisk` and `DropZone`, and Julienne's guide. Tahdistin has a limit of its own. It also meets three limits of size: 16 MB of FLAC and 64 MB of saved state ([known faults](README.md#known-faults-not-fixed)), and 50 MB of memory.
- The loader adds 0.75 s of silence after the loop; `recorded` is the length without it.
- What is analyzed, played and saved is the same whole-number sound (`app/Pcm.h`): keep it so, or a project opens with other slices than it was saved with.

## A complete answer or change also covers

- Old projects: which of them change, said plainly, and the owner's yes for it.
- At the loop's own tempo and pitch still bit for bit (`recorded`), with a hit exactly on its beat (`time`).
- Slower and faster, pitch up and down, reversed slices, a wash, a held chord, one slice alone and the whole loop.
- Load and memory (`budget`, `instrument_budget`), and 500 ms for loading four bars.
- Tahdistin: The grid in projects up to 0.6.0.
- Guide and README if a promise changes; a clip before and after for the owner.
