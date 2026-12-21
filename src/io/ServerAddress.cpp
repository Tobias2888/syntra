#include "io/ServerAddress.h"

namespace syntra::io
{
juce::String createServerAddress (const juce::String& server)
{
    const juce::String wanted = server.trim().trimCharactersAtEnd ("/");
    const juce::String chosen = wanted.isNotEmpty() ? wanted : kDefaultServer;
    return chosen.contains ("://") ? chosen : "https://" + chosen;
}

const juce::String& getServerAddress()
{
    static const juce::String address = createServerAddress (juce::SystemStats::getEnvironmentVariable (kServerVariable, {}));
    return address;
}
} // namespace syntra::io
