# The two windows

Read this before you change a control, a text, a color or a picture. `ui/Window.cpp` is Julienne's, 960 x 560. `tahdistin/Window.cpp` with `tahdistin/WindowPaint.cpp` is Tahdistin's, 1100 x 764, made smaller by `fitInto` in FL where the screen is small, and drawn at any size by `Scaled` in `standalone/TahdistinApp.cpp`.

## Rules

| | Julienne | Tahdistin |
| --- | --- | --- |
| Color | Orange (`carrot`) only for cuts, what is selected, Send to Piano roll. All others in `ui/Look.h` | One thing filled with blue (`next`): what to do next. Red: recording, too loud, wrong. All in `tahdistin/Case.h` |
| Type | IBM Plex Sans Condensed | National Park, 16 px or larger |
| Controls | Flat fields to drag or type in. No knobs, no pictures | Drawn by properties such as `next`, `tick`, `card`, listed above `CaseLook` |
| Explanations | The line at the bottom shows the help text under the mouse | The same, with its key; and a line above the paper says what happened and what is next |

US English in every text. A color never says something alone (Tahdistin). Both windows repaint only when something moves. The window tests measure the load at rest, Julienne's only on Linux, **where CI does not run them**: run them yourself.

**The window never waits.** Files, reversed slices, analysis and writing the app's take run on other threads.

## Steps

1. Find the control by its ID (`setComponentID`, or the ID given to `button` and `field`). Tests, and Tahdistin's picture tool, find controls by it: do not rename one without them.
2. Every control gets a help text. Julienne's test counts the different texts (21) and fails on one wider than 800 pixels.
3. A value the host can move: FL's own menu on right-click (`HostTools`), and the window follows what the host does.
4. Something only one form can do goes through `HostTools`; an empty function hides it.
5. **If anything moves, look for fixed places.** The FL tests click at coordinates, and only on Windows: `press`, `at` and `click` in `tests/FlHost.cpp`, `tests/TahdistinFlHost.cpp` and `tests/tahdistin/AppHost.cpp`. The window tests ask the controls where they are.
6. Tahdistin: tests do the user's tasks from start to end and count the clicks (`clicksOf` in `tests/tahdistin/WindowTests.cpp`). More clicks than allowed fail. Do not raise a limit without the owner.
7. Undo: a drag is one step (`hold` in Julienne, `begins` in Tahdistin's `Session::adjust`).
8. Never use `juce::FileChooser` on Windows: `ui/OpenDialog.h` exists because it blocked the window ([TRAPS](../TRAPS.md)).

## Look at it

```sh
xvfb-run build-all/julienne_screenshot out.png loop.wav 2 shapes 16
xvfb-run build-all/tahdistin_screenshot app 2 song=110 load=take.wav wait press=find wait shot=out.png
```

Julienne: picture, loop, scale, `shapes` or `all` for a window at work, number of slices (its own help calls that "slices to the beat", which is out of date). Tahdistin: `app` or `fl`, scale, then steps, listed at the top of `tools/TahdistinScreenshot.cpp`; it stops at a step that it cannot do. Both overwrite the picture. Not run for these notes: they need the full build.

`docs/window.png`, `docs/tahdistin-window.png`, `docs/tahdistin-app-window.png`, `docs/tahdistin-takes.png` and `docs/tahdistin-changes.png` are in the README. Use made-up or synthesized sounds in pictures, never somebody's recording. How the present pictures were made is not recorded for Julienne.

Fonts are in `assets/fonts/`, built in by `CMakeLists.txt`. Another one needs its license there and in `THIRD_PARTY_NOTICES.md`, and `installer/art/make_art.js` draws with them too.

Icons and Setup's pictures: `node make_art.js`, then `python3 make_icons.py`, in `installer/art/` (Playwright and Pillow). They draw **both** products and overwrite all of them.

## A complete answer or change also covers

- 100, 125, 150 and 200 % (Julienne's test does all four); small screens and the app at any size (Tahdistin).
- Plugin and app; empty, loading, at work, and with a problem to tell.
- Keys: `Window::key` in `tahdistin/Window.cpp`, the control's help text, and the guide's table. In FL only those pressed on the paper are ours. Julienne has none.
- Guide with its table and pictures, README table, pictures in `docs/`.
- The owner's eyes: looks were chosen by the owner (pull requests 1 and 22).
