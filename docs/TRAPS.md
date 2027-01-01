# Traps

What went wrong before, or would, how it shows, and what to do instead. Search it for your symptom. Playbooks point here. J is Julienne, T is Tahdistin.

## Saved songs

**T1 (J). Automation of a new parameter moves Pitch, or its name is nonsense.** Only the enum was changed. It compiles; `ProcessParam` and `valueOf` take the last `else` for Pitch, and the name is read from beyond the list. [parameters](julienne/parameters.md). No test until you add one.

**T2 (T). After a new setting, projects lose their settings or are not cleaned.** The names in `Session::saved` or `Session::restore` were forgotten, which compiles. `tahdistin_session` fails in many places. [settings](tahdistin/settings.md#add-a-setting-as-clean-in-37ae9ef).

**T3. A key was renamed, the tests pass, and every old project has lost that value.** Tests save and open with the same code. Keep reading the old key, as `tails` beside `tailAmount`.

**T4. Finished songs sound different after an update.** The engine, the correction and the cleaning are worked out anew when a project opens. Tests compare with today's code and see nothing. What is saved: cuts (J); strums and counts (T). What to do: [J](julienne/sound-and-cuts.md#what-reaches-old-projects), [T](tahdistin/hearing-and-correcting.md#steps).

**T29 (T). An update changes nothing in an old project.** On purpose: a finished take keeps its old sound by saved marks. Find the beat does not end that once there is a count, it only shows it. What does, and for whom: [saved-state](tahdistin/saved-state.md#marks-for-an-old-sound).

**T5 (J). A loop is gone from a project, with "Not found" and a path.** Its FLAC was over 16 MB, so only the path was saved, and the file has moved. Bring the file back **before** the project is saved again: saving without it loses the cuts.

**T6 (J). Double-click on Loop tempo gives 120.** The project was opened from its FLAC, which does not say what tempo was found. Known fault; Undo helps.

## FL Studio

**T7 (J). Notes are silent, or play a slice 60 keys away.** FL counts a note's own pitch from MIDI note 0, and the final one from C5. `keyOf` compares both, since some channels are said to differ. Keep it (`d0b2c3e`). Guard: `fl_plugin`.

**T8 (J). Notes sent to the Piano roll are silent.** The SDK's C++ header calls a note's volume an int; FL reads a float from 0 to 1, as its Delphi header says. Copy the bits with `memcpy`, as `dump` does (`f3529d4`). Guard: `fl_plugin`.

**T9 (J). The window is dead after the first loop was chosen.** That was `juce::FileChooser` on Windows. Use `ui/OpenDialog.h` (`0537e1e`). Guard: `fl_plugin` on Windows, "The first loop". Whether the owner still sees a freeze is OPEN (Q1).

**T10 (J). FL freezes, or levels are read after they were freed.** FL frees a voice's levels when `Voice_Kill` returns. That call waits until the mixer has copied them, so while `reading` is set `Gen_Render` must not call FL, whose window thread may be the one that waits.

**T11 (T). The song's tempo is 110.0999985.** FL sends a float. `ProcessEvent` rounds to three places.

**T12 (T). FL cannot open the clip.** The path had letters such as ä. `Session::writeWav` writes plain names, and `plainPath` gives FL Windows' short form of the folder.

**T13 (T). A take goes on after Stop, or plays twice.** FL's Stop calls `player.stop()` (`5fab0dc`). Send to Playlist turns Play with song off, and the next take turns it on again.

## Sound

**T14 (J). Clicks at soft hits in a slower song.** Around a hit the reading between samples reaches over two sounds. Mended in `27c9654` by reading the few samples there exactly. Guard: `clicks`.

**T15 (J). A flutter or a pause at every hit of a big, roomy loop.** Whatever starts anew at each hit is heard there. Such loops play as one stream ([D14](DECISIONS.md)).

## Finding the beat (T)

**T16. The beat finder looks perfect on GuitarSet.** Every take there starts on beat 1 at 0 s. Use `--elsewhere` or `--gate`.

**T17. "Too many false strums."** GuitarSet lists notes, not muted strokes, and its times are about 8 ms late. Listen before you raise `clearEnough`.

**T18. A waltz is counted as 6/8, or triplets as swing.** The strums are the same. The other count must be offered, and the finder must say that it is unsure.

**T19. Two takes become one.** Less than 1.8 s between them. The user can set Pause between takes.

**T20. Turning a new control does nothing.** Its field in `Order` is missing in the comparisons at the top of `Workshop::work`, so the old result is kept.

## Tests and CI

**T21. `budget` fails without a change in the engine.** It measures time, and the machine was busy. Run it alone; it takes the best of three. [More](playbooks/build-and-test.md#which-test-for-which-code).

**T22. A test crashes on Windows only.** The stack is small there and a `Session` is large: put it on the heap (`9b36ea8`).

**T23. A window or FL test clicks the wrong place.** A control moved and the coordinates did not, or the taskbar or the real mouse was in the way (`15156df`, `f3dfa4d`). [windows](playbooks/windows.md#steps).

**T24. Numbers differ between systems.** Standard libraries make other random numbers. Tests make their own noise (`fb9bddb`).

**T25. The Windows compiler crashes.** It did on the first `tests/guitar/GuitarTests.cpp`; plainer code helped (`484af7e`).

**T26. An app test expects a message about the sound card too early.** The card is looked at every 100 ms: wait for the message (`21fab1f`).

**T27. Setup says that Tahdistin is open, though it is closed.** Windows or a virus scanner holds the file for a moment. Setup waits five seconds (`5e8a9bd`).

**T28. `main` has a red cross, or no new dev build.** Usually the macOS job without a machine, which does not hold up `dev`; or `[skip ci]` in the squash message. [CI](playbooks/build-and-test.md#ci).
