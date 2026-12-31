# Finding the beat in recorded guitars

*Current, except for the tables called "first version", which are history. What the text calls the extreme setting is The grid in the window. Which file to change, and what a change does to finished songs: [hearing-and-correcting](../docs/tahdistin/hearing-and-correcting.md).*

This is the quantizer for guitars that were recorded without a click. Tahdistin uses it. It finds the strums, the beats and the bars, corrects the timing and the loudness of the strums, and a test program says how well.

## The parts

| File | What it does |
| --- | --- |
| `Strums.h` | **The shared list.** One `Strum` has its time in seconds, its strength and its bass. `findStrums` makes the list from a recording |
| `Beats.h` | `findBeats` turns the list into readings of the take, the likeliest first: the beats, the length and start of the bar, and whether it is sure |
| `Correction.h` | `findCorrection` finds the places that the player keeps coming back to, and says for every strum where it belongs and how much louder or softer it should be |
| `Corrected.h` | `Splicer` listens to the recording once. Its `plan` says for any timing and loudness from 0 to 100% which part of the recording plays when, and `render` makes the sound of a plan |
| `Takes.h` | `findTakes` splits a long recording into takes, says which ones are whole, and which one is played best |
| `Semitones.h` | How loud each of the twelve notes is over time. For chord changes, and to compare takes |
| `../tools/Quantize.cpp` | `julienne_quantize`, writes a take as played, at 50% and at 100%, with the same click under all three, at 100% with the extreme setting, and both of the last without it |
| `../tests/guitar/` | The test program, `julienne_guitar_tests` |

Strums and beats have only the list in common, so they can be worked on at the same time. `--true-strums` gives the beat finder a perfect list. What the three numbers mean exactly is written in `Strums.h`; whoever changes that has to tell the other side.

`findBeats` also gets the recording itself, for what the list doesn't say, such as chord changes.

## Measure

```
cmake -S . -B build -DJULIENNE_PLUGIN=OFF
cmake --build build --config Release
build/julienne_guitar_tests                                 checks the measuring itself
build/julienne_guitar_tests made-up                         3/4, 6/8 and 4/4, made from scratch
build/julienne_guitar_tests guitarset --tempo --takes       real guitarists, a line for every take
build/julienne_guitar_tests guitarset --gate                good enough to go on?
build/julienne_guitar_tests guitarset --tempo --correct     how close the corrected strums come to the player's pattern
build/julienne_guitar_tests rehearsals --takes              long recordings with eight takes each: are they found, and the best one?
build/julienne_guitar_tests guitarset --rehearsals          the same with real guitarists
build/julienne_guitar_tests guitarset --tempo --sound       how clean the corrected takes sound: clicks, strokes that come twice, dips
```

`tests/guitar/GuitarTests.cpp` lists all options.

