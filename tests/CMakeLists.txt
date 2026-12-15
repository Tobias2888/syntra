add_executable(syntra-tests
    TestMain.cpp
    model/ModelTests.cpp
    engine/ProcessorTests.cpp
    engine/RendererTests.cpp
    engine/EngineTests.cpp
    engine/SequenceTests.cpp
    mcp/ToolRegistryTests.cpp
    io/IoTests.cpp)
target_link_libraries(syntra-tests PRIVATE syntra-core Catch2::Catch2 syntra-warnings)

include(${Catch2_SOURCE_DIR}/extras/Catch.cmake)
catch_discover_tests(syntra-tests DISCOVERY_MODE PRE_TEST)
