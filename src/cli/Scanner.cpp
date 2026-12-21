// syntra-scanner: scans one plugin file in its own process and writes the plugin descriptions as XML.
// Usage: syntra-scanner <format> <fileOrIdentifier> [<output.xml>]. Without an output file the XML goes to stdout.
// Exit code 0 = success. Used by PluginManager::scanFile.

#include "cli/CommandLine.h"
#include "hosting/ClapFormat.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <iostream>

int main (int argc, char* argv[])
{
    const auto args = syntra::getCommandLineArguments (argc, argv);
    if (args.size() < 2)
    {
        std::cerr << "usage: syntra-scanner <format> <fileOrIdentifier>\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);
    formats.addFormat (std::make_unique<syntra::ClapPluginFormat>());

    const auto formatName = args[0];
    const auto file = args[1];
    juce::XmlElement root ("PLUGINS");
    for (auto* format : formats.getFormats())
    {
        if (format->getName() != formatName)
            continue;
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile (found, file);
        for (auto* d : found)
            root.addChildElement (d->createXml().release());
    }

    if (root.getNumChildElements() == 0)
        return 1;
    if (args.size() >= 3)
        return root.writeTo (juce::File (args[2])) ? 0 : 3;
    std::cout << root.toString() << std::endl;
    return 0;
}
