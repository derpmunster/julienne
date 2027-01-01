# Decisions

What was decided for both products, why, and what replaced it. Read the entry before you undo something that looks odd. Dates are of December 2026. **Owner** marks the owner's own word; the others were made while building, with the evidence named. J is Julienne, T is Tahdistin.

A new decision gets the next number at the end and a line in the index. A replaced one stays, with "Superseded by" in its status, here and in the index.

**More history:** the pull requests say what was measured, tried and not tried (`gh api repos/derpmunster/julienne/pulls/22 --jq .body`); 1 is Julienne's look, 2 to 7 are the guitar quantizer, 8 is the stretcher, 9 to 24 are Tahdistin, except 11 (links). How the guitar quantizer grew, with numbers: [guitar/README.md](../guitar/README.md). Commits from before pull request 1 tell the story of Julienne's stretcher.

| | For | Decision | Status |
| --- | --- | --- | --- |
| D1 | Both | Two products in one repository, with one dev release | Holds |
| D2 | Both | Freeware with visible source, not open source | Holds |
| D3 | Both | People are sent to eetusalin.fi, not to GitHub | Holds |
| D4 | Both | US English in everything people read | Holds |
| D5 | Both | Fixes to copied code are carried over by hand | Holds |
| D6 | Both | The C++ runtime is built in, the FL SDK is fetched | Holds |
| D7 | J | VST3, standalone and macOS are planned | Holds |
| D8 | J | Three layers, each stretched its own way | Holds |
| D9 | J | The project keeps the loop, as FLAC | Holds |
| D10 | J | Slices by length: from two bars to a quarter of a beat, or at every hit | Superseded by D11 |
| D11 | J | A number of slices, 2 to 32, each starting on a hit | Holds |
| D12 | J | Cuts are saved with the project | Holds |
| D13 | J | A loop that is one long wash is chopped, and the chops die away | Superseded by D14 |
| D14 | J | A wash flows as one stream | Holds |
| D15 | J | Tails: soft, medium or strong | Superseded by D16 |
| D16 | J | Tails and Pitch as sliders | Holds |
| D17 | J | Our own file dialog on Windows | Holds |
| D18 | J | A slice ends over 15 ms, with its own last moment turned around | Holds |
| D19 | J | Send to Piano roll only adds notes | Holds |
| D20 | J | Slate, off-white and orange | Holds |
| D21 | T | The player's own pattern is the goal, not a grid | Holds |
| D22 | T | A strict grid as a second goal | Holds; its stretcher replaced by D41 |
| D23 | T | Strums are moved by joins, not by stretching | Holds |
| D24 | T | Strums are found by new notes, not by sudden noise | Holds |
| D25 | T | A trimmed recording begins on a beat | Holds |
| D26 | T | A judging set that nobody tunes on | Holds |
| D27 | T | A new take is counted and corrected at once | Superseded by D28 |
| D28 | T | Nothing happens to a take by itself | Holds |
| D29 | T | Knobs, and the words Detect, Pacing, Clicks and Peaks | Superseded by D30 |
| D30 | T | Four big buttons, purposes, and one blue next step | Holds |
| D31 | T | The amounts of the purposes: 50 % noise, 20 % crackle | Holds |
| D32 | T | The song's tempo only when the take fits it | Holds |
| D33 | T | An app beside the plugin, with one Setup for both | Holds |
| D34 | T | Windows' own sound, no ASIO | Holds |
| D35 | T | Our own WASAPI input | Holds |
| D36 | T | Windows decodes phone recordings and encodes MP3 | Holds |
| D37 | T | FL's Stop also ends listening in the window | Holds |
| D38 | T | Recordings up to half an hour | Holds |
| D39 | T | Changes are marked on the paper | Holds |
| D40 | T | Save and Save As, with icons | Holds |
| D41 | T | The grid has a stretcher of its own | Holds |
| D42 | T | In the app the input is never heard | Holds |

### D1. Two products in one repository, with one dev release
28 December, `e1f5316`. Tahdistin uses Julienne's reading of files, its stretcher, build and installer. Each keeps a version, ID, look, guide and page of its own. The price: a merge for one makes a new dev build of both.
Status: holds.

