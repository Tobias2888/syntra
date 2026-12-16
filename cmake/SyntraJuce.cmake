# Builds every JUCE module SYNTRA needs exactly once, into the static library `syntra-juce`.
# All other targets link `syntra-juce` and must NOT link juce:: module targets themselves
# (JUCE modules are INTERFACE libraries with sources; linking them twice causes ODR problems).

add_library(syntra-juce STATIC)

target_link_libraries(syntra-juce
    PRIVATE
        juce::juce_core
        juce::juce_cryptography
        juce::juce_events
        juce::juce_data_structures
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags)

target_compile_definitions(syntra-juce
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_STANDALONE_APPLICATION=1
        JUCE_USE_CURL=1
        JUCE_LOAD_CURL_SYMBOLS_LAZILY=1
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_REPORT_APP_USAGE=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
        $<$<PLATFORM_ID:Linux>:JUCE_ALSA=1>
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1
        JUCE_PLUGINHOST_AU=0
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    INTERFACE
        $<TARGET_PROPERTY:syntra-juce,COMPILE_DEFINITIONS>)

target_include_directories(syntra-juce
    INTERFACE
        $<TARGET_PROPERTY:syntra-juce,INCLUDE_DIRECTORIES>)

set_target_properties(syntra-juce PROPERTIES
    POSITION_INDEPENDENT_CODE TRUE
    VISIBILITY_INLINES_HIDDEN TRUE
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden)

# Warnings for SYNTRA's own code (not for JUCE or other third-party code).
add_library(syntra-warnings INTERFACE)
if(MSVC)
    target_compile_options(syntra-warnings INTERFACE /W4 /permissive-)
else()
    target_compile_options(syntra-warnings INTERFACE -Wall -Wextra -Wshadow -Wnon-virtual-dtor
        -Wno-missing-field-initializers)
endif()
