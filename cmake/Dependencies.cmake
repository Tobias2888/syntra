# Third-party dependencies, pinned. Fetched with CPM into .cache/cpm (or $CPM_SOURCE_CACHE).
if(NOT DEFINED ENV{CPM_SOURCE_CACHE} AND NOT DEFINED CPM_SOURCE_CACHE)
    set(CPM_SOURCE_CACHE "${CMAKE_SOURCE_DIR}/.cache/cpm" CACHE PATH "CPM download cache")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# JUCE 9 (AGPLv3)
CPMAddPackage(
    NAME JUCE
    GITHUB_REPOSITORY juce-framework/JUCE
    GIT_TAG 9.0.7
    GIT_SHALLOW TRUE)

# cpp-httplib (MIT), header-only: local HTTP server for MCP. Only the header is used.
CPMAddPackage(
    NAME httplib
    GITHUB_REPOSITORY yhirose/cpp-httplib
    GIT_TAG v0.70.0
    GIT_SHALLOW TRUE
    DOWNLOAD_ONLY YES)
add_library(syntra-httplib INTERFACE)
target_include_directories(syntra-httplib SYSTEM INTERFACE ${httplib_SOURCE_DIR})
if(WIN32)
    target_link_libraries(syntra-httplib INTERFACE ws2_32)
endif()
find_package(Threads REQUIRED)
target_link_libraries(syntra-httplib INTERFACE Threads::Threads)

# CLAP SDK (MIT), header-only: our own CLAP host (JUCE cannot host CLAP)
CPMAddPackage(
    NAME clap
    GITHUB_REPOSITORY free-audio/clap
    GIT_TAG 1.2.11
    GIT_SHALLOW TRUE
    DOWNLOAD_ONLY YES)
add_library(syntra-clap INTERFACE)
target_include_directories(syntra-clap SYSTEM INTERFACE ${clap_SOURCE_DIR}/include)

# Signalsmith Stretch and its FFT library (MIT), header-only: changes the speed and pitch of audio clips
CPMAddPackage(
    NAME signalsmith-linear
    GITHUB_REPOSITORY Signalsmith-Audio/linear
    GIT_TAG 0.6.4
    GIT_SHALLOW TRUE
    DOWNLOAD_ONLY YES)
CPMAddPackage(
    NAME signalsmith-stretch
    GITHUB_REPOSITORY Signalsmith-Audio/signalsmith-stretch
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE
    DOWNLOAD_ONLY YES)
add_library(syntra-stretch INTERFACE)
target_include_directories(syntra-stretch SYSTEM INTERFACE ${signalsmith-stretch_SOURCE_DIR} ${signalsmith-linear_SOURCE_DIR}/include)

if(SYNTRA_BUILD_TESTS)
    # Catch2 v3 (BSL-1.0)
    CPMAddPackage(
        NAME Catch2
        GITHUB_REPOSITORY catchorg/Catch2
        VERSION 3.16.1
        GIT_SHALLOW TRUE
        OPTIONS "CATCH_INSTALL_DOCS OFF" "CATCH_INSTALL_EXTRAS OFF")
endif()
