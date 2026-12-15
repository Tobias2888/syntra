# Session B status (UI, Instruments & Content)

## Done
- M0: content research. `content/manifest.json` (49 entries), `scripts/fetch_content.py` (`fetch`, `validate`, `hash`, `credits`), `docs/licenses/THIRD_PARTY.md` (generated), `tests/content/`.

## In progress
- PR #2 (`b/look-and-feel`): the main window. Docking with splitters, tabs and floating panels; toolbar; Assets/Project browser with drag and drop; channel rack; piano roll; playlist; mixer; German translation; New/Open/Save with an unsaved-changes prompt; `SYNTRA --screenshot <main|browser|channel_rack|piano_roll|playlist|mixer> <out.png>`.
- `Sampler` instrument (`builtin:sampler`) and a generated starter kit, written to the settings folder under `SYNTRA/Sounds/Starter kit`.
- Channel rack: patterns are one bar long by default, pulling the white line changes the length, and steps scroll sideways. Playlist, piano roll and rack follow the playhead (`FollowMode`, stored as `followMode` in the settings).
- Panels: double click toggles fullscreen, right click docks or undocks, and the three-dot menu also offers "always on top". Shift makes every value drag ten times finer.

## Next
- M1: SYNTRA Synth v1, generic processor editor, MCP UI tools on top of the `UiBridge` (already implemented by `MainComponent`).
- UI still missing: automation curve editing, real audio clips, routing and sends, panels on a second monitor, plugin manager.
- A content installer that unpacks downloaded packs into `SYNTRA/Sounds`.

## Known issues
- Differences from PLAN §9 found while verifying licenses and releases:
  - Cardinal: the panels contain non-commercial and no-derivatives artwork, so it is link-only.
  - Discord SFZ GM Bank: 131 of 149 `.sfz` files state no license, so it is not shipped.
  - AVL Drumkits is CC-BY-SA-3.0, not 4.0.
  - Airwindows Consolidated, Vitalium, ZynAddSubFX and x42 have no official binary we can pin. They are marked `source` and are not shipped until somebody builds them.
  - sfizz has no official Linux plugin binary, LSP is Linux only, Geonkick has no macOS build.
  - Spitfire LABS is now delivered through Splice INSTRUMENT.
- The bundled plugins are about 590 to 920 MB of downloads per OS, of which Surge XT is about 300 to 440 MB.
- Odin 2 and Monique are published under moving release tags. If upstream replaces a file, `fetch` fails with a 404 or a checksum mismatch.
- Not every upstream archive contains its license text, so the installer has to add it.
- Windows `.exe` installers were only checked for size and checksum, their contents were not inspected.
- The app opens with a demo project (`src/ui/DemoProject.cpp`) whose melodic channels use the test tone until the synth exists.
- A sound dropped on the playlist becomes a sampler channel plus a one-note pattern, because the engine has no audio clips yet.
- Undoing "replace instrument" between two sampler sounds updates the model but not the running sampler: the engine does not react to `processorState` changes.
