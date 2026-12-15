# Session A status (Engine & Core)

## Done
- Step 0 + M0 (PR #1): build system (CMake, CPM, JUCE 9.0.7), CI on Linux/Windows/macOS + RTSan, contract code.
- M1 (PR a/m1-sequencer):
  - Sequencer: pattern mode (current pattern loops) and song mode (playlist pattern clips), sample-accurate, swing,
    loop region, note-offs at loop wrap, hanging-note protection when the project changes during playback.
  - Mixer: channels -> inserts -> routes -> master, volume/pan/mute/solo, cycle-safe routing order, meters per insert.
  - `.snt` files (zip with project.xml), autosave (`io::Autosaver`), `AppSettings` (audio device, MCP port/token, recent files).
  - Offline render (`io::renderToBuffer/renderToWavFile`) with peak/RMS/LUFS (ITU-R BS.1770-4) and `syntra-cli render`.
  - MCP server: Streamable HTTP on 127.0.0.1, token auth, both protocol eras (2026-07-28 stateless + 2025-xx initialize),
    37 tools (project, composition, transport, history, render), resources, AI log, safe path checks.
    `syntra-mcp` stdio bridge, `syntra-cli serve-mcp`, app wiring.
  - File preview (`previewFile`/`stopPreview`) for the browser.
  - 53 tests (Catch2 + Python end-to-end MCP test).

## In progress
- Waiting for CI on the M1 PR.

## Next
- M2: MIDI input + recording into patterns, MIDI file import/export, per-note pan/fine pitch, slides.
- Then M3: built-in effects + FX slots, sends/sidechain, plugin delay compensation, automation, tempo map.

## Notes for Session B
- Model additions: `Project::getCurrentPattern()/setCurrentPattern()` (selection, no undo), `getStateCopy()`.
- MCP contract (`src/mcp/ToolRegistry.h`): `Host` (implemented in `src/app/Main.cpp`, keep it when restructuring),
  `getAiLog()`, `getAiLogBroadcaster()`, `isAiActive()` for the AI activity panel; `UiBridge` + `registerTool` for UI tools.
- `src/instruments/Instruments.cpp`: put your `registerBuiltin` calls into `registerInstrumentBuiltins()`; the app and
  `syntra-cli` already call it, so the CLI renders projects that use your instruments.
- `.clang-format` now has `SpaceAfterCStyleCast: true` (issue #3).
- Settings live in `~/.config/SYNTRA/SYNTRA.settings`; `AppSettings::getProperties()` is free for UI preferences.

## Known issues
- `getSlotProcessor` and `startMidiLearn` are stubs until M3/M4. Sidechain routes are ignored until M3.
- The MCP end-to-end test runs on Linux only (headless message loop not verified on macOS/Windows).
- File preview decodes on the message thread (fine for samples; long files up to 60 s).
