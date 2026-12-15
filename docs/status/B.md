# Session B status (UI, Instruments & Content)

## Done
- M0: content research. `content/manifest.json` (49 entries), `scripts/fetch_content.py` (`fetch`, `validate`, `hash`, `credits`), `docs/licenses/THIRD_PARTY.md` (generated), `tests/content/`.

- PR #2: the main window. Docking with splitters, tabs and floating panels; toolbar; Assets/Project browser with drag and drop; channel rack; piano roll; playlist; mixer; German translation; New/Open/Save with an unsaved-changes prompt; `SYNTRA --screenshot <main|browser|channel_rack|piano_roll|playlist|mixer> <out.png>`.
- `Sampler` instrument (`builtin:sampler`) and a generated starter kit, written to the settings folder under `SYNTRA/Sounds/Starter kit`.
- Channel rack: patterns are one bar long by default, pulling the white line changes the length, and steps scroll sideways. Playlist, piano roll and rack follow the playhead (`FollowMode`, stored as `followMode` in the settings).
- Panels: double click toggles fullscreen, right click docks or undocks, and the three-dot menu also offers "always on top". Shift makes every value drag ten times finer.

- PR #17 (`b/instruments-and-editing`): multi-selection, arrow keys in every panel, reordering channels and patterns, undocked panels as real windows.
- PR #17: `Synth` instrument (`builtin:synth`) with presets; `InstrumentPanel` (F8) with hand-made sections for synth and sampler and a generic fallback for other built-ins; parameter edits are undoable through `changeProcessorState`. Sampler and synth follow per-note pan and pitch bend on MIDI channels 2 to 16 (issue #9). Channel 1 bends by 2 semitones, for keyboards.
- PR #17: settings window (General, Audio, Graphics), metronome that also ticks while stopped, loop sections in the playlist and piano roll, copy/paste/Ctrl+B in the rack, piano roll and playlist, selected panel decides the play mode, MIDI keyboards play the selected channel and light up the on-screen keys.

