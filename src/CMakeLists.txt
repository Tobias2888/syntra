# ---- syntra-core: model, engine, hosting, fx, io, mcp (Session A) ----------------------------
add_library(syntra-core STATIC
    model/Model.cpp
    model/FileFormat.cpp
    model/Migrations.cpp
    model/SheetGrid.cpp
    engine/BuiltinProcessor.cpp
    engine/ProcessorRegistry.cpp
    engine/TestToneInstrument.cpp
    engine/NoteReplacing.cpp
    engine/Pdc.cpp
    engine/Renderer.cpp
    engine/Sequence.cpp
    engine/AudioDevices.cpp
    engine/AudioSources.cpp
    engine/AudioClips.cpp
    engine/Controllers.cpp
    engine/AudioRecorder.cpp
    engine/AudioRecording.cpp
    engine/Engine.cpp
    engine/FakeEngine.cpp
    hosting/PluginManager.cpp
    hosting/PluginDocuments.cpp
    hosting/WindowsPlugins.cpp
    hosting/ClapFormat.cpp
    fx/FxCommon.cpp
    fx/EqFilter.cpp
    fx/Dynamics.cpp
    fx/TimeFx.cpp
    fx/ColourFx.cpp
    io/AppLog.cpp
    io/AppSettings.cpp
    io/CrashCapture.cpp
    io/CrashReports.cpp
    io/ProjectFile.cpp
    io/ServerAddress.cpp
    io/Sessions.cpp
    io/SongSounds.cpp
    io/Export.cpp
    io/InstrumentWarmUp.cpp
    io/Render.cpp
    io/Flp.cpp
    io/MidiFile.cpp
    io/MusicXml.cpp
    io/TransposingInstruments.cpp
    mcp/ToolRegistry.cpp
    mcp/McpServer.cpp
    mcp/CoreTools.cpp)
set_source_files_properties(engine/AudioSources.cpp PROPERTIES COMPILE_OPTIONS
    "$<$<AND:$<CONFIG:Debug>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-O2>")
target_include_directories(syntra-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-core PUBLIC syntra-juce PRIVATE syntra-httplib syntra-clap syntra-stretch syntra-warnings)
target_compile_definitions(syntra-core PUBLIC SYNTRA_VERSION="${PROJECT_VERSION}")

# ---- syntra-instruments: built-in instruments and MIDI FX (Session B) ------------------------
add_library(syntra-instruments STATIC
    instruments/DrumSynth.cpp
    instruments/InstrumentParameters.cpp
    instruments/Instruments.cpp
    instruments/KeySounds.cpp
    instruments/SampledInstrument.cpp
    instruments/MovedSounds.cpp
    instruments/PlayHelper.cpp
    instruments/Sampler.cpp
    instruments/SoundFont.cpp
    instruments/SoundLibrary.cpp
    instruments/Synth.cpp)
target_compile_options(syntra-instruments PRIVATE "$<$<AND:$<CONFIG:Debug>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-O2>")
target_include_directories(syntra-instruments PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-instruments PUBLIC syntra-core PRIVATE syntra-warnings)

# ---- syntra-ui: editors, windows, look and feel (Session B) ----------------------------------
juce_add_binary_data(syntra-resources
    HEADER_NAME "SyntraResources.h"
    NAMESPACE syntraResources
    SOURCES
        ../resources/fonts/Inter-Regular.ttf
        ../resources/fonts/Inter-SemiBold.ttf
        ../resources/i18n/de.txt
        ../resources/themes/dark.json
        ../resources/themes/light.json)

juce_add_binary_data(syntra-content
    HEADER_NAME "SyntraContent.h"
    NAMESPACE syntraContent
    SOURCES
        ../content/manifest.json)

juce_add_binary_data(syntra-notation-fonts
    HEADER_NAME "SyntraNotationFonts.h"
    NAMESPACE syntraNotationFonts
    SOURCES
        ${SYNTRA_NOTATION_FONTS})

