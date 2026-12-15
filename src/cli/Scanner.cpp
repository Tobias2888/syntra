// syntra-scanner: scans one plugin file in its own process and writes the plugin descriptions as XML.
// Usage: syntra-scanner <format> <fileOrIdentifier> [<output.xml>]. Without an output file the XML goes to stdout.
// Exit code 0 = success. Used by PluginManager::scanFile.

#include "hosting/ClapFormat.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::cerr << "usage: syntra-scanner <format> <fileOrIdentifier>\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);
    formats.addFormat (std::make_unique<syntra::ClapPluginFormat>());

    const auto formatName = juce::String::fromUTF8 (argv[1]);
    const auto file = juce::String::fromUTF8 (argv[2]);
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
    if (argc >= 4)
        return root.writeTo (juce::File (juce::String::fromUTF8 (argv[3]))) ? 0 : 3;
    std::cout << root.toString() << std::endl;
    return 0;
}
