# Tahdistin: settings, what a take remembers, purposes

Read this before you add something that a user can set. First decide what it is:

| It is | Example | Where it lives | FL can automate it |
| --- | --- | --- | --- |
| A setting | Noise, Timing, Clean | `enum Setting` | yes |
| Something about this take | grid, count, cuts | `Moment`, saved in the state | no |
| A preference of the user | details open, own purposes | `Preferences`, shared by the app and all plugins | no |

Choose a setting only if automation makes sense: its place is taken forever.

A project stores all settings by name, also those at their default. So a new default in `Session::standard` does not touch projects that have the key. FL stores automation by number and as a fraction of 0 to 1: a released setting keeps its place, range and direction.

## Add a setting (as Clean in `37ae9ef`)

Tried on 2026-12-31 in a throwaway copy, steps 1 to 3 with a setting that does nothing: the changed code compiled, and the session tests passed.

1. `tahdistin/Session.h`: the enum, right before `settingCount`.
2. The five lists of names, all in the enum's order:
   - `paramNames` in `fl/TahdistinFl.cpp`, `names` in `Session::adjust` (what Undo says) and `names` in `tahdistin/Purposes.cpp`. The compiler stops if one is short;
   - `names` in `Session::saved` **and** in `Session::restore`. The compiler says nothing. If they are forgotten, a name is read from beyond the list; `tahdistin_session` then failed in 13 places.

   A **swapped** pair in any of them is noticed by nothing but the few names that tests check.
3. `Session::standard`: its value in a new session, and what a double-click gives (0 if you add nothing). In `restore`, `missing`: its value for projects that do not have it, which must give the old sound. The two may differ, as for Noise, Crackle and Clean.
4. If it does work: a field in `Order` (`tahdistin/Workshop.h`), filled in `Session::order`, used in `Workshop::work`. **Add it to the comparisons with `was` at the top of `Workshop::work`,** or the old result is kept and turning the control does nothing. Only what is used in the last step, the rendering, needs no comparison: that step always runs.
5. `fl/TahdistinFl.cpp`: `isSwitch` if it is on or off; `ProcessParam` if automating it should switch something else on, as an amount of cleaning does.
6. What a new take does with it: `Session::use` switches Quantize and Clean off and leaves the amounts. Undo brings back every setting but Play with song (`Session::travel`): except yours too if it is about the song and not the take.
7. `tahdistin/Window.cpp`: the control, the list in `mouseDown` for FL's own menu, the values that follow the host, `reported` when something else changes it ([windows](../playbooks/windows.md)).
8. Purposes: into `standardPurposes` and the list in `Window::saveOwn` if a purpose should set it.
9. Tests: `tests/tahdistin/SessionTests.cpp` (saved, undone, and "a project from ..." without the key), `tests/TahdistinFlHost.cpp` (`NumParams == 9` and "nothing beyond the last one" move by one; add the name at your number), `tests/tahdistin/WindowTests.cpp`.

**Check:** in a full build, `ctest --test-dir build -R tahdistin` passes, and a project saved before your change sounds the same.

## Split a released setting in two (as Hum out of Noise would be)

Worked out from the code, not tried. Noise drives both: `removeHum` in `tahdistin/Clean.cpp` takes away `min (1, 2 x noise)` of the hum, so from 50 % on all of it.

1. The old setting keeps its number, key and range, and one of the two jobs. The new one goes last, as above, and gets a field of its own in `clean::Amounts`.
2. Without its key, `restore` gives the new one what the old one did: here `min (1, 2 x noise)`, not a fixed value. The same for users' own purposes in `Preferences.xml`.
3. **Old automation moves only the old setting,** and nothing tells an old clip from a new one. If a finished song should keep both, save a mark, missing in old projects, by which the new one follows the old until somebody turns it.

## Add something that a take remembers (as `grid`, `asPlayed`)

1. A field in `Moment` in `tahdistin/Session.h`, with a default that means "as before". Undo then has it by itself.
2. The change goes through `remember ("what Undo says")`; then `now.known = past.back().known`, unless the strums have to be found again; then `changed()`.
3. `Session::saved` and `Session::restore`: a key in `Take`, or beside the settings if the next take keeps it, as `grid` does. Clamp what you read. Say what a missing key means.
4. `Session::use` begins a new take with `now = {}`: carry over what should stay.
5. `Order`, `Workshop::work` and its comparisons, as above. `Session::isWorkedOn` if it is work that the app must ask about before the take is replaced.
6. **Lists are saved as bare numbers in rows:** a piece of `cuts` or `takesIn` is 4, a strum 3, a part of `asPlayed` 2. With a longer row old projects are misread: wrong cuts, or none. A new field of `Piece` or `Strum` needs a key of its own.
7. The app keeps it without more code, since `Keeper` writes what `saved()` gives.

`habit` packs three switches and the beats in a bar into one number up to 63. A fourth switch needs a key of its own.

## Purposes

The names in `tahdistin/Purposes.cpp` are [saved keys](saved-state.md#keys-whose-names-mislead).

`standardPurposes` in `tahdistin/Purposes.cpp` has the four. A purpose only sets where the amounts start and what comes next.

- **Amounts:** 50 % noise and 20 % crackle were measured on five real takes with noise added, not approved by ear: OPEN (Q4). Do not tune them without the owner. Projects are safe from a change: they store the amounts, and only the name of the purpose.
- **Name:** a project finds its purpose by name. Renamed, an old project opens with the right amounts but without its purpose, so "what comes next" changes. A user's own purpose with the new name would be hidden behind it.
- **A fifth one:** the window has exactly four buttons (`purposes` in `tahdistin/Window.h`, an array of 4), placed in `tahdistin/WindowPaint.cpp`. The owner chose the layout: ask.
- The table in the guide has all four with their numbers.

## A complete answer or change also covers

- Projects from before, and takes that the app kept from before.
- Undo, with a name that a user understands; Same as last take (`Habit`), if it should do this too.
- Both forms: the app has no host menu and no song.
- Rendering in FL to a file, right after a project opens.
- Guide, README table, pictures, version ([release](../playbooks/release.md)).
- The owner's ears for anything that sounds.
