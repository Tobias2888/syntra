#include "io/SongSounds.h"

#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit; // message manager for AsyncUpdater/Timer users
    const juce::File sounds =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-test-sounds-" + juce::Uuid().toString());
    syntra::io::setSoundFolder (sounds);
    const int result = Catch::Session().run (argc, argv);
    sounds.deleteRecursively();
    return result;
}
