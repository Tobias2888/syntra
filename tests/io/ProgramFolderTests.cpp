#include <catch2/catch_test_macros.hpp>

#include "io/ProgramFolder.h"

// Also run by ctest with a wrong argv[0] (program_folder_wrong_argv0), like an AppImage or a start through PATH.
TEST_CASE ("The program folder is where the running program is", "[io][program-folder]")
{
#if JUCE_WINDOWS
    const juce::String name = "syntra-tests.exe";
#else
    const juce::String name = "syntra-tests";
#endif
    CHECK (syntra::getProgramFolder().getChildFile (name).existsAsFile());
}