For the real guitarists, unpack `annotation.zip` and `audio_mono-mic.zip` of [GuitarSet](https://zenodo.org/records/3371780) (Xi et al., 2018, CC BY 4.0, 700 MB) into one folder outside of this repository. Recordings are never committed.

## Two sets

- **Adjusting** (the standard): 146 rhythm takes and 145 solos. Look at them, listen to them, tune on them.
- **Judging** (`--judging`, `--gate`): 34 rhythm takes and 35 solos, listed in `tests/guitar/GuitarSet.h`. Use only their totals, and only when a round of work is done.

No take is in both. But the same six guitarists play the same songs in both, so a new player in a new song can still be harder.

The made-up takes are split in the same way, with other strumming patterns and tempos in each set.

## Where the first version stands

34 rhythm takes of the judging set, measured on 2026-12-27 (`--table`):

| | Beats right | Half a beat off | Half or double tempo | Wrong | Tight |
| --- | --- | --- | --- | --- | --- |
| As recorded | 13 | 5 | 5 | 11 | 21 |
| As recorded, song tempo given | 17 | 6 | 0 | 11 | 23 |
| Loosened, tempo drifting 3% | 12 | 5 | 3 | 14 | 16 |
| Loosened, song tempo given | 15 | 5 | 0 | 14 | 16 |

- **Beats right:** more than 80% of the beats agree within 70 ms (F-measure).
- **Tight:** the middle strum is within 12 ms of its place once every strum is pulled to the nearest sixteenth or triplet. A take can be tight with the count in the wrong place, so this is not a measure of the beat.
- **Loosened** depends on random numbers, and a little on the stretcher that moves the strums: the prototype of 2026-12-26 had 17 tight in the third row. With three other seeds 13 were right each time, and 17 to 19 were tight.

What else it says about the first version:

| | Judging | Adjusting |
| --- | --- | --- |
| `--gate`: right at once or with one of three suggestions | 24 of 34, 28 needed | 123 of 146 |
| `--gate`: wrong without saying that it is unsure | 10, at most 2 allowed | 23 |
| Strums found within 50 ms, 90% wanted | 78% | 76% |
| Found strums where there is none | 624 for 3,524 real ones | 2,870 for 15,203 |
| Split strums, none wanted | 6 | 34 |
| Beats right with the true strums, song tempo given | 20 of 34, instead of 17 | 96 of 146, the same as without |

The adjusting column of the gate is the same measurement on that set: `--adjusting --tempo --elsewhere`.

## The strums now

`findStrums` was rewritten on 2026-12-27. It looks for new notes instead of sudden noise: how much is new in each quarter tone compared with 30 ms before, and how much of that is still there a moment later. Then it looks for the sample on which the first string begins. It was tuned on the rhythm takes of the adjusting set only.

| | First version | Now |
| --- | --- | --- |
| Judging, rhythm: found within 50 ms | 78% | 93% (3,279 of 3,524) |
| Judging, rhythm: split | 6 | 1 |
| Judging, rhythm: where there is none | 624 | 675 |
| Judging, solos: found within 50 ms | not measured | 96% (2,994 of 3,105) |
| Adjusting, rhythm: found within 50 ms | 76% | 92% |
| Adjusting, rhythm: split | 34 | 3 |
| Adjusting, rhythm: where there is none | 2,870 | 2,976 |
| Beats right, judging, as recorded / tempo given | 13 / 17 | 17 / 19 |
| `--gate`: right at once or with one of three suggestions | 24 | 25 |

- **"Where there is none" is too strict.** GuitarSet lists notes, not muted strokes. In the adjusting set 1,181 of the 2,976 extra strums are where no listed note sounds, and another 1,045 where a string is just being stopped. Many of these are probably real movements of the hand, but nobody has checked them by ear.
- **The true times are about 8 ms late** compared with the sound in most GuitarSet takes. In the made-up takes, whose times are exact, 99 of 100 strums are found within 2 ms.
- **`clearEnough` in `Strums.cpp` decides how many soft strums are found.** Higher means fewer false ones and more missed ones.

## The beats now

`findBeats` was rewritten on 2026-12-27 and passes Gate 1. Judging set, 34 rhythm takes, with the strums above:

| | First version | Now |
| --- | --- | --- |
| `--gate`: right at once or with one of three suggestions, 28 needed | 24 | 33 |
| `--gate`: right at once | not listed | 28 |
| `--gate`: wrong without saying that it is unsure, at most 2 allowed | 10 | 0 |
| `--gate`: length and start of the bar right | 3 | 24 |
| As recorded, no tempo given | 13 | 25 |
| As recorded, song tempo given | 17 | 29 |
| Loosened, tempo drifting 3% | 12 | 21 |
| Loosened, song tempo given | 15 | 27 |
| Solos (35), no tempo given | 9 | 14 |

In `--gate` it is sure about 23 takes, and all 23 are right at once. With other starting points (`--seed 1` to `3`) 28 or 29 are right at once and 33 with a click; one take that it was sure about needed the click. In the adjusting set 134 of 146 are right at once and 144 with a click; it is sure about 121, and 116 of these are right.

How it works:

1. **Tempo.** A row of evenly spaced beats is laid through the strums. It may follow a drift, but not wander far from the middle tempo of the take.
2. **Count.** Any place within a beat could be the one that counts, so all twelfths of a beat and all beats of the bar are tried. What speaks for each is in the table `places` in `Beats.cpp`. Chord changes say the most, then bass and strength. The 28 numbers were fitted to the rhythm takes of the adjusting set. Numbers fitted without a song still find the beat in 131 of 146 takes, so they don't just know the songs.
   A recording that begins right with a strum was trimmed to it, and people trim to a beat more often than between two. So that strum gets a small bonus. Of five real takes, two were half a beat off without it, and three have the same count either way. The owner approved all five counts by ear. It rests on these five only.
3. **Bar.** The bar is as long as the distance after which strums and chords repeat: 3, 4 or 5 beats, or 6/8.
4. **Sure.** Only when the best count has more than 80% of the likelihood of all of them. Without a given tempo, that tempo also has to be clearly the best.

What it can't do yet:

- **Solos.** With the tempo given, 85 of 145 are right at once in the adjusting set, and 10 that no click repairs claim to be sure. It is made for rhythm guitar.
- **Loosely played takes.** In the loosened adjusting takes, tempo given, 111 of 146 are right at once, and 11 that no click repairs claim to be sure.
- **6/8 without its middle eighths** sounds like swing, and is taken for 4/4. In the made-up judging takes the bar is right in 3 of 6 in 6/8, and in all 6 in 3/4.
- **5/4** is tried, but no recording in 5/4 has tested it.

## The correction now

The goal is the player's own pattern, not a strict grid. `findCorrection` works in these steps:

1. **Places.** It divides the beat into the fewest places that explain the strums, and learns how late the player usually is at each of them.
2. **Tempo.** It follows the player slowly, over about three beats to either side. Whatever is faster than that is a strum out of time. The corrected take has a steady tempo, and one within 0.5% of a whole number becomes that number.
3. **Unclear strums.** A strum has no place when it is more than 50 ms from the nearest one, when it is probably a scratch next to a real strum, or when two strums claim the same place equally. It then moves along with its neighbours.
4. **Loudness.** A strum is compared with the others at the same place of the bar. This is only done when these usually differ by less than 2 dB, because otherwise nothing tells a mistake from an accent. Up to 1 dB stays, and more than 7 dB is taken for another kind of stroke.

Song tempo given, takes whose beat is right. The numbers are how far the true strums are from the player's pattern, in the middle and for 90% of them. The pattern is taken from the true times and not from what the correction believes.

| | Takes | As played | Corrected | Goal |
| --- | --- | --- | --- | --- |
| Judging, as recorded | 30 | 10 / 29 ms | 7 / 27 ms | 10 / 30 ms |
| Judging, loosened | 26 | 38 / 79 ms | 9 / 46 ms | 10 / 30 ms |
| Adjusting, as recorded | 133 | 11 / 32 ms | 7 / 29 ms | 10 / 30 ms |
| Adjusting, loosened | 115 | 38 / 83 ms | 8 / 45 ms | 10 / 30 ms |

- **As recorded says little.** Those takes were played to a click and nearly reach the goal before anything is done. In 5 of the 30 the middle strum gets more than 1 ms worse.
- **Loosened, one strum in ten is still 45 ms or more off.** Every strum is thrown off by about 20 ms there, on top of the player's own unevenness. Perfect strums don't change that (5 / 44 ms), and neither does claiming nearly every strum for a place (9 / 39 ms), which goes against leaving unclear notes alone.
- **Loudness** was tested by making one strum in five 3 to 6 dB louder or softer. In the 4 judging takes that repeat enough, these strums go from 4.6 to 1.7 dB off, and 90% of the others change by less than 2.4 dB. The other 26 takes are not leveled at all.

## The sound now

Up to 100% nothing is stretched, only the extreme setting does that. The result is the recording itself, which jumps back a little where a gap has to become longer and ahead where it has to become shorter. `Splicer` looks for the places where a jump is heard the least:

- **In the ringing**, where it matches itself. Every distance is tried, with crossfades from 10 to 60 ms, and short ones between unlike sounds count as bad, because they sound like a stroke of their own.
- **Right before the next strum**, whose attack hides the jump. The louder the attack, the more it hides.
- **Never across a stroke if there is another way.** A soft stroke, or the noise of a pick, would come twice or go missing.
- **From 3 ms before a strum to 24 ms after it nothing is joined**, so every attack is the recording's own, sample by sample.
- **Crossfades** keep lows and highs equally loud, each on its own, also where the two sides don't match.
- **Without enough room** in a very short gap, the strum stays closer to where it was played. A strum within 1 ms of its place counts as there.

`--sound` measures this. All takes at 100%, song tempo given:

| Judging, 34 takes | As recorded | Loosened |
| --- | --- | --- |
| Strums / joins | 3,955 / 4,688 | 3,887 / 4,711 |
| Clicks in the recordings / in the results | 182 / 174 | 320 / 305 |
| Clicks that the recording doesn't have at that place | 0 | 2 |
| Strums whose attack was changed | 0 | 0 |
| Strokes that come twice, or that nobody played | 73 | 70 |
| Strums more than 5 ms from their place, for lack of room | 14 | 26 |
| Joins that dip or swell by more than 3 dB | 78 | 140 |

On another round of loosened judging takes, the first version and this one side by side: 15 new clicks became 1, 104 strokes that come twice became 82, and 246 joins with a dip became 90.

These numbers find defects, but they don't say how it sounds. Listening costs about 30 ms of computing for a second of recording, a new plan about 10 ms for a whole short take.

## The extreme setting

For when the player's own pattern isn't tight enough. The same analysis has a second goal for every strum, `grid` and `gridGain` in `Correction.h`, so it can be switched on without a new one:

- **Every strum goes exactly onto the grid**, also the ones that usually come late on purpose, and those without a clear place. Those go to the nearest sixteenth or triplet, but a place that this player uses all the time attracts more: an eighth that came 60 ms early among nothing but eighths is still an eighth. Without that it became a lone sixteenth, a short note and then a long one, which is what the owner heard in one take. On made-up lists of loosely played eighths this puts about a third fewer strums in the wrong place. Only what is much softer than a strum right next to it, or would land on another one, stays with its neighbour.
- **Every strum gets as loud as its place usually is**, by at most 9 dB. With fewer than four strums at a place, the whole take decides. What is more than 12 dB softer is a muted string and stays one.
- **A stretcher that knows where it has to arrive fills the time between the strums** (`Bridge.cpp`). It is a phase vocoder with a short window for the highs and a long one for the lows, split at 500 Hz. It works out how far off each partial would be at the next strum, and turns it there little by little. So the sound meets the recording in phase, and nothing has to be faded over. The attacks are still the recording's own, sample by sample, and a gap that keeps its length isn't touched at all.
- **No strum is raised beyond full scale** (0.98), or beyond the recording's own peak if that is higher. That goes for both settings.

Up to 0.6.0 Julienne's stretcher did this, with a 7 ms fade before each strum. In a riff that rings on, the lows jumped there. Projects from then still use it (`Rules::upTo060`).

Measured on 2026-12-31 with a script that isn't in the repository: how much the loudness of 24 bands (300 Hz to 8 kHz) and 13 bands (60 to 600 Hz) differs from the recording at the same moment of the music, in dB, for the middle gap between two strums at 100%. Each version with its own grid:

| | Highs before | now | Lows before | now |
| --- | --- | --- | --- | --- |
| The owner's distorted breakdown riff | 2.63 | 1.40 | 2.65 | 1.28 |
| Six of the owner's other takes, middle | 2.44 | 1.16 | 1.81 | 0.85 |
| Four GuitarSet takes, middle | 1.98 | 1.05 | 1.44 | 0.72 |

**Loose sixteenths** were often taken for sixths of a beat, since of so many places some always fit. Now sixteenths and triplets are both tried to the end, and sixths need far better reasons. And a strum whose place is taken goes to the next free one within 100 ms. On made-up lists of sixteenth patterns with every strum off by 16 to 35 ms, 4 to 23% landed in a wrong place before and 0 to 4% now. Real sextuplets that loose got worse, from 31 to 47% wrong at 25 ms. GuitarSet's numbers for `--correct` stay the same within 0.4 ms, and Gate 1 as well.

## Short licks

In less than five seconds, or with fewer than eight strums or beats, there is nothing to follow and no habit to learn. `Short.cpp` lays even sixteenths or triplets over the strums instead, and the strict grid is the goal. Nothing it finds is ever sure.

Tried on 326 pieces of 2, 3 and 4 seconds, cut from six recordings of known tempo and eight made-up takes: a given tempo always works, the right tempo is the first guess in about two thirds, and among the five or so suggestions in 323. For 2 seconds the finder above found nothing at all, and for 3 seconds it had the tempo among its suggestions in a quarter.

## The takes in a long recording

A pause ends a take: at least 1.8 s, and at least 2.5 times what lies between slow strums. If the parts have nothing in common in their length, other pauses are tried. A take is whole when it is about as long as most of the others. Up to eight whole takes are counted one by one and vote for the tempo and the bar.

The best take is a whole one with the fewest points lost: 2 for every millisecond that a strum is usually off from where its neighbors want it, measured against the player's own pattern, and up to 60 for every 100% that its notes differ more from the other takes than usual. The second one is there because a wrong chord can be right on the beat.

Measured on 2026-12-31, eight takes in each recording, the first and the last one cut off, others broken off, 2 to 6 s between them, every strum off by 5 to 30 ms:

| | Takes found | The best one chosen | Tempo right |
| --- | --- | --- | --- |
| 18 made-up recordings, one take in each with a wrong chord | 144 of 144 | 18, the one with the wrong chord never | 15 |
| The same, judging set | 144 of 144 | 16, the one with the wrong chord twice | 16 |
| 24 GuitarSet takes, each repeated and loosened (`--rehearsals`) | 192 of 192 | 21 | 20 |
| Made-up, 1 to 3 s between takes (`--pause 1`) | 124 of 144 | 18 | 15 |

- The repeated GuitarSet takes have exactly the same notes, which no guitarist manages. **Nobody has tried a real rehearsal yet.**
- With pauses under 1.8 s neighbors can become one take that is called too long. A shorter pause can be asked for.
- Most of the wrong tempos are half or double.

## 3/4 or 6/8, and 4/4 with triplets

They have the same strums, so only the accents tell them apart. Without a given tempo `findBeats` compares them, says that it is unsure when neither is clearly stronger, and always offers the other one. In 72 made-up takes of the adjusting set (0 to 36 ms loose, starting anywhere) the first suggestion is right 53 times, one of the others in all 72. Before it was 50 and 64. GuitarSet, which has only 4/4: 123 of 146 as before, and sure but wrong 8 times instead of 10. Gate 1 is unchanged.

A waltz that is pushed ahead of the beat is still taken for a shuffle in 4, and said to be sure.

## Good to know

- **Every GuitarSet take starts on the first beat of a bar, exactly at 0 seconds.** Whoever counts bars from there is right without listening. So `--elsewhere` starts each take from another strum, after a short silence, and `--gate` always does that. The first version, which does count from there, has 13 of 34 bars right without it and 3 with it.
- **`--table` doesn't start elsewhere**, so its takes begin on a beat and get the bonus for trimmed recordings. The counts in its four rhythm rows are the same without it. In `--gate` the bonus is never given.
- **They were played to a click.** Only `--loose` has a tempo that changes, and it is made on purpose, so it says little about really loose playing.
- **Two judging takes are played at 187 and 200 BPM**, and the first version tried no tempo above 185. Now 215 is the limit when no tempo is given.
- **All of them are in 4/4.** Bars of three beats and 6/8 come only from the made-up takes. Given the tempo, the first version finds the beats in all 36 of these, but the bar is right in none of the 24 in 3/4 and 6/8, because it assumes four beats. They are there to test the bar, not the beat.
- **Half a beat off counts as one click**, as do half and double tempo, when they are among the first three suggestions. With the song's tempo given, those three are other places for the count; double and half the tempo come after them and don't count for the gate.
