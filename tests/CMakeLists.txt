add_executable(syntra-tests
    TestMain.cpp
    model/FileFormatTests.cpp
    model/ModelTests.cpp
    engine/ProcessorTests.cpp
    engine/RendererTests.cpp
    engine/EngineTests.cpp
    engine/PdcTests.cpp
    engine/HeardPositionTests.cpp
    engine/RecordingTests.cpp
    engine/GoldenTests.cpp
    engine/StressTests.cpp
    engine/AudioClipTests.cpp
    engine/AudioDevicesTests.cpp
    engine/SequenceTests.cpp
    mcp/ToolRegistryTests.cpp
    mcp/McpProtocolTests.cpp
    io/IoTests.cpp
    io/ServerAddressTests.cpp
    io/SessionTests.cpp
    io/SongSoundsTests.cpp
    io/ExportTests.cpp
    io/MusicXmlTests.cpp
    io/TransposingInstrumentsTests.cpp
    io/TupletTests.cpp
    io/FlpTests.cpp
    io/CollectTests.cpp
    io/ProgramFolderTests.cpp
    content/InstrumentDownloadTests.cpp
    content/WindowsRuntimeTests.cpp
    instruments/SampledInstrumentTests.cpp
    instruments/PlayHelperTests.cpp
    instruments/SamplerTests.cpp
    instruments/DrumSynthTests.cpp
    instruments/SynthTests.cpp
    ui/AudioInputTests.cpp
    notation/SheetEditTests.cpp
    notation/SheetMusicTests.cpp
    ui/AutomationTests.cpp
    ui/EffectTests.cpp
    ui/GuideTests.cpp
    ui/ImportExportTests.cpp
    ui/InstrumentSoundTests.cpp
    ui/KeyboardTests.cpp
    ui/LocalisationTests.cpp
    ui/LookAndFeelTests.cpp
    ui/MetronomeTests.cpp
    ui/FolderMergeTests.cpp
    ui/NoteToolsTests.cpp
    ui/PackTests.cpp
    ui/PanelTests.cpp
    ui/PluginTests.cpp
    ui/RoutingTests.cpp
    ui/SheetEditorTests.cpp
    ui/SoundEditorTests.cpp
    ui/StartPageTests.cpp
    ui/ThemeTests.cpp
    ui/TimeSignatureTests.cpp
    ui/ToolTests.cpp
    ui/UserPresetTests.cpp
    fx/EffectsTests.cpp
    hosting/HostingTests.cpp
    hosting/PluginDocumentsTests.cpp
    hosting/SurgeTests.cpp
    hosting/WindowsPluginTests.cpp)
target_link_libraries(syntra-tests PRIVATE syntra-ui syntra-core Catch2::Catch2 syntra-warnings)
target_compile_definitions(syntra-tests PRIVATE SYNTRA_SOURCE_DIR="${PROJECT_SOURCE_DIR}" SYNTRA_SCANNER_PATH="$<TARGET_FILE:syntra-scanner>")
add_dependencies(syntra-tests syntra-scanner)

include(${Catch2_SOURCE_DIR}/extras/Catch.cmake)
catch_discover_tests(syntra-tests DISCOVERY_MODE PRE_TEST)

# Installed and AppImage builds start with an argv[0] that does not lead to the program
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME program_folder_wrong_argv0
        COMMAND bash -c "cd / && exec -a SYNTRA '$<TARGET_FILE:syntra-tests>' '[program-folder]'")
endif()

# End-to-end MCP test (real HTTP server + stdio bridge)
find_package(Python3 COMPONENTS Interpreter)
# Not on macOS yet: the headless message loop of serve-mcp is not verified there.
if(Python3_FOUND AND NOT APPLE)
    add_test(NAME mcp_end_to_end
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mcp/test_mcp.py
                --cli $<TARGET_FILE:syntra-cli> --bridge $<TARGET_FILE:syntra-mcp>)
    set_tests_properties(mcp_end_to_end PROPERTIES TIMEOUT 180)
endif()
# Command line: file names with umlauts (Windows passes them in its own code page), part of a song, JSON
if(Python3_FOUND)
    add_test(NAME cli_end_to_end
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli/test_cli.py
                --cli $<TARGET_FILE:syntra-cli> --project ${PROJECT_SOURCE_DIR}/demo/a-production.snt)
    set_tests_properties(cli_end_to_end PROPERTIES TIMEOUT 180)
endif()
if(Python3_FOUND AND Python3_VERSION VERSION_GREATER_EQUAL 3.11)
    add_test(NAME crash-report-server COMMAND ${Python3_EXECUTABLE} -B ${PROJECT_SOURCE_DIR}/server/crash-reports/test_server.py)
    if(UNIX)
        add_test(NAME crash_reports_end_to_end
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/io/test_crash_reports.py --tests $<TARGET_FILE:syntra-tests>)
    endif()
    add_test(NAME content-scripts COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/content/test_fetch_content.py)
endif()
