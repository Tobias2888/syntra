#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
enum class Icon
{
    Play,
    Pause,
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
    Menu,
    Slide,
    Home,
    Folder,
    Star,
    Note,
    Expand,
    Transpose,
    Microphone,
    Pencil,
    Brush,
    Select,
    Slice,
    Slip,
    Mute,
    Wand,
    ToPiano,
    Maximise,
    Restore
};

juce::Path createIcon (Icon icon);

class IconButton final : public juce::Button
{
public:
    IconButton (Icon icon, const juce::String& tooltip);

    void setIcon (Icon icon);
    void setActiveColour (ThemeColour colour);
    void setFramed (bool shouldBeFramed);

private:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    Icon icon;
    juce::Path path;
    ThemeColour activeColour = themeAccent;
    bool framed = true;
};
} // namespace syntra
