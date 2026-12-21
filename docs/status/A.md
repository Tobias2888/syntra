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

## M3 part 1 (PR a/m3)
- Mixer effect slots (10 per insert, pre-fader, bypass, dry/wet), play head for all processors.
- 12 built-in effects in `src/fx/` (EQ with `responseDb()` for curves, filter, compressor/limiter with `getGainReductionDb()`,
  gate, tempo-synced delay, reverb with pre-delay, distortion, chorus, flanger, phaser, bitcrusher). All block-size independent, RTSan-clean.
- Sidechain routes (`ROUTE isSidechain`): feed the target insert's effects' sidechain bus (compressor/gate `sidechain` switch).
- Automation: playlist clips of kind `automation` drive volume/pan/master/tempo/any parameter every 32 samples (song mode).
- `ParamRef` (BuiltinProcessor.h): lock-free parameter reads; automation writes through it.
- MCP: get_params, set_param (undoable), add/remove/set_effect, set_insert, set_route, analyze_audio (octave bands), create_automation.

## M3 part 2 (PR a/m3b)
- Song renders follow tempo automation (length from the transport, not a constant tempo).
- Recording knob movements: while armed + playing in song mode, changes to channel/insert volume and pan, main volume,
  tempo and any processor parameter (UI or MCP, message thread) become automation points in a new clip per target and take.

## M4 part 1 (PR a/m4-hosting)
- VST3 + LV2 hosting (JUCE), `PluginManager::getInstance()` (process-wide, deleted at JUCE shutdown), processorType
  `plugin:<format>:<fileOrIdentifier>:<uid>`, out-of-process scanning via `syntra-scanner` (copied next to app/CLI),
  LV2 bundles remembered by URI, known-plugin list saved in settings, missing plugins keep their state.
- MCP: `list_processors` includes scanned plugins, `scan_plugins`.
- Fix: pattern renders stop exactly at the end (no retrigger of the first note in the last block).
- CI downloads Dragonfly Reverb on Linux for a real VST3/LV2 test.

## M4 part 2 (PR a/m4-clap)
- CLAP hosting (`src/hosting/ClapFormat.*`, own juce::AudioPluginFormat on the CLAP 1.2.11 SDK): discovery, instruments and
  effects, CLAP/MIDI note dialects, MIDI CC/pitch bend, parameters (automation via ParamRef), state, latency, transport.
  No plugin GUIs yet.
- RTSan: calls into hosted plugins are excluded (`SYNTRA_RTSAN_UNCHECKED_SCOPE`); SYNTRA's own code stays checked.
- Channel scratch buffers sized for plugins with more than 2 channels.

## M4 part 3 (PR a/m4-pdc)
- Plugin delay compensation (`src/engine/Pdc.*`): every path (channel → insert, audio clips, sends, sidechain inputs,
  dry signal of a slot with mix < 1) is delayed so all of them reach the master together. Recomputed when a plugin
  reports a new latency. Delay rings survive snapshot swaps when the delay stays the same.
- MCP `list_mixer`: `latencySamples` per slot.
- CI: docs-only PRs get the required check names (they could never merge before), PR #33.

## M4 part 4 (PR a/m4-audio-recording)
- Audio recording: with recording armed, every armed insert (not the master) records its device input (`inputDevice`:
  "" = 1-2, "3" mono, "3-4") while the song plays; on stop each take becomes an AUDIO_FILE + audio clip on a free track,
  routed to that insert, one undo step "Record audio". Takes are shifted by the device round-trip latency plus the plugin
  delay compensation. Files go to `Music/SYNTRA/Recordings` (`Engine::setRecordingFolder`). Armed inserts monitor the input.
- The audio thread copies the input into lock-free FIFOs; a background thread writes 24-bit WAV.
- The engine opens 2 inputs on the default device. MCP: `arm_insert`; `list_mixer` shows `armed`/`input`.

## M4 part 5 (PR a/m4-clap-gui)
- CLAP plugin GUIs: `hasEditor/createEditor` embed the plugin view (X11 via XEmbed, Win32 child HWND, Cocoa NSView).
  Plugin- and host-side resizing, display scale on Windows/Linux. Host extensions `gui`, `timer-support` and (Linux)
  `posix-fd-support`, which JUCE-based CLAP plugins need for their event loop. Only tested on Linux (Dragonfly CLAP).

