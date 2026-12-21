#pragma once

#include <juce_events/juce_events.h>

namespace syntra
{
/** The arguments of a command line tool, without the program name. On Windows `argv` holds text in the system's code
    page, so "Übung.snt" would not survive being read as UTF-8; JUCE asks Windows for the Unicode command line instead. */
inline juce::StringArray getCommandLineArguments (int argc, char* argv[])
{
#if JUCE_WINDOWS
    juce::ignoreUnused (argc, argv);
    return juce::JUCEApplicationBase::getCommandLineParameterArray();
#else
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    return args;
#endif
}
} // namespace syntra
