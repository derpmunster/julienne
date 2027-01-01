# Tahdistin: hearing, correcting, cleaning

Read this before you change how strums, beats, bars or takes are found, how strums are moved, or how a take is cleaned or trimmed. Methods, numbers and limits are in [guitar/README.md](../../guitar/README.md); do not copy them elsewhere.

## Which file

| What is wrong | File | Then measure with |
| --- | --- | --- |
| Strums missed, or found where none are | `guitar/Strums.cpp` | `guitarset --tempo --takes` |
| Wrong tempo, count, bar, or sure when it should not be | `guitar/Beats.cpp`; under 5 s or 8 strums `guitar/Short.cpp` | `guitarset --elsewhere` (finds the tempo too), `guitarset --tempo --elsewhere`, `made-up` |
| A strum goes to the wrong place, or is too loud | `guitar/Correction.cpp` | `guitarset --tempo --correct` |
| Clicks, double strokes, dips in the result | `guitar/Corrected.cpp`: `Splicer`; for The grid `Stretcher` with `guitar/Bridge.cpp`, and Julienne's engine only for projects up to 0.6.0 | `guitarset --tempo --sound` |
| Takes joined, split, or the wrong best one | `guitar/Takes.cpp` | `rehearsals --takes`, `guitarset --rehearsals` |
| Noise, hum, crackle, spikes | `tahdistin/Clean.cpp` | `tahdistin_clean_tests in.wav out.wav 50 20 0` (percent of noise, crackle, spikes) |
| Empty ends | `tahdistin/Ends.cpp` | `tahdistin_ends` |

`--tempo` **gives** the finder the right tempo: with it no wrong tempo shows. The commands are arguments of `build/julienne_guitar_tests`; `guitarset` stands for a folder with GuitarSet, which is not in the repository (700 MB; [where to get it](../../guitar/README.md#measure)). Without it only `made-up`, `rehearsals` and the tests can run: say so in your report. In code, "extreme" is what the window calls The grid.

The strums' list is a contract. What `seconds`, `strength` and `bass` mean is written in `guitar/Strums.h`; the beat finder was fitted to it. Whoever changes that has to measure the beats again.

## The two sets

GuitarSet is divided in `tests/guitar/GuitarSet.h`. **Adjusting** (146 rhythm takes, 145 solos; the standard): look, listen, tune. **Judging** (34 and 35; `--judging`, `--gate`): only totals, only when a round of work is done. Looking at single takes there makes its numbers worthless, and there is no third set. So no `--takes` or `--write` together with `--judging`.

Every GuitarSet take begins on beat 1 at 0 s, so a finder that hears nothing looks good. Use `--elsewhere`; `--gate` has it built in.

## Steps

1. Reproduce it. `build/julienne_quantize FOLDER take.wav` writes six files for each take to listen to: as played, 50 % and 100 % and the grid with a click, the last two again without. `--bpm N` gives the tempo, `--suggestion N` another count. For a take whose strums don't keep to the count it writes nothing and says "not understood".
2. Measure the adjusting set before and after.
3. **Decide what happens to finished songs.** Strums and counts are saved, so `guitar/Strums.cpp`, `guitar/Beats.cpp` and `guitar/Short.cpp` (its counting) reach only takes that are counted anew. Correction, joins, the grid, cleaning and the takes found in a recording are worked out again whenever a project opens. If their result changes, either the owner agrees that finished songs change, or you keep the old way: the next value in `Rules` (`guitar/Correction.h`), before `now`.
   - There now: `upTo031` and `upTo060`, chosen in `Session::order` by the marks `countedBefore` and `stretchedBefore` ([what each keeps and what ends it](saved-state.md#marks-for-an-old-sound)). Both stay.
   - To add one: a mark in `Moment`, saved and read, whose missing key means "old" for a finished take; a line in `order()`; cleared in `askAgain` and `sameAsLast`. Then read every comparison with `Rules::now`: what the newest old projects should keep doing as today must not fall to the older way.
   - A test like "a project from 0.6.0" in `tests/tahdistin/SessionTests.cpp`.
4. `ctest --test-dir build -R "guitar|tahdistin"`. The session tests compare a project with the code of today, so they do not notice that every project changed alike.
5. When the round is done: `build/julienne_guitar_tests guitarset --gate`. Gate 1 needs at least 28 of 34 right with a click and at most 2 wrong while sure; `guitar/README.md` has it at 33 and 0. The exit code is 0 either way: read the line.
6. New numbers with the date into [guitar/README.md](../../guitar/README.md).

## What must stay true

- `findBeats` says when it is unsure, and licks are never sure: nobody checks a wrong count that claims to be sure before pressing Quantize.
- 3/4 and 6/8 have the same strums: the other one is always offered.
- The song's tempo counts only if the take was recorded with it, is close to it by itself, or is a lick. One 17 % off once gave a wrong count that claimed to be sure (pull request 9).
- `findCorrection` answers every count that a person picks, except with `Rules::upTo031`.
- Every attack is the recording's own, from 3 ms before a strum to 24 ms after it. Nothing is stretched, except on The grid.
- `findEnds` keeps too much when in doubt, and says `unclear` when the noise is as loud as the playing.
- Cleaning moves no sample.

The bonus for a recording that begins right with a strum rests on five takes that the owner approved by ear. Do not drop it on numbers from GuitarSet: `--gate` never gives it.

## A complete answer or change also covers

- Finished songs: which ones change, and the owner's yes.
- Both goals, My usual feel and The grid; 0, 50 and 100 %; licks, whole takes, two attempts, many takes.
- Time: a half-hour recording is searched in about 20 s (pull request 24), and `tahdistin_workshop` allows 400 ms for a turn of Timing.
- Both products, if `engine/` changed ([shared code](../playbooks/shared-code.md)).
- Clips for the owner: numbers find defects, only ears approve.
