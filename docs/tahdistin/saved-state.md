# Tahdistin: what is saved, and what keeps old projects as they were

Read this before you touch a saved key, or when a project sounds old, or new, after an update. The code is `Session::saved` and `Session::restore` in `tahdistin/Session.cpp`. The app's latest take holds the same. How to add a key: [settings.md](settings.md).

**No test notices a renamed key,** except the few that a test names itself: tests save and open with the same code. Never rename one.

## Keys whose names mislead

Beside the settings:

| Key | What it is |
| --- | --- |
| `on` | The switch Quantize |
| `timing`, `clicks`, `peaks` | How much, Crackle, Loud spikes |
| `extreme` | **The switch** between My usual feel (0) and The grid (1) |
| `grid` | Not that switch: **how many places a beat has** on the grid, 2, 3 or 4; 0 is Auto |
| `habit` | What Same as last take does, packed into one number |
| `stoppedBySending` | Play with song was turned off by Send to Playlist |

In `Take`:

| Key | What it is |
| --- | --- |
| `songBpm`, `askedBpm`, `fitBpm` | The song's tempo; the one typed or tapped; the one the result gets (0: by itself, below 0: its own) |
| `tapped`, `confirmed` | The tempo was only tapped; a person said yes to the count |
| `reading`, `beatsInBar`, `barLater` | Which suggestion; 0 is as found; beats that beat 1 was moved by |
| `strums` and each `Reading` | What was heard, and every count offered |
| `takesIn`, `pause`, `kept`, `heardBpm`, `heardInBar` | Find takes: where it looked, the pause between takes, which was kept, the count from all |
| `noiseFrom`, `noiseTo` | The place that is only noise, in frames of the recording |

**`Preferences.xml` has saved keys too:** `names` in `tahdistin/Purposes.cpp` are the keys of users' own purposes, and `quantizes` and `exactly` beside them. Renamed, those purposes lose their amounts without a word.

## Marks for an old sound

| Mark | Up to | If the key is missing | What it keeps |
| --- | --- | --- | --- |
| `listens` | 0.2.0 | true | The take was counted at once |
| `evenBars` | 0.2.0 | true if `listens` is missing too and Quantize is off | Even bars without Quantize |
| `countedBefore` | 0.3.1 | true | `Rules::upTo031`: no answer to a count that the strums don't keep to, and all that `upTo060` keeps |
| `stretchedBefore` | 0.6.0 | true if Quantize is on | `Rules::upTo060`: the old places for loose sixteenths, strums without a free place, louder peaks, and Julienne's stretcher on The grid |

`Session::order` turns the last two into `Rules`; `countedBefore` wins. The marks are saved again, so an old sound survives any number of updates.

**What ends it:** `Session::askAgain` and `Session::sameAsLast` clear the last three marks. `askAgain` runs in `detect`, `chooseReading`, `setBpm`, `setBeatsInBar` and `moveBar`; a new take starts without marks. Turning Quantize off and on, the amounts, cleaning and cuts keep the last two. Undo brings them back.

**For a user:** pressing Find the beat is *not* enough once there is a count. `Window::findBeat` then only shows it. Emptying the tempo box counts anew, as does another count, a typed or tapped tempo, Beats in a bar or Beat 1. Each turns Quantize off: press it again.
