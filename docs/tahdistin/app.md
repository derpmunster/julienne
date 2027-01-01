# Tahdistin: the app, its sound card and its files

Read this before you change `standalone/`, recording, `Player`, or what files are read and written. The app is the plugin's session and window with a sound card instead of FL Studio: a change in `tahdistin/` reaches both.

| Part | What it does |
| --- | --- |
| `standalone/TahdistinApp.cpp` | The program: one window, one instance, files dropped on its icon |
| `standalone/Host.h` | What FL is for the plugin: brings session, card and keeper together; asks before work is lost |
| `standalone/SoundCard.h` | Opens one side at a time, watches the device, says what went wrong |
| `standalone/WindowsSound.h` | Our own WASAPI input; the outputs are JUCE's |
| `standalone/Keeper.h` | Writes the latest take a second after a change, on a thread of its own |
| `HostTools` in `tahdistin/Window.h` | What only one of the two can do. An empty function hides the control; `openSound` makes it the app |

## What must hold

- **One side of the card at a time, soon neither.** Nothing that comes in is heard (`Player::keepInputSilent`, called by `SoundCard`, is the second safeguard; no test looks at it alone), and each side keeps the sample rate it has in Windows.
- **An input that is not connected is never replaced.** Nobody wants a whole take from the wrong microphone. A missing output is replaced.
- **Our own input stays:** JUCE's holds about 20 ms and lost pieces when the computer stalled for 25 ms; ours lets Windows keep up to a second (`59a4bed`). JUCE's is used only where ours can't be: two inputs with one name, or an odd format.
- **`Player::process` allocates nothing, waits for nothing, reads no files.**
- **`Keeper` writes a whole new file, then swaps.** Damaged files are moved aside, not deleted.
- **What a user would lose is asked about, nothing else is** (`Host::beforeReplacing`).
- **Windows' decoder and encoder** do M4A and MP3. Nothing is shipped, some editions of Windows lack them, and the DLLs are loaded when needed, so that the program starts without them.

## Test it

| Program | Where | What |
| --- | --- | --- |
| `tahdistin_app_take`, `tahdistin_app_card` in ctest | full build, Linux too | The app with a made-up sound card: keeping, crash, full disk, unplugged devices, no allocations |
| `tahdistin_app_host Tahdistin.exe` | Windows; CI runs it | The finished program. It uses the real folder of the latest take and stops if `%LOCALAPPDATA%\Tahdistin` exists |
| `tahdistin_card_tests CABLE` | Windows, workflow "Tahdistin with a sound card", started by hand | Records and plays through a virtual cable. **It turns devices off and on.** Without an argument it only lists them |
| `tests/tahdistin/plug-in-cable.ps1` | throwaway machine only | Installs a driver without asking |

M4A and MP3 are tested on Windows only, M4A with a small made-up file.

## Files

`Session::load` reads what `LoopFile::extensions()` lists (shared with Julienne) and, on Windows, M4A, MP4, AAC and 3GP; up to `longestTake`, half an hour. Equal sides become mono. `Session::writeWav` begins on a bar line, turns the name into plain letters because not every host reads others, writes 24 bits, or 32-bit float if the take is louder than full scale, and never overwrites a file. `writeMp3` in `tahdistin/PhoneFile.cpp` makes the app's MP3 from that WAV, 256 kbit/s or the best below it.

A longer `longestTake` meets the limits on saved size: [known faults](README.md#known-faults-and-limits-not-fixed).

## A complete answer or change also covers

- The plugin: does the same code run there, with the song's place and FL's Stop?
- Messages in the window that say what to do, in US English, and the guide's "Good to know".
- Setup, if a file is added or a path changes ([release](../playbooks/release.md)).
- What only a person with a guitar and a sound card can try. Nobody has yet: OPEN (Q3).
