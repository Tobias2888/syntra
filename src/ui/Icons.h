#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
enum class Icon
{
    Play,
    Stop,
    Record,
    Metronome,
    ChannelRack,
    PianoRoll,
    Playlist,
    Mixer,
    Browser,
    Instrument,
    Plus,
    Close,
    Previous,
    Next,
    Menu
};

juce::Path createIcon (Icon icon);

class IconButton final : public juce::Button
{
public:
    IconButton (Icon icon, const juce::String& tooltip);

    void setActiveColour (juce::Colour colour);
    void setFramed (bool shouldBeFramed);

private:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    juce::Path path;
    juce::Colour activeColour;
    bool framed = true;
};
} // namespace syntra