## M5 part 1 (PR a/m5-export)
- `src/io/Export.*`: export to WAV (16 dithered/24/32 float), FLAC (16/24), OGG (quality 0-10) via JUCE, MP3 and M4A (AAC)
  via ffmpeg (`$SYNTRA_FFMPEG`, next to the program, or PATH), normalize to a peak level, stems (one file per insert that
  channels or audio clips feed, everything else muted; stems add up to the mix).
- `syntra-cli render` picks the format from the extension (`--bitrate`, `--quality`, `--normalize`, `--no-dither`,
  `--stems`); MCP `render` has `format`, `bits`, `normalize`, `stems`.

## M5 part 2 (PR a/m5-musicxml)
- `src/io/MusicXml.*`: MusicXML 4.0 partwise export (one part per channel, chords, ties across barlines and chord
  changes, rests, key/clef from the NOTELIST, tempo, time signature, quantized to 1/32; triplets per beat: eighth/16th triplets with 3:2 and brackets, checked in MuseScore) and import
  (.musicxml/.xml/.mxl; divisions, backup/forward/voices, chords, ties, unpitched percussion, tempo, key/clef into the
  NOTELIST; grace notes skipped with a warning). CLI `export-musicxml`/`import-musicxml`, MCP `export_musicxml`/`import_musicxml`.

## M5 part 3 (PR a/m5-flp-import)
- `src/io/Flp.*`: FL Studio .flp import (best effort, event layout from PyFLP's research): tempo, time signature, title,
  channels (name, sampler sample, insert, volume, pan; plugins become the default instrument), patterns with notes
  (velocity, pan, release, fine pitch, slides; PPQ converted), first arrangement's playlist (pattern + audio clips, track
  names, disabled tracks muted), mixer insert names/volumes/pans. Samples with FL placeholders/Windows paths are found by
  file name next to the .flp. An import log lists what was skipped. Checked against PyFLP's FL 20.8.4 test project
  (not committed); CI tests use synthetic FLP data.
