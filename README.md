# Julienne

A tempo-synced sample slicer for FL Studio, VST3 and Standalone, on Windows and macOS.

![The window with a loop cut into sections of one beat](docs/window.png)

**Where it stands:** step 2 of 3. The engine is done, and there is a first native FL Studio version for Windows to try. VST3, Standalone, macOS and more editing of single slices come in step 3.

## Try it in FL Studio (Windows)

1. Download `Julienne-Windows-x64-Setup.exe` from the [dev build](https://github.com/derpmunster/julienne/releases/tag/dev).
2. Close FL Studio and run it. It finds every FL Studio on the PC and replaces an older Julienne. Windows may warn about an unknown publisher, because it is not signed: choose **More info**, then **Run anyway**.
3. In FL, open the Plugin Manager, press **Find installed plugins**, and add Julienne from there.

To copy the files by hand instead, take the zip and follow its `README.txt`.

Drop a loop on the window or on the channel's button. It finds the tempo, cuts the loop into sections of one beat, and writes the groove to the Piano roll. Change the project tempo and it follows.

| Control | What it does |
| --- | --- |
| BPM, ½, ×2 | The loop's own tempo. When the guess is half or double, one click fixes it |
| Slices | How long a slice is: 2 bars to 1/4 beat, or one for every hit. A section starts on the hit that is played there, so nothing is cut off |
| Punch | How much kicks and plucks keep their recorded length in a slower song |
| Attack, Decay, Reverse | For the slice you clicked last. Click "Whole loop" to set all slices at once. The times stay the same at every tempo |
| Curve | Bends the attack or the decay: 0 is a straight line, to the right it moves fast at first, to the left fast at the end |
| Dump to Piano roll | Writes the groove again. It adds notes and deletes none |
| Auto-dump | Whether the first loop on a new channel does that by itself |
| Keys | The slices go up from C5. B4 plays the whole loop |

The loop is saved inside the project, so it never goes missing.

## Build and test

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

Needs CMake 3.25 and a C++20 compiler; JUCE and the FL SDK headers are downloaded at pinned versions. `-DJULIENNE_PLUGIN=OFF` builds only the engine, which needs nothing else. The tests make their own sounds. On Windows one of them loads the DLL and drives it the way FL Studio does.

One more test plays real drummers. It needs a folder of the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) (CC BY 4.0), which has recordings together with what was played:

```
build/julienne_tests drummers groove/drummer1
```

## Hear it on your own loop

```
build/julienne_stretch loop.wav slow.wav --bpm 133 --to 90
build/julienne_stretch loop.wav ride.wav --bpm 133 --to "0:133 8:133 24:66 24:180" --beats 48 --click
```

The second line glides from 133 to 66 BPM, jumps to 180, and adds a metronome. `--punch 0` stretches kicks and plucks like everything else, to hear the difference.

## How the stretcher works

1. While a file loads, its hits are found and it is split into three layers that add up to the recording again: bass, ringing tones, and noise (sticks, snares, hats, air).
2. The attack of every hit plays as recorded and starts exactly on its beat, whatever the tempo did on the way there.
3. Short sounds stay short. The loader looks at how every hit goes on after its attack, in each layer separately. Kicks, other drums and plucks keep their recorded punch, pitch drop and fade, and only the gap after them grows. The Punch amount (0 to 100%, default 100%) says how much of that you want: turn it down when a long 808 should fill the slower bar.
4. Everything else fills the time in its own way. Tones ring on without a seam. Noise is replayed in short pieces, picked to repeat as little as possible, under the recording's own loudness curve. What lies under a kick stays where it is.
5. At the loop's own tempo and pitch the recording itself plays, bit for bit.

It adds no latency, and allocates, locks and reads nothing while it plays.

## What is where

| Folder | Contents |
| --- | --- |
| `engine/` | Plain C++20 without JUCE. `SliceVoice` plays a slice, `HitDetector` finds hits, `Layers` splits a loop, `ShortSounds` tells kicks and plucks from held notes, `TonalPlayer` and `NoisePlayer` stretch the layers. `Loop` holds the slices, `TempoGuess` finds the tempo, `Instrument` turns notes into voices |
| `app/` | Reading files in the background and saving projects |
| `ui/` | The window |
| `fl/` | The FL Studio wrapper |
| `tests/` | What all of this promises, measured |
| `tools/` | The command line tool above, and one that draws the window into a picture |

## Licence

Freeware: free to use for personal and commercial work. The source is here to read and to build for yourself, but it is not open source. See [LICENSE.txt](LICENSE.txt) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