add_library(syntra-ui STATIC
    content/InstrumentDownload.cpp
    content/WindowsRuntime.cpp
    content/PackLibrary.cpp
    content/SoundPack.cpp
    content/StarterKit.cpp
    notation/KeySignatures.cpp
    notation/PdfDocument.cpp
    notation/Score.cpp
    notation/ScoreRhythm.cpp
    notation/ScoreWriter.cpp
    notation/SheetConversion.cpp
    notation/SheetEdit.cpp
    notation/SheetGeometry.cpp
    notation/SheetMusic.cpp
    notation/WrittenScore.cpp
    ui/AboutView.cpp
    ui/Assets.cpp
    ui/ClickAway.cpp
    ui/ClipActions.cpp
    ui/ClipJoin.cpp
    ui/ClipTools.cpp
    ui/ClipProperties.cpp
    ui/StretchSettings.cpp
    ui/TempoDetection.cpp
    ui/Waveforms.cpp
    ui/BeatShow.cpp
    ui/BrowserPanel.cpp
    ui/ChangeTracker.cpp
    ui/ChannelActions.cpp
    ui/ChannelRack.cpp
    ui/Controls.cpp
    ui/CrashQuestion.cpp
    ui/AutomationCurve.cpp
    ui/AudioInputs.cpp
    ui/AutomationFollower.cpp
    ui/AutomationProperties.cpp
    ui/AutomationTargets.cpp
    ui/CardGrid.cpp
    ui/CoverCard.cpp
    ui/CoverImage.cpp
    ui/Cursors.cpp
    ui/DeletionEffect.cpp
    ui/DemoProject.cpp
    ui/DockLayout.cpp
    ui/EndlessDrag.cpp
    ui/ExportJob.cpp
    ui/ExportView.cpp
    ui/GuideOverlay.cpp
    ui/HorizontalScroll.cpp
    ui/Icons.cpp
    ui/InstrumentPanel.cpp
    ui/InstrumentSounds.cpp
    ui/Localisation.cpp
    ui/KeyCaps.cpp
    ui/KeyboardCursor.cpp
    ui/MainComponent.cpp
    ui/LoopBar.cpp
    ui/Metronome.cpp
    ui/MixerView.cpp
    ui/NameText.cpp
    ui/NotePitches.cpp
    ui/NoteStage.cpp
    ui/NoteLane.cpp
    ui/NotesPanel.cpp
    ui/NoteThumbnail.cpp
    ui/NoteEdits.cpp
    ui/NoteToolWindow.cpp
    ui/NoteTools.cpp
    ui/PianoKeys.cpp
    ui/PlayHelperView.cpp
    ui/ObjectActions.cpp
    ui/FolderList.cpp
    ui/FolderMerge.cpp
    ui/OptionsPage.cpp
    ui/EditTools.cpp
    ui/EffectDisplays.cpp
    ui/EffectSpecs.cpp
    ui/EffectEditor.cpp
    ui/EffectWindows.cpp
    ui/PackAssets.cpp
    ui/PackMaker.cpp
    ui/PanGesture.cpp
    ui/ParameterControls.cpp
    ui/PatternProperties.cpp
    ui/PluginLibrary.cpp
    ui/PluginSettings.cpp
    ui/PluginView.cpp
    ui/PianoRoll.cpp
    ui/TimeSignature.cpp
    ui/ToggleSweep.cpp
    ui/UserPresets.cpp
    ui/VelocityLfo.cpp
    ui/PlaylistView.cpp
    ui/Preferences.cpp
    ui/ProcessorEdit.cpp
    ui/ProjectLibrary.cpp
    ui/QuickGuide.cpp
    ui/LiveTakes.cpp
    ui/Recording.cpp
    ui/Routing.cpp
    ui/Scale.cpp
    ui/SettingsView.cpp
    ui/SheetCanvas.cpp
    ui/SheetEditor.cpp
    ui/SheetToolbar.cpp
    ui/SoundEditor.cpp
    ui/SoundEdits.cpp
    ui/SoundReplacement.cpp
    ui/SoundView.cpp
    ui/Shortcuts.cpp
    ui/SongImport.cpp
    ui/SongTabs.cpp
    ui/SongNotes.cpp
    ui/SongOpener.cpp
    ui/StartPage.cpp
    ui/SyntraLookAndFeel.cpp
    ui/Theme.cpp
    ui/ThemeCard.cpp
    ui/ThemeLibrary.cpp
    ui/ThemeSettings.cpp
    ui/TimeGrid.cpp
    ui/Toolbar.cpp
    ui/UiContext.cpp
    ui/WelcomeView.cpp
    ui/Workspace.cpp)
target_include_directories(syntra-ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-ui PUBLIC syntra-core syntra-instruments PRIVATE syntra-resources syntra-content syntra-notation-fonts syntra-verovio syntra-warnings)
if(UNIX AND NOT APPLE)
    find_package(X11 REQUIRED COMPONENTS Xi Xcursor)
    target_link_libraries(syntra-ui PRIVATE X11::X11 X11::Xi X11::Xcursor)
endif()

# ---- syntra: the GUI application (Session B owns app/) ---------------------------------------
juce_add_gui_app(syntra
    PRODUCT_NAME "SYNTRA"
    COMPANY_NAME "SYNTRA"
    BUNDLE_ID "org.syntra.app"
    VERSION ${PROJECT_VERSION}
    DOCUMENT_EXTENSIONS snt
    NEEDS_CURL TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SYNTRA needs microphone access to record audio.")
target_sources(syntra PRIVATE app/Main.cpp)
target_link_libraries(syntra PRIVATE syntra-ui syntra-instruments syntra-core syntra-warnings)

# ---- syntra-cli: headless renderer, MCP server (Session A) -----------------------------------
juce_add_console_app(syntra-cli PRODUCT_NAME "syntra-cli" NEEDS_CURL TRUE)
target_sources(syntra-cli PRIVATE cli/Main.cpp)
target_link_libraries(syntra-cli PRIVATE syntra-instruments syntra-core syntra-warnings)

# ---- syntra-mcp: stdio <-> HTTP bridge for MCP clients that only speak stdio (Session A) -------
juce_add_console_app(syntra-mcp PRODUCT_NAME "syntra-mcp" NEEDS_CURL TRUE)
target_sources(syntra-mcp PRIVATE cli/McpBridge.cpp)
target_link_libraries(syntra-mcp PRIVATE syntra-core syntra-httplib syntra-warnings)

# ---- syntra-scanner: scans one plugin per process (crash protection), copied next to the app and CLI --------
juce_add_console_app(syntra-scanner PRODUCT_NAME "syntra-scanner" NEEDS_CURL TRUE)
target_sources(syntra-scanner PRIVATE cli/Scanner.cpp)
target_link_libraries(syntra-scanner PRIVATE syntra-core syntra-warnings)
foreach(host syntra syntra-cli)
    add_dependencies(${host} syntra-scanner)
    add_custom_command(TARGET ${host} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:syntra-scanner> $<TARGET_FILE_DIR:${host}>
        VERBATIM)
endforeach()
