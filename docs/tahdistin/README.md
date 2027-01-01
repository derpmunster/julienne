# Tahdistin: entry point

Read this before any work on Tahdistin. Rules for both products are in [CLAUDE.md](../../CLAUDE.md), the shared parts in [shared-code](../playbooks/shared-code.md).

An editor for whole recorded guitar takes (the name is Finnish for pacemaker): record or load, cut, clean, find the beat, quantize, find the best of many takes, save. It does not correct live playing. Two forms with the same window and session:

- a native FL Studio **effect**, `fl/TahdistinFl.cpp`;
- a **Windows app**, `Tahdistin.exe`, with a sound card instead of FL, `standalone/`.

64-bit Windows only. There is no VST3 and no Mac version, and no record that the owner plans one. Version: `TAHDISTIN_VERSION` in `CMakeLists.txt`, and nowhere else. What users are promised is in the [README](../../README.md#tahdistin) and in `docs/Tahdistin Users Guide.pdf`.

## For your task

| Task | Read |
| --- | --- |
| A setting that FL can automate, something saved with a take, a purpose | [settings.md](settings.md) |
| What a saved key means; why an old project sounds old, and what ends that | [saved-state.md](saved-state.md) |
| Finding strums, beats and takes; correcting; cleaning; trimming | [hearing-and-correcting.md](hearing-and-correcting.md) |
| Recording, sound card, latest take, files | [app.md](app.md) |
| The window | [windows](../playbooks/windows.md) |
| Methods and measurements of the beat finder | [guitar/README.md](../../guitar/README.md) |

## Rules

1. **`enum Setting` in `tahdistin/Session.h` only grows at its end.** FL automates by number, projects store by name. Guard: `tahdistin_fl_plugin` checks the names of 0 and 1 and that there are 9. **The places of 2 to 8 have no test.**
2. **Names on screen may change, saved names may not.** The state says `on`, `extreme`, `clicks`, `peaks`; FL shows Quantize, Exactly on the grid, Crackle, Loud spikes.
3. **Old projects sound as they did,** as far as the code remembers how: a missing key means an old version. The marks, and what clears them: [saved-state.md](saved-state.md#marks-for-an-old-sound). No `clean`: up to 0.3.1, the amounts alone counted. Guard: `tahdistin_session` ("a project from 0.2.0", "from 0.3.1", "from 0.6.0"), with projects that the test makes itself.
4. **Strums and counts are saved with the project,** so that better ears do not change a finished song. Never drop that; `tahdistin_session` fails without the strums. **What is made from them is not saved:** correction, joins, stretching and cleaning are worked out anew when a project opens. A change there reaches finished songs, unless a saved mark keeps the old way, as `stretchedBefore` does.
5. **The recording never changes, a new take stays as it came in until a button is pressed, and everything can be undone.** Finding the beat or the takes moves nothing (pull request 19). Guards: `tahdistin_session`, `tahdistin_session_takes`, window tests.
6. **In the app the input is never heard,** since a microphone would howl through the speakers: only one side of the sound card is open at a time, and `Player::keepInputSilent` mutes what comes in besides ([D42](../DECISIONS.md)). An input that is not connected is never replaced by another one. Guards: `tahdistin_app_card`, and `tahdistin_app_take` ("nothing went to the speakers").
7. **The app does not lose the take.** Each file is complete before it replaces the old one; closing asks only if the take cannot be kept. Guard: `tahdistin_app_take`.
8. **`FPF_CantSmartDisable` stays:** the plugin plays although nothing comes in. Guard: `tahdistin_fl_plugin`.
9. **The judging set is for totals only.** The takes listed in `tests/guitar/GuitarSet.h` are never looked at or tuned on ([how](hearing-and-correcting.md#the-two-sets)).
10. **A count that is not sure says so.** Licks never claim to be sure.
11. **Windows' own sound only.** ASIO would need an agreement with Steinberg.
12. **Exactly one thing is filled with blue: what to do next.** Red means recording, too loud or something wrong, and green (`ink::changed`) that something was changed there. Text is 16 px or larger, and nothing is told by color alone. The four big buttons are the owner's choice (pull request 22).

## How a take becomes sound

`Session` holds the recording (`Source`), what was done to it (`Moment`, which is also one step of undo) and the settings. Every change sends an `Order` to `Workshop`. Its thread takes the newest order and repeats only the steps that changed:

```
cut -> clean -> analyze (strums, counts) -> correct (where each strum belongs) -> render
```

It gives `Player` a `Sound` with three versions, `recorded`, `clean` and `paced`, and the window an `Outcome`, at first perhaps a `preliminary` one without the beat. Strums and beats are found in the cut take, not in the cleaned one, so cleaning never changes a count. Each sound begins with 0.25 s of silence (`leadSeconds`), so that a first strum can come earlier: mind it whenever you turn seconds into frames of the take (`Session::toTake`, `toHeard`).

Threads: message (Session, Window), loader (files, FLAC), workshop, audio (`Player::process`), and in the app one that writes files. Settings are atomics that a host may set from any thread; in FL they take effect within 50 ms (`catchUp`). While FL renders to a file, `Eff_Render` waits for the workshop on purpose.

## Where things are

| Path | What |
| --- | --- |
| `guitar/` | Library without JUCE: strums, beats, correction, sound of the correction, licks, takes. Table in [guitar/README.md](../../guitar/README.md) |
| `tahdistin/Clean.h`, `tahdistin/Cuts.h`, `tahdistin/Ends.h`, `tahdistin/Player.h`, `tahdistin/Workshop.h` | Without JUCE: noise, crackle and spikes; the list of cuts; empty ends; audio thread; slow work |
| `tahdistin/Session.h`, `tahdistin/Purposes.h`, `tahdistin/PhoneFile.h` | Take, undo, saving; purposes and preferences; M4A in and MP3 out, through Windows |
| `tahdistin/Window.h`, `tahdistin/WindowPaint.cpp`, `tahdistin/Trace.h`, `tahdistin/Case.h` | The window; its painting; the paper; colors and controls |
| `standalone/` | The app: `Host`, `SoundCard`, `WindowsSound`, `Keeper`, `TahdistinApp` |

## Where things are kept

- **FL project:** 4 bytes of size, mark `TAHT`, a checksum, then a JUCE tree `Tahdistin`: the nine settings, `grid`, `purpose`, `habit`, `stoppedBySending`, and `Take` with cuts, noise, count, strums and the recording as `flac`. Several names mislead: [saved-state.md](saved-state.md).
- **App:** `%LOCALAPPDATA%\Tahdistin\Latest take\`, the state and the FLAC as two files; its settings beside that folder.
- **Shared by the app and all plugins:** `%APPDATA%\Tahdistin\Preferences.xml`, with the user's own purposes.
- **Saved takes:** the folder Tahdistin in the user's Documents, or where Save As put them. `savedAs` in `Take` is the file that Save writes over.

## Known faults and limits, not fixed

- **A very long take can be lost in FL.** A FLAC may have up to 600 MB (`mostPackedBytes` in `tahdistin/Session.cpp`), but `fl/TahdistinFl.cpp` reads at most 512 MB (`maxStateBytes`) and else returns without a word. Above 600 MB the project is saved without the sound; the app warns, FL does not. By estimate only near half an hour of stereo at 96 kHz. Read in the code, not run.
- A project whose checksum is wrong opens empty in FL, without a message. Julienne tells the user.
- `version` is saved and never read: an older Tahdistin opens a newer project and drops what it does not know.
- Limits of the ears: solos, very loose playing, a pushed waltz taken for a shuffle, 5/4 never tried ([guitar/README.md](../../guitar/README.md)).
- What nobody has tried by hand: [STATUS](../STATUS.md#not-tried-by-a-person).
