# Session A status (Engine & Core)

## Done
- M0 (#1 in archive), M1 (PR #1): build, CI, contract, sequencer, mixer, .snt files, render + LUFS, MCP server (37 tools), file preview.
- CI: faster builds (#6), Intel macOS runners, no ccache on macOS + 45 min timeouts (#13, fixes #11).
- M2 (PR #8):
  - Note expression, MPE style: member channels 2..16 with CC10 pan + pitch bend (range 48), slides as pitch-bend glides,
    release velocity on note-off (convention documented in `src/engine/BuiltinProcessor.h`, issue #9 for B).
  - MIDI keyboards: all inputs enabled by default, play the selected channel (`Project::setSelectedChannel`).
  - Recording into the current pattern: quantize, overdub/replace, notes held across the loop end, one undo step per take.
  - Metronome. MIDI file import/export (`io/MidiFile`), `syntra-cli export-midi/import-midi`.
  - MCP: `select_channel`, `set_recording`, `set_metronome`, `import_midi`, `export_midi`; note expression in `add_notes`.
  - Fixes from B's issues: notes survive mixer changes + gain ramps (#12), clips loop their pattern (#10),
    processorState restored on undo (#7).
  - 68 tests (also under RTSan).

## Next (M3)
- Built-in effects (EQ, filter, compressor, limiter, gate, delay, reverb, distortion, chorus, flanger, phaser, bitcrusher)
  in mixer slots, sends + sidechain, plugin delay compensation, automation clips, tempo map / time-signature changes.

## Notes for Session B
- `Project::getSelectedChannel/setSelectedChannel` (no undo): set it when the user selects a channel; MIDI keyboards play it.
- `Project::setRecordQuantize(ticks)`, `setRecordReplaceMode(bool)`; `EngineFacade::setRecordArmed/setMetronome` work now.
- Instruments: see the MIDI convention comment in `BuiltinProcessor.h` (issue #9).
- `setStateInformation` can be called on the message thread while audio runs (undo of a sound change): load samples off the
  audio thread and swap atomically.

## Known issues
- Recording works in pattern mode; in song mode notes go into the current pattern at the position modulo its length.
- `getSlotProcessor`, `startMidiLearn` and sidechain routes come with M3/M4.
