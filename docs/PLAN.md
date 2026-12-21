# SYNTRA — Implementation Plan (for two parallel Claude sessions)

> Copy this file to `docs/PLAN.md` in the repo. It is the single source of truth for both sessions.
> Session **A** = "Engine & Core", Session **B** = "UI, Instruments & Content".
> They run **at the same time on two Linux laptops**, sharing one GitHub repo.

---

## 1. Context

Tobias wants his own **FL Studio–style DAW** named **SYNTRA**. Project files use the **`.snt`** extension. He wants a DAW he actually uses to make music. He will not write code: the Claude sessions own all implementation, build, test and merge work.

Requirements gathered:

| Topic | Decision |
|---|---|
| Stack | **C++20 + JUCE 9** (AGPLv3; pinned 9.0.7), CMake + Ninja, CPM.cmake for dependencies |
| License | SYNTRA is **AGPLv3**, open source |
| Platforms | Linux (primary dev, both laptops), Windows, macOS (no automatic builds) |
| Workflow | **FL-style**: channel rack + patterns → patterns/audio/automation clips placed freely in a playlist; mixer inserts separate from channels |
| Editors | Step sequencer, **piano roll**, **sheet music** (full editor + PDF/MusicXML export). Each pattern uses one of the two; it can be converted, but not switched freely |
| Features in "v1 full" | Piano roll, automation clips, audio clips + recording, MIDI controllers + MIDI learn, browser panel, tempo/time-signature changes, full mixer routing (sends, sidechain), performance helpers (arp, chords, note repeat, swing) |
| Built-in instruments | Sampler, subtractive synth, multi-sample instrument (SFZ + SF2), drum synth, plus **all standard instruments** (piano, guitar, violin, strings, brass, drums…) using free sample libraries |
| Built-in effects | EQ, filter, compressor, limiter, gate (sidechain), delay, reverb, distortion, chorus, flanger, phaser, bitcrusher |
| Plugin hosting | **VST3, LV2** (via JUCE), **CLAP** (own host wrapper: JUCE cannot host CLAP) |
| Third-party content | **Bundle only redistributable** open-source plugins and samples. Add an in-app **downloader** for freeware from the official sources. |
| File I/O | Audio export WAV/FLAC/OGG/MP3/**M4A** + stems, MIDI import/export, MusicXML import/export, **.flp import** (best effort), **.flp export** (experimental, see §11) |
| UI | FL-inspired **dark theme** with our own graphics (not copied from FL), detachable panels, **English + German** |
| AI access | **Built-in MCP server**: AI clients (Claude Code, Claude Desktop…) can inspect and edit the **running** app live: project, notes, mixer, transport, renders, screenshots |
| Name / files | **SYNTRA**, project files **`.snt`**, C++ namespace `syntra` |
| Performance | Low latency live play: target ≤ 10 ms round trip at 128 samples/48 kHz on Linux (PipeWire/JACK) |
| Git | GitHub repo; sessions are **fully autonomous**: they branch, push, open PRs and squash-merge when the local build and tests pass (no CI) |

---

## 2. Architecture overview

```
┌──────────────────────────── Message thread (UI) ───────────────────────────┐
│  UI (B)  ──edits──▶  Project model (juce::ValueTree + UndoManager)  (A)    │
│    │                         │  listeners                                  │
│    │ EngineFacade (A)        ▼                                             │
│    └──────────────▶  ProjectCompiler (A): model → immutable RenderSnapshot │
└──────────────────────────────┬─────────────────────────────────────────────┘
                               │ lock-free pointer handoff (+ garbage queue)
┌──────────────────────────────▼──────── Audio thread ───────────────────────┐
│ Transport → Sequencer (patterns/playlist/automation → sample-accurate      │
│ events) → Channel processors (instruments, juce::AudioProcessor)            │
│ → Mixer graph (inserts, 10 FX slots each, sends, sidechain, PDC) → Master  │
└─────────────────────────────────────────────────────────────────────────────┘
```

Core rules:
1. **The model is the contract.** The UI edits only the `ValueTree` project model, through typed wrappers. The engine observes the model and compiles snapshots. The UI almost never calls the engine directly (only for transport, preview, meters and editor access via `EngineFacade`).
2. **Everything that makes or processes sound is a `juce::AudioProcessor`**: built-in instruments, effects, MIDI FX and hosted plugins (including our CLAP wrapper). Built-in processors register with the `ProcessorRegistry`.
3. **Real-time safety.** The audio thread does not allocate, lock, do I/O or log. Mark `processBlock` paths `[[clang::nonblocking]]` and run a **RealtimeSanitizer** (`-fsanitize=realtime`, clang ≥ 20) build locally (`rtsan` preset).
4. **AI is a third client of the model.** The embedded MCP server (§5.4) edits the same `ValueTree` through the same typed wrappers and `UndoManager` as the UI. Everything an AI does is visible live in the UI and can be undone.
5. **Headless first.** `syntra-cli render project.snt out.wav` must work without a UI. All engine features are verified through it.

Time base: `int64 ticks`, **PPQ = 960**. Parameter values in the model are **normalized 0..1** (as in JUCE's `RangedAudioParameter`).

---

## 3. Repository layout and ownership

```
syntra/
├─ CMakeLists.txt, CMakePresets.json        A
├─ cmake/ (CPM.cmake, Dependencies.cmake)   A
├─ CLAUDE.md                                A creates; both may append to their own section
├─ docs/
│  ├─ PLAN.md (this file)                   shared, change only via a `contract` PR
│  ├─ CONTRACT.md                           shared (see §5)
│  ├─ status/A.md, status/B.md              each session owns its own file
│  └─ licenses/THIRD_PARTY.md               B
├─ src/
│  ├─ model/        A  (shared contract: Ids.h, typed wrappers, serialization, migrations)
│  ├─ engine/       A  (EngineFacade, transport, sequencer, compiler, mixer graph, automation, recording)
│  ├─ hosting/      A  (plugin scanning, VST3/LV2 via JUCE, CLAP host, plugin state)
│  ├─ fx/           A  (built-in effects)
│  ├─ io/           A  (project file, audio export, MIDI, MusicXML, FLP)
│  ├─ cli/          A  (syntra-cli)
│  ├─ mcp/          A  (embedded MCP server, tool registry, syntra-mcp stdio bridge); UI tools registered by B via UiBridge
│  ├─ instruments/  B  (sampler, synth, multisampler, drum synth, MIDI FX: arp/chord/repeat)
│  ├─ ui/           B  (all editors, LookAndFeel, windows, browser, dialogs)
│  ├─ notation/     B  (sheet mode, Verovio bridge, PDF export)
│  ├─ content/      B  (content manager, downloader, manifest handling)
│  └─ app/          B  (main.cpp, Application, MainWindow; calls A's createEngine())
├─ resources/ (themes, i18n/de.txt, icons, fonts)  B
├─ content/manifest.json                    B  (third-party plugins/samples: URL, license, sha256)
├─ scripts/ (fetch_content.py, package_*.sh)       B content scripts, A packaging scripts
├─ tests/<module>/                          owned by the module owner
└─ demo/ (demo projects for tests and screenshots)  both, one file per owner
```

**Ownership rule:** only edit the other session's directories for trivial compile fixes, such as a renamed symbol after a contract change. Say so in the PR body.

---

## 4. Collaboration protocol (two laptops, one GitHub repo)

1. **Step 0 (Session A, first ~30 min):** `gh repo create syntra --private --source . --push` (it can be made public later; it is AGPL). Push `docs/PLAN.md`, `CLAUDE.md` and the empty layout immediately so B can `gh repo clone` it. Create labels `for-A`, `for-B`, `contract`, `blocked`.
2. **Branches:** `a/<topic>` and `b/<topic>`, short-lived (≤ 1 day of work). Before every task: `git fetch && git rebase origin/main`.
3. **Merging:** open a PR with `gh pr create`, then `gh pr merge --squash --delete-branch` once the local build and tests pass (there is no CI). Never push directly to `main` after Step 0. Never force-push `main`.
4. **Contract changes** (`src/model/**`, `src/engine/EngineFacade.h`, `src/engine/ProcessorRegistry.h`, `docs/CONTRACT.md`): use a small dedicated PR labelled `contract`. Make **additive** changes where possible. If a change breaks callers, the PR author fixes all call sites in both owners' code in the same PR. B may open contract PRs for model fields it needs (such as UI state), but A reviews the schema by commenting on the PR.
5. **Asking the other session:** open a GitHub issue labelled `for-A` / `for-B` (with `blocked` if waiting). **At the start of every task, each session runs** `gh issue list --label for-<me>` and handles those issues first.
6. **Status:** after each merged PR, update your own `docs/status/<X>.md` (done / in progress / next / known issues). Read the other file at the start of each task.
7. **Never block on each other:** B develops against `FakeEngine` (implements `EngineFacade`, provided by A in M0). A tests with `TestToneInstrument` until B's instruments land.
8. **Definition of Done (every PR):** builds locally, `ctest` passes, new code has tests (DSP: null and golden tests; model: round-trip; UI: screenshot smoke test), no RTSan violations, no new compiler warnings (`-Wall -Wextra`, `/W4`), clang-format applied, and the status file is updated.

---

## 5. Interface contract (A codifies in M0, both obey)

### 5.1 Project model: `src/model/` (ValueTree schema, identifiers in `Ids.h`)
```
PROJECT {schemaVersion, name, bpm, timeSigNum, timeSigDen, ppq=960, swing, masterVolume}
├─ CHANNELS → CHANNEL {id(uuid), name, color, processorType, mixerInsert, volume, pan, pitch,
│                     mute, solo, processorState(base64), midiFx(list of MIDI_FX {type,state})}
├─ PATTERNS → PATTERN {id, name, color, lengthTicks}
│              └─ NOTELIST {channelId, keySig, clef}  → NOTE {start, length, key, velocity, pan,
│                                                          finePitch, release, slide, color}
├─ PLAYLIST {numTracks} ├─ TRACK {index, name, color, height, mute}
│                       └─ CLIP {id, kind: pattern|audio|automation, track, start, length,
│                               offset, refId, muted, (audio:) gainDb, pitchSemis, stretchMode}
├─ AUDIO_FILES → AUDIO_FILE {id, path(relative to project), originalBpm}
├─ AUTOMATIONS → AUTOMATION {id, target, name} → POINT {tick, value, tension, shape}
│     target grammar: "channel:<id>/param:<paramId>" | "channel:<id>/volume|pan|pitch"
│                     "insert:<n>/volume|pan" | "insert:<n>/slot:<k>/param:<paramId>"
│                     "tempo" | "master/volume"
├─ TEMPO_MAP → TEMPO_EVENT {tick, bpm}       TIME_SIGS → TIME_SIG {bar, num, den}
├─ MIXER → INSERT {index, name, color, volume, pan, stereoSep, mute, solo, armed, inputDevice}
│           ├─ SLOT {index, processorType, processorState, bypass, mix}
│           └─ ROUTE {targetInsert, level, isSidechain}      (insert 0 = master; default route → master)
├─ CONTROLLER_MAPPINGS → MAPPING {deviceName, midiChannel, cc, target, min, max}
└─ UI_STATE  (owned by B, schema free: window layout, zoom, scroll, selected pattern…)
```
- Typed wrappers (`syntra::Channel`, `syntra::Pattern`, `syntra::Note`, `syntra::Clip`…) take the project's `juce::UndoManager*` in every setter. The UI calls `undo.beginNewTransaction("…")` per user gesture.
- `processorType` grammar: `builtin:<typeId>` or `plugin:<format>:<fileOrIdentifier>:<uid>`.
- Step-sequencer steps are ordinary NOTEs whose length is one step. There is no separate data, so the step view and piano roll always agree.
- Sheet music and piano roll use the same **NOTELIST**. The property `editor` (`piano_roll`, `sheet`) of a pattern chooses the editor. In sheet patterns every note lies on the sheet grid (`src/model/SheetGrid.h`: 32nd notes and triplets) and has a `voice`, and optionally a `staff` and `accidental`; `keySig`/`clef` belong to the note list. There is no separate score data.
- `schemaVersion` + `src/model/Migrations.cpp`: every schema change bumps the version and adds a migration.

### 5.2 `src/engine/EngineFacade.h`
```cpp
namespace syntra {
enum class PlayMode { Pattern, Song };
struct TransportState { bool playing, recording; int64_t tick; double bpm; PlayMode mode;
                        int64_t loopStart, loopEnd; };
struct MeterReading { float peakL, peakR, rmsL, rmsR; };
class EngineFacade {
public:
  virtual ~EngineFacade() = default;
  virtual void play() = 0;  virtual void stop() = 0;  virtual void togglePlay() = 0;
  virtual void setPlayMode(PlayMode) = 0;  virtual void setPositionTicks(int64_t) = 0;
  virtual void setLoop(int64_t start, int64_t end) = 0;
  virtual void setRecordArmed(bool) = 0;  virtual void setMetronome(bool) = 0;
  virtual TransportState getTransportState() const = 0;          // lock-free read
  virtual void previewNote(const juce::String& channelId, int key, float vel, bool on) = 0;
  virtual void previewFile(const juce::File&) = 0;  virtual void stopPreview() = 0;
  virtual MeterReading getInsertMeter(int insert) const = 0;
  virtual float getCpuLoad() const = 0;
  virtual juce::AudioProcessor* getChannelProcessor(const juce::String& channelId) = 0;
  virtual juce::AudioProcessor* getSlotProcessor(int insert, int slot) = 0;
  virtual juce::AudioDeviceManager& getDeviceManager() = 0;
  virtual class PluginManager& getPluginManager() = 0;            // scan list, known plugins
  virtual void startMidiLearn(const juce::String& target) = 0;
};
std::unique_ptr<EngineFacade> createEngine(juce::ValueTree project, juce::UndoManager&);
std::unique_ptr<EngineFacade> createFakeEngine(juce::ValueTree project);  // for UI dev/tests
}
```

### 5.3 `src/engine/ProcessorRegistry.h`
```cpp
namespace syntra {
enum class ProcessorKind { Instrument, Effect, MidiFx };
struct BuiltinInfo { juce::String typeId, displayName, category; ProcessorKind kind;
                     std::function<std::unique_ptr<juce::AudioProcessor>()> create; };
void registerBuiltin(BuiltinInfo);                       // call from module init functions
const std::vector<BuiltinInfo>& getBuiltins();
std::unique_ptr<juce::AudioProcessor> createBuiltin(const juce::String& typeId);
}
```
Rules for built-in processors (both A's effects and B's instruments):
- Subclass `syntra::BuiltinProcessor` (in `src/engine/`, provided by A in M0). It wraps `juce::AudioProcessorValueTreeState`.
- **Parameter IDs are permanent strings** because automation and saved projects refer to them. Never rename them; add new ones only.
- State is saved through `getStateInformation` (APVTS XML plus extra data such as sample paths).
- Provide `createEditor()` for a custom UI, or return `nullptr` to get B's generic knob editor.
- `processBlock` is RT-safe. Sample loading happens on a background thread with an atomic swap.
- Must handle any block size 1..4096 and sample rates 44.1–192 kHz.

### 5.4 MCP server: `src/mcp/` (A owns the server; B registers UI tools)
**Transport**
- The running app hosts an MCP server using **Streamable HTTP** at `http://127.0.0.1:47800/mcp` (port set in Preferences). It binds **only to localhost** and requires a bearer token that is generated on first run and shown in *Settings → General → MCP* with a copy button. A switch there turns the server on or off; it is off by default.
- **`syntra-mcp`** is a small stdio bridge executable for clients that only speak stdio. It forwards JSON-RPC between stdio and the running app, reading the port and token from the app's settings file. If no app is running it can start `syntra --background` (a hidden window) or return a clear error.
- Client setup is shown in the app and in the README, for example `claude mcp add syntra -- syntra-mcp` or `claude mcp add --transport http syntra http://127.0.0.1:47800/mcp --header "Authorization: Bearer <token>"`.
- Protocol: JSON-RPC 2.0, MCP `initialize`, `tools/list`, `tools/call`, `resources/list`, `resources/read`, plus `notifications/resources/updated` sent when the project changes. Implement it with cpp-httplib (HTTP server on its own thread) and nlohmann/json.

**Threading and safety**
- The HTTP thread never touches the model. Each tool call is posted to the message thread (`MessageManager::callAsync` plus a future with a 10 s timeout). The audio thread is never involved.
- Each mutating call is **one undo transaction** named `"AI: <tool>"`. The UI shows a small "AI is editing" indicator and a log panel listing recent AI actions.
- Input is validated against JSON schemas. Out-of-range values are clamped, and unknown IDs return MCP errors with helpful messages. File paths are limited to the project folder, the user's sample folders and the export folder.

**Tool registry API**
```cpp
namespace syntra::mcp {
struct Tool { juce::String name, description; juce::var inputSchema;
              std::function<ToolResult(const juce::var& args)> run; bool mutating; };
void registerTool(Tool);                       // A registers core tools; B registers UI tools
struct UiBridge { virtual juce::Image screenshot(const juce::String& panel) = 0;
                  virtual void showPanel(const juce::String& panel) = 0;
                  virtual void selectPattern(const juce::String& id) = 0; virtual ~UiBridge() = default; };
void setUiBridge(UiBridge*);                   // set by B in app/ at startup
}
```

**Tools (v1)**
| Group | Tools |
|---|---|
| Project | `get_project_summary`, `get_pattern`, `list_channels`, `list_patterns`, `list_playlist`, `list_mixer`, `list_processors` (built-ins and scanned plugins), `new_project`, `open_project`, `save_project` |
| Composition | `create_pattern`, `add_channel`, `set_channel`, `add_notes` (batch: start/length in beats or ticks, key as MIDI number or name like "C#4"), `remove_notes`, `transpose_notes`, `quantize`, `set_steps` (step-sequencer string such as `"x---x---x---x---"`), `place_clip`, `place_audio_clip`, `set_clip`, `move_clip`, `delete_clip`, `set_track` |
| Sound | `set_param` (any target in §5.1 grammar), `get_params`, `list_presets`, `load_preset`, `add_effect`, `remove_effect`, `set_route`, `create_automation`, `set_tempo`, `set_time_signature` |
| Transport | `play`, `stop`, `set_position`, `set_loop`, `get_transport_state`, `preview_note` |
| Listen | `render` (range → file in the export folder, returns path, duration, peak, RMS, LUFS), `analyze_audio` (file or mixer insert → loudness, spectrum in octave bands, clipping, silence), so the AI can "hear" the result |
| UI (B) | `screenshot` (panel → PNG image content), `show_panel`, `select_pattern` |
| History | `undo`, `redo`, `get_ai_log` |

**Resources:** `syntra://project` (current project XML), `syntra://schema` (the §5.1 schema with descriptions), `syntra://processors/<typeId>` (parameter list with IDs, ranges and units).

---

## 6. Dependencies (fetched with CPM, versions pinned in `cmake/Dependencies.cmake`)

| Library | Use | License |
|---|---|---|
| JUCE 9.0.7 | framework, VST3/LV2 hosting, audio I/O, UI | AGPLv3 |
| CLAP SDK + clap-helpers (free-audio) | CLAP hosting | MIT |
| ASIO SDK (Windows) | low-latency Windows I/O | GPLv3 since Oct 2025 (dual-licensed) |
| sfizz | SFZ playback in the multisampler | BSD-2 |
| TinySoundFont | SF2 playback in the multisampler | MIT |
| Signalsmith Stretch | time-stretch/pitch of audio clips | MIT |
| r8brain-free-src | high-quality resampling (sampler, import) | MIT |
| Verovio | music engraving (MusicXML/MEI → SVG) for sheet mode | LGPLv3 |
| Catch2 v3 | tests | BSL-1.0 |
| cpp-httplib | local HTTP server for MCP | MIT |
| nlohmann/json | JSON-RPC / MCP messages | MIT |
| ffmpeg (external binary, system or bundled) | MP3 + M4A/AAC encoding | LGPL build |

Arch packages for dev (both laptops): `base-devel cmake ninja clang lld ccache git github-cli alsa-lib jack2 (or pipewire-jack) freetype2 libx11 libxrandr libxinerama libxcursor libxcomposite mesa curl ffmpeg python`.

---

## 7. Milestones (A and B work in parallel within each milestone)

Each milestone ends with an **integration check**. Whichever session finishes its part last runs the demo scenario from the real app and records the result in its status file.

### M0: Bootstrap (A first; B starts content research right after Step 0)
**A**
- Step 0 repo setup (§4). Root CMake with targets `syntra` (GUI app), `syntra-core` (static lib: model, engine, hosting, fx, io), `syntra-ui` (static lib, B), `syntra-cli`, `syntra-tests`.
- CI: removed again on 2026-12-17; build and test locally. `release.yml` is back (2026-12-19) for the packages only, started by hand, no tests.
- `.clang-format`, `CLAUDE.md` (build commands, ownership, protocol summary, RT rules).
- Contract code: `src/model` (Ids, wrappers, XML round-trip, migrations skeleton), `EngineFacade.h`, `FakeEngine`, `ProcessorRegistry`, `BuiltinProcessor`, `TestToneInstrument`.
- Minimal app: a window opens and the default audio device plays a test tone on a key press. `syntra-cli --version`.

**B** (no C++ build needed until A's M0 is merged)
- Research and **verify licenses** for every candidate in §9. Write `content/manifest.json` (name, kind, version, official URL, license SPDX ID, redistributable yes/no, platforms, sha256, size) and `docs/licenses/THIRD_PARTY.md`.
- `scripts/fetch_content.py`: downloads and checks entries marked redistributable into `content/cache/` (gitignored). **Never commit samples or plugin binaries to git.**
- When M0 lands: LookAndFeel skeleton (dark palette, fonts), i18n setup with `TRANS()` and `resources/i18n/de.txt`.

**Check:** fresh clone on laptop B → `cmake --preset release && cmake --build --preset release` works; the app beeps.

### M1: First beat
**A:** audio device manager plus settings persistence; transport (play/stop/loop, tempo, swing); `ProjectCompiler` → `RenderSnapshot` with lock-free handoff and a garbage queue for old snapshots; sequencer in **pattern mode** (sample-accurate MIDI to channel processors); basic mixer (master plus inserts, volume/pan, peak/RMS meters, channel→insert routing); project save/load (`.snt` = zip with `project.xml` and an optional `samples/` folder); autosave; `syntra-cli render`. **MCP server v1** (§5.4): HTTP transport, token, the `syntra-mcp` stdio bridge, and the Project, Composition, Transport, History and `render` tools. Also `syntra-cli serve-mcp` (headless app with a null audio device) for CI tests. From M1 on, both sessions may use the live MCP server to verify their own work.
**B:** main window shell (top toolbar: transport, tempo, pattern selector, song/pattern switch, CPU meter, master volume; menu bar; panel dock with detachable windows); **Channel Rack + step sequencer** (add/rename/color channels, steps, per-channel volume/pan/mixer target); **Sampler** instrument (one-shot/loop, pitch, ADSR, start/end, reverse, time-stretch off); **SYNTRA Synth v1** (2 oscillators + sub, noise, LP/HP/BP filter, 2 ADSRs, LFO, unison, glide); generic processor editor (knobs from parameters); audio settings dialog; `UiBridge` implementation plus the MCP `screenshot`/`show_panel`/`select_pattern` tools.
**Check:** build a kick/snare/hat pattern in the UI, hear it, save it as `.snt`, reopen it. `syntra-cli render` gives the same WAV as an offline export. With the app open, run `claude mcp add syntra -- syntra-mcp`; a Claude session adds a hi-hat pattern through MCP, the pattern appears live in the channel rack, and Ctrl+Z removes it.

### M2: Composition
**A:** playlist engine (pattern clips on any track, song mode, loop region, clip offset/length, mute); note features (slides, per-note pan/fine pitch, release velocity); undo integration tests; **MIDI input** (play the selected channel, record into a pattern with quantize options, overdub/replace); MIDI file import/export (`io/`).
**B:** **Piano roll** (draw/paint/slice/select, velocity and other note properties lane, snap grid, ghost notes from other channels, scale highlighting, chord stamps, quantize, slide notes, zoom, keyboard preview); **Playlist UI** (tracks, clip drawing, pattern picker, resize, split, colors, markers); **Mixer UI** (strips, faders, pan, meters, 10 FX slots, routing buttons); **Drum synth** (kick/snare/hat/clap/tom models); **Multisampler** (sfizz SFZ + TinySoundFont SF2, preset picker for GM program numbers); *Settings → General → MCP* section (on/off, port, token copy, client setup snippets) and the **AI activity panel** (live log of MCP actions, "AI is editing" indicator, per-entry undo).
**Check:** demo song with 4 patterns arranged in the playlist, a piano part played with a MIDI keyboard and recorded, edited in the piano roll, and exported as MIDI.

### M3: Production
**A:** **built-in effects** in `fx/`: parametric EQ (8 bands), resonant filter, compressor (sidechain input), limiter, gate, stereo delay (tempo sync), algorithmic reverb, distortion/saturation, chorus, flanger, phaser, bitcrusher. Mixer routing: any insert to any insert, send levels, sidechain routes, cycle detection, topological order compiled off-thread, **plugin delay compensation**. **Automation engine**: automation clips evaluated per sub-block (32 samples) with smoothing, recording of knob movements, **tempo automation and time-signature changes** (tempo map ↔ ticks/samples conversion everywhere). MCP: Sound tools (`set_param`, `get_params`, `add_effect`, `set_route`, `create_automation`, tempo/time-sig), `analyze_audio`, and the `syntra://processors/*` resources.
**B:** automation clip UI (curve editor with point/tension/shapes) and "right-click any knob → Create automation clip / Link to controller"; custom editors for EQ (curve display), compressor (gain-reduction meter), reverb and delay; generic editors for the rest; routing UI in the mixer; **browser panel** (samples, presets, plugins, projects, recent files; drag & drop into channel rack and playlist; preview playback through `previewFile`).
**Check:** a sidechain-compressed bass, automated filter sweep, tempo change mid-song; `syntra-cli render` of the demo matches the golden RMS/hash within tolerance.

### M4: Audio, plugins, controllers
**A:** `PluginManager`: VST3 + LV2 through JUCE formats, **CLAP via an own `ClapPluginFormat` / `ClapPluginInstance`** wrapping clap-helpers (params, note ports, audio ports, state, GUI embedding on X11/Win32/Cocoa, latency, thread checks). Plugins are scanned **out of process** (a `syntra-scanner` child executable) so a crashing plugin can't take down the app. Plugin state is saved in projects; missing plugins become placeholders and keep their state. **Audio clips**: disk streaming with read-ahead, Signalsmith Stretch for tempo sync/pitch, fades. **Audio recording** into insert-armed tracks (writes WAV into the project folder and creates clips). **MIDI learn / controller mappings**.
**B:** plugin manager UI (scan folders, enable/disable, favorites); plugin editor windows (floating, always on top option); audio clip UI (waveform cache, stretch/pitch controls, fades, slicing); recording UI (arm, input select, count-in, metronome); **performance helpers** as MIDI FX processors (arpeggiator, chord generator, note repeat, per-channel swing/groove templates); **bundled open-source plugins** in the installer layout; **freeware downloader** UI (§9).
**Check:** load Surge XT (VST3 and CLAP) and Dragonfly Reverb (LV2) in one project, save and reload with identical state; record a vocal take; map a MIDI knob to a filter cutoff.

### M5: Notation and export
**A:** export: WAV/FLAC/OGG (JUCE), MP3 and **M4A/AAC** by piping to `ffmpeg` (system binary on Linux, bundled LGPL build on Windows/macOS), bit depth, sample rate, dither, normalize, tail length, **stems per insert**, render range; **MusicXML** import/export (quantization of ticks → note values, tuplets, ties, key/time signatures); **.flp import** (format documented by the PyFLP project: channels, samples, patterns, notes, playlist, tempo, mixer volumes; unknown parts are reported in an import log).
**B:** **Sheet music** (`notation/`, `SheetEditor`): the note editor of sheet patterns, in place of the piano roll. It is chosen when a pattern is created; converting a pattern rewrites its notes. It renders the NOTELIST through Verovio (MusicXML generated from the model → vector shapes with the ids of the notes). Editing: click on the staff to place a note (duration palette, accidentals, rests, ties, dots), drag to change pitch/time, delete; the clef and key signature come from the NOTELIST. Edits write to the model, then the view re-renders (debounced). **PDF export** (Verovio pages → 300-dpi raster PDF via a small built-in PDF writer; Print = export a PDF and open the system viewer). Export dialog UI for all formats.
**B:** **Sound editor** (`SoundEditor`): a window for one sound (clip, sampler or browser): cut, silence, fades, volume, reverse, noise removal. It writes a new file and never changes the original.
**Check:** write a melody in a sheet pattern, convert it to the piano roll, export MusicXML and open it in MuseScore, export a PDF, export M4A and MP3 stems.

### M6: Packaging and polish
**A:** packaging: Linux **AppImage** + `PKGBUILD` for Arch, Windows **Inno Setup** installer, macOS **DMG** (unsigned; document the Gatekeeper workaround), built by hand (`docs/RELEASING.md`). **.flp export (experimental, §11).** Profiling pass (CPU per processor shown in the mixer) and a stress test with 100 channels.
**B:** theme file (`resources/themes/*.json`, colors/fonts, live switch), complete German translation, keyboard shortcuts (FL-like: Space play, F5 playlist, F6 channel rack, F7 piano roll, F9 mixer, Ctrl+S, Ctrl+Z…), first-run wizard (audio device, content download), demo project, tooltips/hint bar.
**Check:** a fresh install from the AppImage on laptop B works fully offline (bundled core content) and the full demo song plays.

---

## 8. Key implementation details

- **Snapshot handoff:** the message thread builds the `RenderSnapshot` and publishes it with `std::atomic<RenderSnapshot*>` (exchange). The audio thread picks it up at block start and hands the old pointer to a lock-free SPSC queue. A message-thread timer deletes old snapshots. Processor instances live in a `ProcessorPool` keyed by channel/slot ID, so a recompile does not recreate processors.
- **UI → audio commands** (preview notes, MIDI learn, transport) go through a lock-free SPSC FIFO (`juce::AbstractFifo`). **Audio → UI** data (meters, position, CPU) goes through atomics, which the UI polls with a 30–60 Hz timer.
- **Event timing:** split each block at automation sub-block boundaries (32 samples). Pass notes to processors as a `MidiBuffer` with sample offsets. Note-offs must be correct at loop wrap and on stop (send all-notes-off).
- **PDC:** each processor reports its latency. Each insert path gets a delay line so all paths reach the master aligned. Recompile when a plugin's latency changes.
- **Projects:** `.snt` zip (`project.xml` plus optional collected samples). Sample paths are resolved in this order: relative to the project, then absolute, then the user's sample folders. "Collect & save" copies all samples into the zip.
- **UI performance:** attach a `juce::OpenGLContext` to the main window. Waveforms and the piano roll draw from cached images. The playhead repaints only its dirty rectangle.
- **FL-style windows:** each panel (Channel Rack, Piano roll/Sheet, Playlist, Mixer, Browser, plugin editors) can be docked or floating. The layout is stored in `UI_STATE`.
- **Visual verification for Claude:** B implements `syntra --screenshot <panel> <out.png> [--project demo/x.snt]`, which renders a panel offscreen to a PNG. Sessions view the PNG to check UI changes.

---

## 9. Third-party content (B; every license must be re-verified before adding it to the manifest)

**Bundle: open source, redistributable.** Ship official release binaries plus a license file and a source link, as GPL requires.
- Instruments: Surge XT (GPL-3), Dexed (GPL-3), OB-Xf (GPL-3), Odin 2 (GPL-3), Vitalium (GPL-3, open-source Vital fork), Geonkick (GPL-3), Cardinal (GPL-3), sfizz (BSD-2), ZynAddSubFX (GPL-2+), Monique (GPL-3)
- Effects: Airwindows Consolidated (MIT), Dragonfly Reverb (GPL-3), ChowTapeModel / ChowMatrix / ChowCentaur (BSD/GPL), LSP Plugins (LGPL-3), x42 plugins (GPL-2+), Wolf Shaper (GPL-3)
- Some plugins only exist for certain platforms. The manifest records platforms per entry, and the installer only includes what exists for that OS.

**Sample libraries for "all standard instruments"** (multisampler presets organized by GM family):
- **General MIDI, all 128 instruments:** FluidR3_GM.sf2 (MIT). This is the core bundle, so every GM instrument works offline.
- Piano: Salamander Grand Piano V3 (CC-BY-3.0), Upright Piano KW (CC0)
- Orchestra (violin, viola, cello, contrabass, brass, woodwinds, percussion): VSCO 2 Community Edition (CC0)
- Guitars, bass and more: FreePats banks (CC0, check each bank); Discord SFZ GM Bank (stated CC0, verify per file)
- Acoustic drums: AVL Drumkits (CC-BY-SA-4.0)
- Default drum one-shots: **generated by our own drum synth at build time**, so we own them and can license them CC0.
- Large libraries (Salamander, VSCO2, AVL) are **optional downloads** in the Content Manager. The installer only contains the core content (GM sf2, generated drum kit, small presets).

**Freeware downloader** (never redistributed; the app shows the vendor page or official download URL, the user accepts the vendor's EULA, then the app rescans plugins). Examples: Vital (free tier), TAL-NoiseMaker, Spitfire LABS, Valhalla Supermassive, Kilohearts Essentials, MeldaProduction MFreeFXBundle, u-he Tyrell N6, Analog Obsession. The manifest marks each with `redistributable:false, linuxAvailable:bool`.

Credits and attributions (CC-BY, CC-BY-SA) are listed in the About dialog and in `THIRD_PARTY.md`.

---

## 10. Testing and verification

- **Unit tests (Catch2, `ctest`)**: model round-trip and migrations; compiler output for known projects; tempo-map math; DSP tests per processor (impulse/sine response, no NaN/denormals, parameter extremes, block-size independence: rendering with block sizes 1, 64 and 4096 must give results matching within 1e-6); MIDI/MusicXML/FLP parsers against fixtures in `tests/fixtures/`.
- **Golden renders:** `demo/*.snt` rendered by `syntra-cli render`, compared to stored RMS/spectrum fingerprints (not exact bytes, to allow cross-platform float differences).
- **RTSan build (`rtsan` preset, run locally):** renders all demos with `-fsanitize=realtime`. Any allocation or lock on the audio thread fails the build.
- **UI smoke tests:** `--screenshot` for each panel with a demo project. The session views the PNG after UI changes.
- **Manual end-to-end** at each milestone check (§7): launch `./build/release/syntra`, play through PipeWire, use a MIDI keyboard if one is connected, and record the outcome in the status file.
- **MCP integration tests:** `tests/mcp/test_mcp.py` starts `syntra-cli serve-mcp` and calls every tool through both the HTTP endpoint and the `syntra-mcp` stdio bridge. It checks the schemas, error handling for bad IDs, the undo transaction per call, rejection of a missing or wrong token, and that `render` + `analyze_audio` of a scripted beat is not silent.
- **Plugin hosting tests:** download Surge XT (VST3 + CLAP) and Dragonfly (LV2) via `fetch_content.py`; the tests load them headlessly in `syntra-cli`, render a note, and check the output is not silent and that state round-trips.

---

## 11. Risks and decisions to know about

- **.flp export:** FL's format is undocumented. Newer FL versions add events, but FL generally still opens files from older versions. So we write a **conservative subset** stamped with an older FL version: tempo, channels as Channel Sampler with sample paths, patterns with notes, playlist pattern clips, mixer volume/pan. SYNTRA synths, effects and third-party plugin states **cannot be carried over**. An FL update could make our files fail to open, so the feature is labelled "experimental" and is the last item in M6. Verifying it needs FL Studio, which you would check manually on Windows or macOS (or Wine). Import is the safer direction.
- **CLAP hosting** is our own code, because JUCE does not host CLAP. Use the free-audio `clap-host` example and clap-helpers as references.
- **MCP security:** the server can edit and save projects, so it listens on localhost only, needs the token, can't touch files outside the allowed folders, and can be switched off. It does not expose shell or plugin-installation tools.
- **macOS builds** need a Mac (none available, and there is no CI). They are unsigned and not notarized at first.
- **AGPLv3:** fine for open source. Anyone who receives a binary must be able to get the source. The GitHub repo satisfies this once it is public.
- **Scope** is large. Milestones M1–M3 already give a usable beat-making DAW. Keep `main` always runnable.

---

## 12. Kickoff prompts (paste into each Claude Code session)

**Session A (this laptop):**
> You are Session A ("Engine & Core") of SYNTRA. Read `docs/PLAN.md` and follow it exactly. Start with Step 0 and M0. You own `src/model, engine, hosting, fx, io, cli, mcp`, CMake and CI. Create the GitHub repo as `syntra`. Work fully autonomously: branch, PR, merge when the local tests pass, update `docs/status/A.md`, and check `gh issue list --label for-A` before every task. Go milestone by milestone.

**Session B (second laptop):**
> You are Session B ("UI, Instruments & Content") of SYNTRA. Run `gh repo clone <user>/syntra`, read `docs/PLAN.md` and follow it exactly. Start with M0 content research while Session A bootstraps the build. You own `src/ui, instruments, notation, content, app`, `resources/`, `content/manifest.json` and the content scripts. Work fully autonomously: branch, PR, merge when the local tests pass, update `docs/status/B.md`, and check `gh issue list --label for-B` before every task. Develop against `FakeEngine` until A's engine lands.

Prerequisites on both laptops: install the Arch packages from §6 and run `gh auth login` (once, by Tobias: `! gh auth login`).
