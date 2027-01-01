# Status

What is out, what is open and what waits for the owner, for both products. As of 2027-01-01.

## Where things stand

- **Work goes on in `main`,** by pull requests that are squash-merged. All branches called `claude/project-thread-*` up to pull request 27 are merged, though Git counts them as ahead.
- **Versions in the code:** `grep VERSION CMakeLists.txt`, the lines `project (Julienne ...)` and `TAHDISTIN_VERSION`.
- **Neither product was ever tagged or released on GitHub.** The only release is `dev`, made anew by each push to `main` ([release](playbooks/release.md)).
- **On the website:** Julienne 0.0.10 and Tahdistin 0.1.1, the plugin alone. From pull request 11 and the README; the site was not checked.
- **Tahdistin since then, as dev builds only:** 0.1.2 Trim ends; 0.2.0 the app; 0.3.0 nothing happens by itself; 0.3.1 licks; 0.4.0 four big buttons, phone recordings; 0.5.0 Find takes; 0.6.0 marks for changes, Save As; 0.6.1 smoother and more even grid.
- **Julienne:** no work on it since 27 December, except the fix for clicks at soft hits (`27c9654`, 28 December), which is newer than the build first called 0.0.10.

## Waits for the owner

| | Question | Recommendation | Blocks |
| --- | --- | --- | --- |
| Q1 | Julienne: are the two findings of 26 December solved, the window that froze on the first load, and 128 to 98 BPM not sounding as good as hoped? `0537e1e` of that day addresses both, and `fl_plugin` tests the first load on Windows. Which build the owner had tried is unknown | Take the freeze as fixed, the sound as open until the owner has heard the present build | Whether the stretcher needs work |
| Q2 | Julienne: the next number | 0.0.11, since `main` sounds different from the first 0.0.10 | The next build for the website |
| Q3 | Tahdistin: does 0.6.1 go out before it was tried by hand? The owner used 0.5.0 and 0.6.0 on 31 December, and approved 0.6.1's grid on a clip of one riff (D41) | After the first three under [Not tried](#not-tried-by-a-person) | Its first public version with the app |
| Q4 | Tahdistin: do cleaning, My usual feel and the amounts of the four purposes sound right? Measured, not heard; only The grid was approved (D41) | Keep the amounts until then | Whether they may be tuned |
| Q5 | How does a build get from `dev` to the website, and who does it? | The owner tells it once, and it goes into the release playbook | The last step of a release |

For the owner alone: `LICENSE.txt` names a VST3 and a standalone app of Julienne, which are planned, and does not name Tahdistin's app.

## Not tried by a person

Or not reported. Tahdistin: real FL Studio, a guitar through a real sound card, a phone's recording, a rehearsal, the Save As dialog. Julienne: tempo guess, Send to Piano roll, moving cuts, Reverse, fades.

## Known faults

Kept with each product: [Julienne](julienne/README.md#known-faults-not-fixed), [Tahdistin](tahdistin/README.md#known-faults-and-limits-not-fixed). The worst lose very large loops (Julienne) or very long takes (Tahdistin's plugin) without a word.

## To do with the next version

- Julienne's guide: the three promises that are not always so ([release](playbooks/release.md#the-guides)), or better, mend the faults behind them.
- Tahdistin's guide: say that finished projects keep their old sound, and how to get the new one.
- README, Tahdistin: once a version with the app is on the website, take out the sentence about the Setup that has only the plugin.
