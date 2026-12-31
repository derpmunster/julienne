# Julienne: VST3, standalone app, macOS

**Planned, not begun** (owner, 2026-12-31). Say "planned" in every text and promise no date. Read this when the owner asks for one of them. There is no recipe that was tried; this is what the code offers and what has to be settled first.

## What is ready

- `engine/` is plain C++ and tested on macOS in CI. `Instrument` is meant to sit under every format's wrapper; without a host that keeps voices, call `noteOn` with `hostEnds` false.
- `app/Session.h` has no trace of FL Studio: `save` and `restore` give and take plain bytes.
- `ui/Window.h` gets what only some hosts can do through `HostTools`. An empty function hides Send to Piano roll and Auto.
- `ui/OpenDialog.h` uses JUCE's file chooser outside Windows. On Windows that one blocked the window ([TRAPS](../TRAPS.md)), so ours is used.
- Tahdistin's app shows how a program of its own, its latest work and its installer page were made: `standalone/`, and `WithApp` in `installer/windows/common.iss`.

## What is missing

- JUCE's plugin modules are not linked, and there is no `juce_add_plugin`. MIDI, tempo and transport from a host, audio output for an app: all to be written.
- For macOS: an installer, a guide section, and any test of window and session there. CI builds the engine only.
- Dragging the groove into a host that has no Piano roll to write to: not designed.

## Settle before the first release, since they can never change after

1. Manufacturer and plugin codes, bundle ID, VST3 ID, the installer's ID on macOS. Ask the owner, then write them into the rules of [Julienne](README.md#rules).
2. Parameter IDs. Hosts other than FL store automation by them. Keep the order of the FL list, and give each parameter that comes later a higher version hint, or the Audio Unit's order shifts.
3. Whether a project can move from the FL version to VST3: the state is the same, FL only puts 4 bytes of size before it.

## A complete answer or change also covers

- `LICENSE.txt` already names VST3 and a standalone app; the file is the owner's.
- README, website and guide say "planned" until the release, and then all three change together.
- CI: build, tests and "no runtime needed" for each format; the dev release and its text.
- The [release playbook](../playbooks/release.md), and the version.