- `b/recording-and-slides`: recording options (count-in, metronome, other channels, timing correction, replace), pause, configurable space bar, shortcuts for all transport buttons, scale highlighting, slide notes, panning with the middle mouse button, views stay on the loop, single-step selection in the rack, project folder setting (default `Music/SYNTRA`).
- `b/start-page`: start page with new/open tiles, favorites, recent songs and covers (`StartPage`, `ProjectLibrary`); cover image stored as `COVER` inside `UI_STATE` (`CoverImage`, 320 px JPEG); several songs in tabs (`SongTabs`), each with its own project, engine, layout and undocked windows. Only the selected song holds the audio device and MIDI inputs. The MCP host serves the selected song, or the last one while the start page is open; `replaceProject` opens a new tab.
- Same branch: tabs sit between the menu bar and the toolbar and can be dragged to reorder; the start page has the same menu bar; Help > About (`AboutView`, the icon is a placeholder).
- Same branch: every value control (`ParameterSlider`) reacts to the mouse wheel (settings: `ScrollOptions`, separately for numbers, knobs and sliders), Shift is slow and Ctrl snaps, for dragging and scrolling. Endless dragging is our own (`EndlessDrag`), because JUCE's unbounded mouse mode miscounts. The tempo can be typed after a double click.
- Same branch: keyboard control everywhere. Tab chooses a dock (`Workspace::stepChoice`), Enter/Escape/arrows go to the selected `ModelView` (`arrowPressed`, `enterPressed`, `escapePressed`, `hideKeyCursor`). Panels made of controls use `KeyboardCursor` with a list of `KeyTarget`s; rack, piano roll and playlist have their own grid cursor. Not reachable yet: toolbar, panel headers (snap, scale, swing), note velocity, loops.
- Same branch: deleting. Channels and patterns have a menu entry and the Del key, in the rack, the playlist's pattern list and the Project tab. `askToDeleteChannel` and `askToDeletePattern` (`ObjectActions`) always ask first, with Cancel preselected. Del also removes the selected mixer effect.
- Same branch: less work while dragging. Views list the values they show in `showsValue` and only get `valuesChanged()` for those; other model changes still cause a full `modelChanged()`. `ParameterSlider` sends edits at most every 40 ms while dragging, because each one makes the engine compile the whole song. Instrument parameters are sent immediately (`setEditsImmediately`).
- Same branch: the app starts maximised.
- PR #25 (`b/start-page`) is merged.
- `b/recording-keys`: on-screen keys and the computer keyboard are recorded, and notes played up to half a beat before the count-in ends are kept (`Recording`, `UiContext::performNote`). Previewed sounds stop on the next click or Escape (`UiContext::playSound`). Playlist sounds stop with their clip. Clip drags are limited to 30 edits a second (`EditThrottle`).
- Same branch, engine: a sounding note survives a changed length, and a moved note continues at the playhead (`Renderer::releaseChangedNotes`).
- `b/audio-clips` (issue #27): real audio clips. Engine: `AudioSources` reads and stretches files in the background, `AudioClips` mixes them into their insert. UI: sounds dropped on the playlist are audio clips with a waveform (`Waveforms`); the Stretch button (Shift+M) or holding Shift makes both clip edges change the speed, also for pattern clips; a double click opens `ClipProperties`; the arrow in a clip's title opens its menu (`ClipActions`). Modes: resample, stretch, transient (drums), speech. Samplers continue a moved note instead of restarting it. In a pattern clip with a changed speed, samplers also play their sound at that speed. "Match BPM" in the browser (setting `matchesTempo`) stretches dropped sounds to the song's tempo (`TempoDetection`). The rack's pattern name can be renamed with a double click. The arrow next to Stretch (`StretchSettings`, settings `stretchSounds` and `stretchPatterns`) chooses the modes used when stretching at an edge. Pattern clips have the same modes plus `notes`; samplers get stretched copies of their sound through `prepareNoteStretches`.
- Same branch: notes under the playhead start when a clip or track is unmuted, and samplers also start inside a note after a seek (`Renderer::startNotesInside`). Audio clips have fades and a volume handle, shown on hover. Silence at the start and end of dropped sounds is trimmed without changing the file. Tracks can be selected and renamed. Sounds and `.snt` files can be dropped from the file manager.
- Same branch: volume and fades also work on pattern clips (`compileClipLevels`, `Renderer::applyClipLevels`): they act on the output of the channels the pattern plays. If two clips play the same channel at once, the louder level wins. Double click opens a window for clips and patterns (`ClipProperties`, `PatternProperties`), `makeClipsUnique` copies a pattern or automation. `VelocityLfo` draws a wave through note velocities, the velocity area can be resized. `ToggleSweep` sets a row of buttons by dragging across them.
- PRs #25 to #32 and #34 (start page, recording, audio clips, piano keys) are merged or on their way; the entries above describe them.

## In progress
- `b/effect-windows` (issue #16): a click on a used mixer slot opens the effect (`EffectWindows`, `EffectEditor`), a right click shows the menu. `EffectDisplays` draws each effect (draggable curve for EQ and filter, gain reduction for compressor and limiter, echoes, waves). `EffectSpecs` holds the sections, hints and presets. The knob controls moved from `InstrumentPanel` to `ParameterControls` (`ParameterHost`, `ParameterSections`) and poll their values, so they follow automation. "Reacts to" adds a sidechain route. `changeProcessorState` also takes a mixer slot (`ProcessorPlace`).

- `b/automation`: automation curves. A right click on a knob or fader (rack, mixer, master volume, tempo, instruments, effects) offers reset, "Automate" and connecting a MIDI knob (`showTargetMenu`, `attachTarget`); Alt+click resets. "Automate" places a curve with the current value on a free track. In the playlist a right click adds a point, points and the rings between them can be dragged (`AutomationCurve`), a double click opens a bigger editor with ready-made curves (`AutomationProperties`). `AutomationFollower` gives the views the played value of volume, pan and tempo. Sampler and synth read their parameters through `ParamRef`, so they follow automation. Open: issue #53 (the engine bends cut segments differently).

- `b/plugins` (issue #23, builds on `b/automation`): `PluginLibrary` searches plugins in the background (at start, or from the new settings page `PluginSettings`), the browser and the add menus list them once per name (VST3 preferred). `PluginView` shows the plugin's own window, or generic controls; `EffectWindows` opens it for channels and mixer slots. Plugin changes are undoable. Plugin automation waits for issue #54.

- `b/recording` (issue #41, builds on `b/plugins`): two audio inputs are opened, the mixer's slot list has an input row (`AudioInputs`), arming opens the default input if none is open and explains monitoring once, `LiveTakes` draws the running take in the playlist, an armed insert makes play start in song mode, and takes are saved in `<project folder>/Recordings`.
- `b/routing` (builds on `b/recording`): every mixer strip shows an arrow and a send knob for the selected track (`Routing`), right click sends only there or as sidechain, the slot list has an output menu. Connections that would form a circle are greyed out.
- `b/drum-synth` (builds on `b/routing`): `DrumSynth` (`builtin:drumsynth`) builds kicks, snares, claps, hats, cymbals, toms and effects from body, noise and metal layers, with 23 presets. `InstrumentParameters` holds the parameter table and preset code both synths share. The presets were only measured (peak, length, brightness), nobody has judged them by ear yet. `SYNTRA_DRUM_FOLDER=<dir> syntra-tests "[.drumfiles]"` writes them as WAV files.

## Next
- M1: MCP UI tools on top of the `UiBridge` (already implemented by `MainComponent`).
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
- `changeProcessorState` still updates the running processor itself. Since PR #8 the engine does that too, so it can be simplified.
