# Julienne

This repository has two products: **Julienne**, a sample slicer, and [**Tahdistin**](#tahdistin), an editor for recorded guitar takes.

Julienne is a tempo-synced sample slicer for FL Studio on Windows. VST3, a standalone app and macOS are planned.

![The window: the loop on top, cut into slices on its hits, and the selected slice large below it](docs/window.png)

**Where it stands:** there is a first native FL Studio version for Windows to try. VST3, a standalone app, macOS and more editing of single slices are planned; none of them exists yet.

## Try it in FL Studio (Windows)

1. Download the installer from [Julienne's page](https://eetusalin.fi/projects/julienne/).
2. Close FL Studio and run it. It finds every FL Studio on the PC and replaces an older Julienne. Windows may warn about an unknown publisher, because it is not signed: choose **More info**, then **Run anyway**.
3. In FL, open the Plugin Manager, press **Find installed plugins**, and add Julienne from there.

To copy the files by hand instead, take the zip and follow its `README.txt`.

How to use everything is in the [user's guide](docs/Julienne%20Users%20Guide.pdf), which the installer brings along. In short:

Drop a loop on the window or on the channel's button. It finds the tempo, cuts the loop into 8 slices, each one starting on a hit, and writes the groove to the Piano roll. Change the project tempo and it follows.

| Where | What it does |
| --- | --- |
| Loop tempo, ½, ×2 | The loop's own tempo. When the guess is half or double, one click fixes it |
| Slices | How many, from 2 to 32. Every slice starts on a hit, on the beat or off it, and one more leaves the other cuts where they are |
| The loop | Click a slice to hear and select it, Shift-click to select several. Drag a cut to move it: it jumps to hits, unless you hold Alt. Double-click to add a cut, or on a cut to remove it |
| The large slice | Drag the white dots to fade the slice in and out, and the line between them to bend it |
| Attack, Decay, Curve, Reverse | The same in numbers, for all selected slices. **All** works on every slice. The times stay the same at every tempo |
| Punch | How much kicks and plucks keep their recorded length in a slower song |
| Tails | What rings between the hits in a slower song. At 0 it stays, and the loop flows. Further up it dies away before the next hit, for drier chops |
| Pitch | The whole loop up or down, 12 semitones each way, without a change in time. Every loop starts at 0 |
| Send to Piano roll | Writes the groove again. It adds notes and deletes none. **Auto** does that for the first loop on a new channel |
| Keys | The slices go up from C5. B4 plays the whole loop |

The arrows undo and redo everything. Click a number to type, double-click it for its standard value. The line at the bottom explains whatever the mouse is on.

The loop is saved inside the project, so it stays when the file is moved or deleted. Only one that takes more than 16 MB as FLAC is still read from its file.

## Tahdistin

Takes in whole guitar takes, cuts and cleans them, and brings strums onto the beat. A take stays as it came in until you change it. It is a Windows app of its own and an effect for FL Studio, and both do the same with a take. The name is Finnish for pacemaker, and so is its look.

![The window: the take as an ECG on paper whose squares are the beats, and below it four big buttons: Clean, Find the beat, Quantize, Send to Playlist](docs/tahdistin-window.png)

The installer is on [Tahdistin's page](https://eetusalin.fi/projects/tahdistin/), and how to use it is in its [user's guide](docs/Tahdistin%20Users%20Guide.pdf). In short:

| Where | What it does |
| --- | --- |
| Load, Record | A file of up to half an hour, phone recordings (M4A) too, or a take from the mixer track together with the song |
| What is this recording for? | Just clean it, Keep my feel, Sit with the drums, or Tight to the grid. It only sets where the amounts start. Same as last take does it all in one press, and My own keeps your amounts by name |
| The paper | Drag to select, jumping to the beats. Delete, Silence, Fade, Keep only this, Leave as played. The recording never changes, and everything can be undone. Each change is marked in green where it was made: what was cut, silenced, faded or left as played |
| Find takes | For a recording in which the same thing is played many times: shows where each take is, which ones are whole, and which one is played best. Press a number to hear another one. Keep only this take removes the rest, and Undo brings it back. Looking changes nothing |
| Clean | Takes away noise (hiss, static, hum), crackle and loud spikes, and cuts the empty ends. Trim ends does only the last of these |
| Find the beat | Finds the tempo and the bars. Or type the tempo, or tap it. Press a count to hear it with the metronome |
| Quantize | Moves the strums to where you usually play them, or exactly onto the grid, as far as you want. A second press takes it back |
| Save, Save As, Send to Playlist | The finished take as a WAV or an MP3 from the app, where Save updates the same file and Save As chooses the name and the place. In FL Studio, as an audio clip on the Playlist, or the take plays in its place in the song |

![Fourteen takes in one recording, numbered above the trace. The best one is selected, and Keep only take 2 removes the rest](docs/tahdistin-takes.png)

![A take with three changes, each marked in green on the paper: a cut, a silenced part and a fade](docs/tahdistin-changes.png)

How well it hears strums and beats is measured in [guitar/README.md](guitar/README.md). It doesn't correct live playing.

The app needs no FL Studio. It records from the sound card, shows how loud the guitar comes in, takes the song's tempo by hand, opens with the latest take, and saves the finished one as a WAV or an MP3. From version 0.2.0 on, one Setup file has both, and asks whether to install the app, the plugin, or both. Version 0.1.1 has the plugin alone.

![The app's window: the same, with Save, Save As, the sound card and the input level instead of the Playlist and the song](docs/tahdistin-app-window.png)

## Build and test

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

Needs CMake 3.25 and a C++20 compiler; JUCE and the FL SDK headers are downloaded at pinned versions. `-DJULIENNE_PLUGIN=OFF` builds only the engine, which needs nothing else. The tests make their own sounds. On Windows one of them loads the DLL and drives it the way FL Studio does, and another one does everything a mouse can do in the window. On Linux run those with `xvfb-run build/julienne_window_tests` and `xvfb-run build/tahdistin_window_tests`.

`tahdistin_app_host Tahdistin.exe` starts, uses and closes the finished program. It isn't among the tests, because it writes where Tahdistin keeps its latest take.

`tahdistin_card_tests` lets it record and play through a sound card whose output comes back in through its input. The workflow [Tahdistin with a sound card](.github/workflows/sound-card.yml) does both on one of GitHub's Windows machines, with a virtual cable. It is started by hand, because it needs a download from the cable's maker.

Every change to `main` is built and tested on GitHub's machines. The result, which may be unfinished, is the [dev build](https://github.com/derpmunster/julienne/releases/tag/dev), for testing.

One more test plays real drummers. It needs a folder of the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) (CC BY 4.0), which has recordings together with what was played:

```
build/julienne_tests drummers groove/drummer1
```

## Hear it on your own loop

```
build/julienne_stretch loop.wav slow.wav --bpm 133 --to 90
build/julienne_stretch loop.wav ride.wav --bpm 133 --to "0:133 8:133 24:66 24:180" --beats 48 --click
```

The second line glides from 133 to 66 BPM, jumps to 180, and adds a metronome. `--punch 0` stretches kicks and plucks like everything else, to hear the difference, and `--tails 50` lets the ringing die away.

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
| `ui/` | Julienne's window. Tahdistin uses its `Look` and `OpenDialog` too |
| `guitar/` | Finding strums and beats in recorded guitars, and correcting them, for Tahdistin. [What it can do](guitar/README.md) |
| `tahdistin/` | The rest of Tahdistin: `Clean` removes noise, `Cuts` is the list of cuts, `Player` is the audio thread, `Workshop` does what takes longer, `Session` is the take with undo, `Window` and `Trace` are what you see |
| `fl/` | The FL Studio wrappers |
| `standalone/` | Tahdistin as a program of its own: `SoundCard` records and plays, `Keeper` keeps the latest take, `Host` brings them together with the session, and `TahdistinApp` is the program around the window |
| `tests/` | What all of this promises, measured |
| `tools/` | Command line tools: `julienne_stretch` above, `julienne_quantize` for guitar takes, and two that draw the windows into pictures |
| `docs/` | The user's guides, and notes for whoever works on the code. Start at [CLAUDE.md](CLAUDE.md) |

## License

Freeware: free to use for personal and commercial work. The source is here to read and to build for yourself, but it is not open source. See [LICENSE.txt](LICENSE.txt) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