### D2. Freeware with visible source, not open source
See `LICENSE.txt`. **Owner.** Terms are the owner's to change.
Status: holds.

### D3. People are sent to eetusalin.fi, not to GitHub
**Owner,** 29 December (`d3d285e`): installers, license, guides. 31 December: READMEs too; GitHub links there only for building and source.
Status: holds.

### D4. US English in everything people read
**Owner,** 26 December. Comments in the code are British in places and may stay.
Status: holds.

### D5. Fixes to copied code are carried over by hand
**Owner,** 31 December, for all products of the family. Here it concerns ÄfÄX and the two FL wrappers.
Status: holds.

### D6. The C++ runtime is built in, the FL SDK is fetched
Nothing to install before the plugin. The SDK's headers belong to Image-Line and are never committed. As in ÄfÄX.
Status: holds.

### D7. VST3, standalone and macOS are planned
**Owner,** 31 December: say "planned". The README had read as if they existed. Nothing is begun ([formats](julienne/formats.md)).
Status: holds.

### D8. Three layers, each stretched its own way
`3898cda`. Tones, bass and noise break in different ways when slowed (`engine/Layers.h`).
Status: holds.

### D9. The project keeps the loop, as FLAC
So that a missing file does no harm. Above 16 MB only the path is kept, which nobody is told ([known faults](julienne/README.md#known-faults-not-fixed)). Why 16 MB is not recorded.
Status: holds.

### D10. Slices by length: from two bars to a quarter of a beat, or at every hit
`84cc8f4`. Every hit alone "cut a busy drum loop too fine to play".
Status: superseded. Superseded by D11.

### D11. A number of slices, 2 to 32, each starting on a hit
26 December, `7ea0a75`, version 0.0.8. Supersedes D10. Older projects keep their cuts through `oldCuts`.
Status: holds.

### D12. Cuts are saved with the project
27 December, `58f0fe1`. The finder of hits may improve, while the notes of a project need the same slices.
Status: holds.

### D13. A loop that is one long wash is chopped, and the chops die away
26 December, `f5b095e` to `c8d9f55`: only the recording, then each chop once, then a room that rings on, then a low-pass that closes. Each step mended a flutter or a pause of the one before.
Status: superseded. Superseded by D14.

### D14. A wash flows as one stream
26 December, `654f87b`. Supersedes D13 as the standard. The older way lives on in `WashPlayer`, for Tails above 0.
Status: holds.

### D15. Tails: soft, medium or strong
`654f87b`.
Status: superseded. Superseded by D16.

### D16. Tails and Pitch as sliders
27 December, `adbfb1c`. Supersedes D15. The three old choices are 0, 50 and 100 %, so old projects and clips mean the same.
Status: holds.

### D17. Our own file dialog on Windows
26 December, `0537e1e`. JUCE's kept the window from taking any click until Windows had cleaned up after it, and once it never did.
Status: holds.

### D18. A slice ends over 15 ms, with its own last moment turned around
`58f0fe1`. Within 2.7 ms it clicked whenever bass was ringing.
Status: holds.

### D19. Send to Piano roll only adds notes
The plugin cannot see what is there, so it deletes nothing. Auto does it for the first loop on a new channel, and is a setting of the user.
Status: holds.

### D20. Slate, off-white and orange
26 December, pull request 1. **Owner** chose "direction B" of two. Orange only for cuts, what is selected and Send to Piano roll.
Status: holds.

### D21. The player's own pattern is the goal, not a grid
27 December, `8de6452`. A strum that always comes late stays late. On screen: My usual feel.
Status: holds.

### D22. A strict grid as a second goal
28 December, `f5a4020`. First called Extreme, and still so in code. The gaps are stretched, since strums move too far for joins: up to 0.6.0 by Julienne's stretcher, since then as in D41.
Status: holds, but for the stretcher.

### D23. Strums are moved by joins, not by stretching
27 December, `d26e069`. Every attack stays the recording's own. Rejected: stretching, except for D22.
Status: holds.

### D24. Strums are found by new notes, not by sudden noise
27 December, `1189c86`. 78 % found within 50 ms became 93 % on the judging set.
Status: holds.

### D25. A trimmed recording begins on a beat
27 December, `d26e069`. Without this bonus two of five takes were half a beat off. **Owner** approved all five counts by ear. It rests on these five only.
Status: holds.

### D26. A judging set that nobody tunes on
27 December. With one set, tuning measures itself. Gate 1 is 28 of 34 right with a click, at most 2 wrong while sure.
Status: holds.

### D27. A new take is counted and corrected at once
Up to 0.2.0, with a switch called Pacing.
Status: superseded. Superseded by D28.

### D28. Nothing happens to a take by itself
29 December, `21fab1f`, version 0.3.0, asked for by the **owner** (pull request 19). Supersedes D27. Projects from before sound as they did.
Status: holds.

### D29. Knobs, and the words Detect, Pacing, Clicks and Peaks
Up to 0.3.1.
Status: superseded. Superseded by D30.

### D30. Four big buttons, purposes, and one blue next step
30 December, `37ae9ef`, version 0.4.0. **Owner** picked this direction. Supersedes D29. Built around five tasks whose clicks are counted by tests.
Status: holds.

### D31. The amounts of the purposes: 50 % noise, 20 % crackle
Measured on five real takes with noise added: more noise removal gains next to nothing, more crackle removal mends picks that were never broken. Not judged by ear: OPEN (Q4).
Status: holds.

### D32. The song's tempo only when the take fits it
28 December, `e1f5316`. A tempo 17 % too fast once gave a wrong count that claimed to be sure.
Status: holds.

### D33. An app beside the plugin, with one Setup for both
29 December, `570299b`, `fd8535f`. The user ticks what to install.
Status: holds.

### D34. Windows' own sound, no ASIO
29 December, pull request 13, "as decided". ASIO needs an agreement with Steinberg.
Status: holds.

### D35. Our own WASAPI input
29 December, `59a4bed`. JUCE's holds about 20 ms and lost pieces when the computer stalled for 25 ms. Nobody hears the input while recording, so it may be late.
Status: holds.

### D36. Windows decodes phone recordings and encodes MP3
30 December, `75f016f`, `37ae9ef`. Nothing to ship. Not there outside Windows.
Status: holds.

### D37. FL's Stop also ends listening in the window
28 December, `5fab0dc`. **Owner:** Stop ends whatever a plugin plays by itself.
Status: holds.

### D38. Recordings up to half an hour
31 December, `83b202b`, for Find takes. It was ten minutes.
Status: holds.

### D39. Changes are marked on the paper
31 December, version 0.6.0. **Owner,** after using 0.5.0: users should see where they have made changes. Green, with a word on each, since nothing is told by color alone; blue and red keep their meanings. Cuts get their labels first, because what is gone can't be seen otherwise.
Status: holds.

### D40. Save and Save As, with icons
31 December, version 0.6.0. **Owner.** In the app only: FL Studio keeps Send to Playlist. Chosen while building: the icons keep their words; Save goes on with the file that it or Save As wrote, never the loaded recording; a file that is dragged out or sent to the Playlist is always a new one, since another program goes on using it.
Status: holds.

### D41. The grid has a stretcher of its own
31 December, version 0.6.1. **Owner,** after using 0.6.0: quantized clips had artifacts and the stretching was not smooth. Julienne's stretcher starts afresh at each hit. In a riff that rings on, its waves did not fit the recording at the next strum, and the 7 ms fade between them is the likeliest cause of the thumps. `guitar/Bridge.cpp` turns every partial on the way so that it arrives in phase. This replaces the stretcher of D22.
In the same version, for both goals: loose sixteenths are no longer taken for sixths of a beat, a strum whose place is taken goes to the next free one, and leveling raises no strum beyond full scale. Real sextuplets played very loosely got worse ([guitar/README.md](../guitar/README.md)).
Finished projects keep all of the old sound behind `stretchedBefore`, until they are counted anew; the button Find the beat alone does not do that ([saved-state](tahdistin/saved-state.md#marks-for-an-old-sound)).
The owner approved the sound the same night, on a before and after of that riff.
Status: holds.

### D42. In the app the input is never heard
29 December, `570299b`. A microphone would howl through the speakers. Two safeguards: only one side of the sound card is open at a time, and `Player::keepInputSilent`, called by `SoundCard`, mutes what comes in. Keep both. In FL Studio the plugin passes its input on, as an effect should.
Status: holds.
