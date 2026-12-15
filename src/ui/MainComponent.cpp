#include "ui/MainComponent.h"

namespace syntra
{
namespace
{
    // Computer keyboard as a piano, starting at C4 (FL-like layout).
    const char* const kKeyRow = "awsedftgyhujk";
} // namespace

MainComponent::MainComponent (EngineFacade& e, Project& p, juce::String channelId)
    : engine (e), project (p), previewChannelId (std::move (channelId))
{
    setWantsKeyboardFocus (true);
    setSize (900, 520);
    startTimerHz (30);
}

MainComponent::~MainComponent() { stopTimer(); }

int MainComponent::noteForKey (int keyCode)
{
    const auto c = (char) juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) keyCode);
    for (int i = 0; kKeyRow[i] != 0; ++i)
        if (kKeyRow[i] == c)
            return 60 + i;
    return -1;
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        engine.togglePlay();
        return true;
    }

    const int note = noteForKey (key.getKeyCode());
    if (note < 0)
        return false;
    if (heldKeys.insert (key.getKeyCode()).second)
        engine.previewNote (previewChannelId, note, 0.8f, true);
    return true;
}

bool MainComponent::keyStateChanged (bool)
{
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (!juce::KeyPress::isKeyCurrentlyDown (*it))
        {
            engine.previewNote (previewChannelId, noteForKey (*it), 0.0f, false);
            it = heldKeys.erase (it);
        }
        else
        {
            ++it;
        }
    }
    return false;
}

void MainComponent::timerCallback()
{
    auto m = engine.getInsertMeter (0);
    meterL = juce::jmax (m.peakL, meterL * 0.85f);
    meterR = juce::jmax (m.peakR, meterR * 0.85f);
    repaint();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff2b3035));
    auto area = getLocalBounds().reduced (24);

    g.setColour (juce::Colour (0xfff2a33a));
    g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    g.drawText ("SYNTRA", area.removeFromTop (56), juce::Justification::centredLeft);

    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("M0 test window. Play the test tone with the keys A W S E D F T G Y H U J K. Space toggles the transport.",
                area.removeFromTop (28), juce::Justification::centredLeft);

    const auto t = engine.getTransportState();
    const auto bars = (double) t.tick / (kPpq * 4.0);
    g.drawText (juce::String ("Transport: ") + (t.playing ? "playing" : "stopped") + "   Position: bar " + juce::String (1 + (int) bars) +
                    "   BPM: " + juce::String (t.bpm, 1) + "   CPU: " + juce::String (juce::roundToInt (engine.getCpuLoad() * 100.0f)) +
                    "%",
                area.removeFromTop (28), juce::Justification::centredLeft);

    area.removeFromTop (16);
    auto meterArea = area.removeFromTop (40);
    for (auto level : {meterL, meterR})
    {
        auto row = meterArea.removeFromTop (16);
        meterArea.removeFromTop (8);
        g.setColour (juce::Colour (0xff1d2125));
        g.fillRect (row);
        g.setColour (level > 0.99f ? juce::Colours::red : juce::Colour (0xff7bd36f));
        g.fillRect (row.withWidth (juce::roundToInt ((float) row.getWidth() * juce::jmin (1.0f, level))));
    }

    juce::ignoreUnused (project);
}
} // namespace syntra
