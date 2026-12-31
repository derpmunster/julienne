# Status

What is out, what is open and what waits for the owner, for both products. As of 2026-12-31.

## Where things stand

- **Work goes on in `main`,** by pull requests that are squash-merged. All branches called `claude/project-thread-*` up to pull request 24 are merged and hold nothing new, though GitHub counts them as ahead.
- **Versions in the code:** `grep VERSION CMakeLists.txt`, the lines `project (Julienne ...)` and `TAHDISTIN_VERSION`.
- **Neither product was ever tagged or released on GitHub.** The only release is `dev`, made anew by each push to `main` ([release](playbooks/release.md)).
- **On the website:** Julienne 0.0.10 and Tahdistin 0.1.1, the plugin alone. From pull request 11 and the README; the site could not be reached to check.
- **So Tahdistin's app, its four big buttons, Find takes and the marks for changes (0.2.0 to 0.6.1) exist only as dev builds.**
- **Julienne:** no work on it since 27 December, except the fix for clicks at soft hits (`27c9654`, 28 December), which is newer than the build first called 0.0.10. VST3, standalone and macOS are planned and not begun.

## Waits for the owner

| | Question | Recommendation | Blocks |
| --- | --- | --- | --- |
| Q1 | Julienne: are the two findings of 26 December solved, the window that froze on the first load, and 128 to 98 BPM not sounding as good as hoped? `0537e1e` of that day addresses both, and `fl_plugin` tests the first load on Windows. Nothing says which build the owner had tried | Take the freeze as fixed, the sound as open until the owner has heard the present build | Whether the stretcher needs work |
| Q2 | Julienne: the next number | 0.0.11, since `main` sounds different from the first 0.0.10 | The next build for the website |
| Q3 | Tahdistin: does 0.6.1 go out before or after the owner has tried it? The owner used 0.5.0 on 31 December and asked for the marks and for Save As. Nobody has reported a try in real FL Studio, with a guitar through a sound card, or with a phone's recording | After: those three first | Its first public version with the app |
| Q4 | Tahdistin: do cleaning, moved strums and the amounts of the four purposes sound right? They were measured, not heard | Keep the amounts until then | Whether they may be tuned |
| Q6 | Tahdistin: does The grid sound right with its new stretcher? Measured, not heard | Wait for the owner's ears | Whether 0.6.1 can go to the website |
| Q5 | How does a build get from `dev` to the website, and who does it? | The owner tells it once, and it goes into the release playbook | The last step of a release |

Not reported by the owner so far, for Julienne: tempo guess, Send to Piano roll, moving cuts, Reverse, fades.

For the owner alone: `LICENSE.txt` names a VST3 and a standalone app of Julienne, which are planned, and does not name Tahdistin's app.

## Known faults

Kept with each product: [Julienne](julienne/README.md#known-faults-not-fixed), [Tahdistin](tahdistin/README.md#known-faults-and-limits-not-fixed). The worst ones lose something without a word: very large loops in Julienne, very long takes in Tahdistin's plugin.

## To do with the next version

- Julienne's guide: the three promises that are not always so ([release](playbooks/release.md#the-guides)), or better, mend the faults behind them.
- README, Tahdistin: once a version with the app is on the website, take out the sentence about the Setup that has only the plugin.
