# ---- syntra-core: model, engine, hosting, fx, io, mcp (Session A) ----------------------------
add_library(syntra-core STATIC
    model/Model.cpp
    model/Migrations.cpp
    engine/BuiltinProcessor.cpp
    engine/ProcessorRegistry.cpp
    engine/TestToneInstrument.cpp
    engine/Renderer.cpp
    engine/Sequence.cpp
    engine/Engine.cpp
    engine/FakeEngine.cpp
    hosting/PluginManager.cpp
    io/AppSettings.cpp
    io/ProjectFile.cpp
    io/Render.cpp
    io/MidiFile.cpp
    mcp/ToolRegistry.cpp
    mcp/McpServer.cpp
    mcp/CoreTools.cpp)
target_include_directories(syntra-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-core PUBLIC syntra-juce PRIVATE syntra-httplib syntra-warnings)
target_compile_definitions(syntra-core PUBLIC SYNTRA_VERSION="${PROJECT_VERSION}")

# ---- syntra-instruments: built-in instruments and MIDI FX (Session B) ------------------------
add_library(syntra-instruments STATIC
    instruments/Instruments.cpp)
target_include_directories(syntra-instruments PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-instruments PUBLIC syntra-core PRIVATE syntra-warnings)

# ---- syntra-ui: editors, windows, look and feel (Session B) ----------------------------------
add_library(syntra-ui STATIC
    ui/MainComponent.cpp)
target_include_directories(syntra-ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(syntra-ui PUBLIC syntra-core PRIVATE syntra-warnings)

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