- `io::loadProject` imports .flp files (so the app's Open and MCP `open_project` work); `saveProject` refuses .flp.
  CLI `import-flp`.

## M6 part 1 (PR a/m6-packaging)
- `.github/workflows/release.yml` (tags `v*`, or manual for artifacts): AppImage + tar.gz + Arch PKGBUILD (Linux),
  Inno Setup installer + zip (Windows), unsigned DMG with Gatekeeper README (macOS), SHA256SUMS. See `docs/RELEASING.md`.
  Not run locally (it downloads linuxdeploy); first real check is a manual run of the workflow after merging.

## M6 part 2 (PR a/m6-flp-export)
- EXPERIMENTAL `io::exportFlp` (CLI `export-flp`): FL 20.8-stamped project with tempo, time signature, title, channels
  as FL Sampler channels (sample of SYNTRA samplers, volume, pan, insert), patterns with notes (velocity, pan, release,
  fine pitch, slides; PPQ 96), pattern clips. Round-trips through our importer and is read completely by PyFLP 2.2.1
  (channels, notes, 500 tracks, playlist clips; PyFLP re-saves it byte for byte). Never opened in FL Studio (no licence).

## Time signature changes (PR a/time-signatures)
- `TimeSignatureMap` (contract #72): song-mode metronome accents and the plugin play head (signature, last bar start)
  follow changes; MIDI export writes them and import reads later time signature events; MusicXML export writes
  `<time>` in the bar where it changes (checked in MuseScore), import reads them; MCP `set_time_signature` has `bar`
  (from 1) and `remove`. Pattern mode keeps using the project's own signature.

## Collect & save (PR a/collect-samples)
- `io::saveProject (..., SaveOptions{collectSamples = true}, &report)` copies every sample (AUDIO_FILE paths and file
  paths in built-in processors' EXTRA state) into `samples/` inside the .snt; the open project keeps its paths.
  `loadProject` unpacks them to `getCollectedSamplesFolder (file)` and looks for missing samples next to the project and
  in its `samples` folder. MCP `save_project collectSamples`, CLI `collect`.

## Surge XT tests (PR a/clap-state-flush)
- `tests/hosting/SurgeTests.cpp`: Surge XT as VST3 and CLAP plays a note and keeps a changed parameter through save/load;
  Linux CI downloads the Surge plugins (URL and checksum from the manifest, cached).
- Fix found by it: CLAP parameter changes reached the plugin only with the next audio block, so a state saved while
  nothing played missed them; `getStateInformation` now calls `params.flush()` when the plugin is idle.

## Golden renders (PR a/golden-renders)
- `demo/a-production.snt` (PLAN M3 check: sidechain-ducked bass, filter sweep automation, 124 -> 140 BPM) and
  `demo/a-arrangement.snt` (patterns, swing, note expression, 3/4 section, mixer) use only Session A's processors.
  `tests/engine/GoldenTests.cpp` renders them and compares with `demo/golden-a.json` (duration, peak, RMS, LUFS,
  octave bands within tolerances); RTSan CI renders them too. Regenerate: `syntra-tests "[.generate-demos]"`,
  update fingerprints: `SYNTRA_UPDATE_GOLDEN=1 syntra-tests "[golden]"`.

## MCP notifications (PR #78)
- Legacy sessions can `resources/subscribe` to `syntra://project`; `GET /mcp` with the session opens an SSE stream that
  gets `notifications/resources/updated` when the project changes (at most twice a second, UI_STATE ignored, also on a
  new/opened project). `syntra-mcp` follows the stream and writes notifications to stdout. GET needs the token now.

## GitHub workflows removed (PR a/remove-workflows)
- `ci.yml` and `release.yml` are gone at the user's request; CI notes above are history. Build and test locally before
  merging (CLAUDE.md), build release packages by hand (`docs/RELEASING.md`).

## .deb and Arch package (branch a/deb-arch-packages)
- `scripts/package_linux.sh` also makes `syntra_<v>_amd64.deb` (dpkg-deb) and `syntra-bin-<v>-1-x86_64.pkg.tar.zst`
  (hand-built: `.PKGINFO`, `.MTREE` only if bsdtar exists, same files and dependencies as the PKGBUILD). Every release
  must contain both (`docs/RELEASING.md`).

## Audio clips, presets and part renders for AI and the command line (PR a/mcp-audio-clips-and-presets)
- MCP: `place_audio_clip` (path must be allowed or already used in the song), `set_clip` (volume, fades, offset, speed, pitch,
  stretch mode, insert), `set_track` (name, mute), `list_presets`, `load_preset`; `list_playlist` names audio files and
  automations and shows every sound setting of a clip. `render` takes `startBeat`/`endBeat`.
- Clips placed below the last playlist track add the missing tracks; before, they played but the playlist could not show them.
- `PresetInstrument` moved to `src/engine/PresetInstrument.h`, so that core code can use it without linking the instruments.
- `syntra-cli render --from <beat> --to <beat>`.
- Windows: `syntra-cli`, `syntra-mcp` and `syntra-scanner` read their arguments as Unicode (`src/cli/CommandLine.h`). Before, files
  with umlauts could not be opened, and plugins in such folders could not be scanned. `--json` has normal line ends.
- Windows: opening the audio devices no longer asks the driver for every number of channels (`cmake/patches/`, applied to JUCE
  after its download). With the "THX Spatial Audio" driver that took 15 to 25 s at every start. An existing Windows build
  folder has to be made anew once, because JUCE moves to another cache folder.
- `tests/cli/test_cli.py` (`cli_end_to_end`) runs the real `syntra-cli` on every system.
- `mcp_end_to_end` now also runs on Windows.

## Next
- Everything PLAN §7 lists for Session A is implemented. Open: issue #3 (bundling third-party plugins and other content
  into the installers, with licence files), FLP export never opened in FL Studio (no licence available; checked with
  PyFLP), automation inside a single pattern (not in the plan).
- First release: `v0.1.0`, see `docs/RELEASING.md`. The macOS package is Intel only (no Apple Silicon build yet).

## Notes for Session B
- `Project::getSelectedChannel/setSelectedChannel` (no undo): set it when the user selects a channel; MIDI keyboards play it.
- `Project::setRecordQuantize(ticks)`, `setRecordReplaceMode(bool)`; `EngineFacade::setRecordArmed/setMetronome` work now.
- Instruments: see the MIDI convention comment in `BuiltinProcessor.h` (issue #9).
- `setStateInformation` can be called on the message thread while audio runs (undo of a sound change): load samples off the
  audio thread and swap atomically.

## Transposing instruments (PR a/transposing-instruments)
- `io/TransposingInstruments.h`: which General MIDI sounds are written at another pitch (trumpet/clarinet/soprano sax
  in B flat, horn/English horn in F, alto sax in E flat, tenor/baritone sax plus an octave, guitars/basses an octave
  lower, piccolo/celesta/xylophone/glockenspiel higher), `findGmProgram (channel)`, key signature shift.
  `readExtraState` (BuiltinProcessor.h) reads a stored built-in state without the processor.
- MusicXML import reads `<transpose>`: notes and key at sounding pitch. `exportMusicXml` (CLI/MCP) writes written
  pitches, written key, `<transpose>` and `<midi-program>`. The app's MusicXML/PDF export (notation, B) is in a for-B issue.

## Audible playhead (PR a/heard-playhead)
- `TransportState::tick` from the engine is now the position you hear: while playing it lags the sequencer by the plugin
  delay compensation (`HeardPosition` in `src/engine/HeardPosition.h` remembers the last positions, including loops and
  tempo changes). Without latency nothing changes. Engine-internal code (recording) still uses the sequencer position.
- Reviewed B's `io/AppLog`, `CrashCapture`, `CrashReports`, `Sessions` (B status asked for it): fine. Nits for later:
  the signal stack (`sigaltstack`) is set only for the thread that starts the capture, so a stack overflow on another
  thread dies without a report; `stopCrashCapture` sets `SIG_DFL` instead of the previous handlers; on Windows,
  `hidePersonalParts` compares paths case-sensitively.

## Sheet music with transposing instruments (PR a/notation-transposing, issue #96, in B's folders at the user's request)
- `src/notation`: each `ScorePart` has its own key signature (`fifths`) and `transposition`; transposing parts hold
  written notes, get "in B♭" etc. in their name, and the MusicXML gets `<transpose>`. The PDF (Verovio, drawn from the
  same MusicXML) prints parts as their players read them. `SheetOptions::isConcertPitch` and a "Concert pitch" switch
  in the export view (`ExportChoices::isConcertPitch`, German text in `resources/i18n/de.txt`) give a conductor's score.

## Faster tests (PR a/parallel-tests)
- `ctest --preset <name>` runs tests on all cores (`CTEST_PARALLEL_LEVEL` empty in the test presets, CMake >= 3.29;
  older CMake runs them one by one). Full debug suite: 260 s -> 15 s.
- `SoundFont::readPresetData` reads only the records that are in the file: a damaged list size (up to 4 GB) made it
  read a billion made-up records (seconds, gigabytes of memory). That made "Damaged sound libraries never crash" take 2 min.

## Crash reports go to Crashdesk (PR a/crashdesk)
- `server/crash-reports` is gone: its successor is [Crashdesk](https://github.com/Tobias2888/crashdesk), a server of its
  own for several apps (accounts with required 2FA, web UI, logs, alerts). SYNTRA's sending is unchanged; only the
  address differs: `SYNTRA_CRASH_REPORT_URL=https://<server>/v1/apps/<app key>/crash`. Builds for the old server reach
  it with `LEGACY_CRASH_APP=syntra`; old reports: `crashdesk import-reports`. `docs/RELEASING.md` explains it.
- `tests/io/test_crash_reports.py` uses a small receiver of its own; the `crash-report-server` test is gone.
- The release workflow takes `SYNTRA_CRASH_REPORT_URL` as a variable or a secret, and stops if it is not shaped like
  `https://<server>/v1/apps/<app key>/crash` (PR a/crash-url-secret).

## Known issues
- Recording works in pattern mode; in song mode notes go into the current pattern at the position modulo its length.
- `startMidiLearn` comes with M4.
