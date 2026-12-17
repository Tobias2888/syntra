#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
/** The folder of the running program, where its helpers and bundled files are looked up.

    On Linux JUCE's currentExecutableFile comes from argv[0]. That is wrong when the program is found through PATH (a
    desktop entry) and inside an AppImage (argv[0] is the .AppImage file), so this asks the system (/proc/self/exe). */
inline juce::File getProgramFolder()
{
#if JUCE_LINUX
    const auto program = juce::File::hostApplicationPath;
#else
    const auto program = juce::File::currentExecutableFile;
#endif
    return juce::File::getSpecialLocation (program).getParentDirectory();
}
} // namespace syntra
