# Julienne: parameters

Read this before you add or change anything that FL Studio can automate. For what belongs to a single slice, see the end.

Three rules decide everything here:

- **FL Studio stores automation by a parameter's number and as a fraction of its range** (0 to 65536). So a new parameter goes last, and a released one keeps its number, range and direction.
- **A project stores every value by name,** also those at their default. So a new default for Punch, Tails or Pitch would not touch projects that have the key. What reads projects *without* the key has its own fallback in `Session::restore`: that one never changes.
- **An old project has no key for your parameter.** Its fallback must give the old sound.

## Add a parameter

Tried on 2026-12-31 in a throwaway copy with a Level from 0 to 100 %: the changed code compiled, and the session tests passed. `adbfb1c` (Pitch) is a real example.

First decide to whom it belongs: Punch and Tails stay when another loop is loaded, Pitch belongs to the loop and `Session::handleAsyncUpdate` sets it back to 0.

1. `engine/Instrument.h`: an atomic, a setter that clamps, a getter. Use it in `Instrument::renderSlot` if it should be heard while a note sounds, in `Instrument::begin` if only from the next note on. Reversed slices go another way (`renderReversed`) and get neither Punch nor Tails. Nothing smooths such a value by itself: check that a jump does not click.
2. `app/Session.h` and `app/Session.cpp`, six places: the setter (with `remember` before the change and `edited` after it), the field in `Moment`, `now()`, `travel()`, `save()`, `restore()` with the fallback for old projects. `now()` fills `Moment` by position: add the field at the end.
3. `fl/JulienneFl.cpp`:
   - the enum, right before `paramCount`;
   - `paramNames`, `ProcessParam`, `valueOf`, `textOf`, and the first values of `reported`;
   - its menu in `openEditor`.

   **Nothing checks this.** With the enum alone changed it compiles; then the name is read from beyond the end of `paramNames`, and automation of the new parameter moves Pitch, because `ProcessParam` and `valueOf` take the last `else` for Pitch. Give Pitch a condition of its own.
4. `ui/Window.h` and `ui/Window.cpp`: a `Field`; `amount` or `field` with a help text; `onValueChange`; the two lists in `refresh()` (enabled, and the color of the number); its value in `showPlaying()`, since the host may move it; `resized()`; the menu in `HostTools` and `mouseDown`. The row at the bottom is full up to its right edge: see [windows](../playbooks/windows.md) before you move a control, because the FL test clicks at fixed places.
5. `tools/Stretch.cpp` if it changes the sound of a voice.
6. Tests: `tests/InstrumentTests.cpp` (what it does, and that nothing changes at its default); `tests/SessionTests.cpp` (`testProjects` for saving, `testOldProjects` without the key, undo in `testCuts`); `tests/FlHost.cpp` under "Punch" (name and value at its number); `tests/WindowTests.cpp` (`number`, and the count of help texts, 21 now).

**Check:** `ctest --test-dir build -R "instrument|session|fl_plugin"` in a full build passes, and an older project saved before your change opens with the old sound. The window test and the real DLL run in the pull request on Windows.

## Change a released one

- **Range:** no. Pitch over 24 semitones would turn an old clip's +12 into +24. Append a new parameter instead.
- **Meaning:** Tails was once a choice of three. `adbfb1c` made it a slider with the three at 0, 50 and 100 %, so old clips kept their meaning, and gave it a new key (`tailAmount`) beside the old one (`tails`), which is still read. Do it like that.
- **Default:** it stands in `engine/Instrument.h`, in `Moment`, in the window's double-click and in `reported`. The fallback in `restore` stays as it is.

## Something for each slice (as Attack or Reverse)

It goes into `Shape` in `engine/Loop.h`, and FL cannot automate it. An **untouched slice is not stored** (unless All was used), so it opens with whatever `Shape` has as defaults then: another default for attack, decay or reverse would change every old project. No test notices a changed default (tried with `decayCurve`). `Shape` is compared with `operator==`, so undo and saving see a new field by themselves.

1. **The field goes last in `Shape`,** since tests fill it by position, with a default that changes nothing.
2. **Saving,** in `app/Session.cpp`: a line in `toProject` and one in `fromProject`. A missing key read as `t["key"]` gives 0; where the default is not 0, use `getProperty` with it, as the curves do.
3. **Setter:** through `Session::shape`, as `setAttack`. It does undo, All and rebuilding; clamp the value.
4. **Sound:** `Instrument::begin` copies the slice's `Shape` when a note starts. Use it there, or in `Instrument::renderSlot` while the note sounds, for reversed slices too. `Instrument::shapeSound` **returns early without attack and decay**, and only after that return counts `played`: a field used there needs its own condition.
5. **Window:** the field and `showShape` in `ui/Window.cpp`; `ui/Slices.cpp` if it is drawn.
6. **Tests:** `testShapes` in `tests/InstrumentTests.cpp` and in `tests/SessionTests.cpp`, and the shapes in `tests/WindowTests.cpp`.

## A complete answer or change also covers

- Projects from before it, and the fallback that keeps them.
- Undo and redo, loading another loop, and all slices at once.
- FL's own menu on the control, the hint, and automation while a note sounds.
- Load: `budget` and `instrument_budget`, alone on a quiet machine.
- README table, guide, `docs/window.png`, version ([release](../playbooks/release.md)).
- Tahdistin, if `SliceVoice` or a player changed ([shared code](../playbooks/shared-code.md)).
- The planned VST3 will need the same list with IDs of its own ([formats](formats.md)).
- The owner's ears for anything that sounds.
