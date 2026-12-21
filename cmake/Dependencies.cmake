# Third-party dependencies, pinned. Fetched with CPM into .cache/cpm (or $CPM_SOURCE_CACHE).
if(NOT DEFINED ENV{CPM_SOURCE_CACHE} AND NOT DEFINED CPM_SOURCE_CACHE)
    set(CPM_SOURCE_CACHE "${CMAKE_SOURCE_DIR}/.cache/cpm" CACHE PATH "CPM download cache")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# JUCE 9 (AGPLv3)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(SYNTRA_JUCE_PATCHES PATCHES "${CMAKE_CURRENT_LIST_DIR}/patches/juce-zenity-folder.patch")
elseif(WIN32)
    set(SYNTRA_JUCE_PATCHES PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_LIST_DIR}/patches/juce_wasapi_channels.cmake)
endif()
CPMAddPackage(
    NAME JUCE
    GITHUB_REPOSITORY juce-framework/JUCE
    GIT_TAG 9.0.7
    GIT_SHALLOW TRUE
    ${SYNTRA_JUCE_PATCHES})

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

# Verovio (LGPL-3.0-or-later): music engraving for sheet music. Built without the importers SYNTRA does not need.
CPMAddPackage(
    NAME verovio
    URL https://github.com/rism-digital/verovio/archive/refs/tags/version-6.4.1.tar.gz
    URL_HASH SHA256=401e555ab19825d6843f662c8d4e40a310f0f63f349461d24b685d6e32209fbc
    DOWNLOAD_ONLY YES)
file(GLOB SYNTRA_VEROVIO_SOURCES CONFIGURE_DEPENDS
    ${verovio_SOURCE_DIR}/src/*.cpp
    ${verovio_SOURCE_DIR}/src/crc/*.cpp
    ${verovio_SOURCE_DIR}/src/midi/*.cpp
    ${verovio_SOURCE_DIR}/libmei/dist/*.cpp
    ${verovio_SOURCE_DIR}/libmei/addons/*.cpp)
add_library(syntra-verovio STATIC
    ${SYNTRA_VEROVIO_SOURCES}
    ${verovio_SOURCE_DIR}/src/json/jsonxx.cc
    ${verovio_SOURCE_DIR}/src/pugi/pugixml.cpp)
set(SYNTRA_VEROVIO_INCLUDES
    ${verovio_SOURCE_DIR}/include
    ${verovio_SOURCE_DIR}/include/crc
    ${verovio_SOURCE_DIR}/include/json
    ${verovio_SOURCE_DIR}/include/midi
    ${verovio_SOURCE_DIR}/include/pugi
    ${verovio_SOURCE_DIR}/include/tuning-library
    ${verovio_SOURCE_DIR}/include/vrv
    ${verovio_SOURCE_DIR}/include/zip
    ${verovio_SOURCE_DIR}/libmei/dist
    ${verovio_SOURCE_DIR}/libmei/addons)
if(WIN32)
    list(APPEND SYNTRA_VEROVIO_INCLUDES ${verovio_SOURCE_DIR}/include/win32)
endif()
target_include_directories(syntra-verovio SYSTEM PUBLIC ${SYNTRA_VEROVIO_INCLUDES})
target_compile_definitions(syntra-verovio PUBLIC
    NO_ABC_SUPPORT NO_DARMS_SUPPORT NO_GABC_SUPPORT NO_HUMDRUM_SUPPORT NO_PAE_SUPPORT NO_RUNTIME
    RESOURCE_DIR="")
if(MSVC)
    target_compile_options(syntra-verovio PRIVATE /w /bigobj)
else()
    target_compile_options(syntra-verovio PRIVATE -w "$<$<CONFIG:Debug>:-O1>")
endif()
set(SYNTRA_NOTATION_FONTS ${CMAKE_BINARY_DIR}/notation/NotationFonts.zip)
if(NOT EXISTS ${SYNTRA_NOTATION_FONTS})
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/notation)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E tar cf ${SYNTRA_NOTATION_FONTS} --format=zip Bravura.xml Leipzig.xml Leipzig text
        WORKING_DIRECTORY ${verovio_SOURCE_DIR}/data
        COMMAND_ERROR_IS_FATAL ANY)
endif()

if(SYNTRA_BUILD_TESTS)
    # Catch2 v3 (BSL-1.0)
    CPMAddPackage(
        NAME Catch2
        GITHUB_REPOSITORY catchorg/Catch2
        VERSION 3.16.1
        GIT_SHALLOW TRUE
        OPTIONS "CATCH_INSTALL_DOCS OFF" "CATCH_INSTALL_EXTRAS OFF")
endif()
