#pragma once

#include "engine/Sequence.h"
#include "ui/Controls.h"

namespace syntra
{
juce::String createChannelTarget (const juce::String& channelId, const juce::String& what);
juce::String createInsertTarget (int insert, const juce::String& what);
juce::String createSlotTarget (int insert, int slot);

juce::String describeTarget (UiContext& context, const juce::String& target);
juce::String formatTargetValue (UiContext& context, const juce::String& target, float value);
float getTargetValue (UiContext& context, const juce::String& target);
bool isLoudnessTarget (const juce::String& target);
bool isTempoTarget (const juce::String& target);
float getHighestShownValue (UiContext& context, const Automation& automation);

Automation findPlacedAutomation (const Project& project, const juce::String& target);
Clip createAutomationClip (UiContext& context, const juce::String& target);
void openAutomation (UiContext& context, const juce::String& target);

class AutomationShapeCurve
{
public:
    explicit AutomationShapeCurve (const Automation& automation);

    bool isEmpty() const { return empty; }
    float getValue (double tick) const;

private:
    AutomationLane lane;
    double firstTick = 0.0;
    double lastTick = 0.0;
    float firstValue = 0.0f;
    float lastValue = 0.0f;
    bool empty = true;
};

enum class AutomationShape
{
    Flat,
    Rise,
    Fall,
    RiseAndFall,
    WavePerBeat,
    WavePerBar,
    Pump,
    EaseIntoBars,
    EaseIntoSecondBars,
    EaseOut
};

struct AutomationShapeInfo
{
    AutomationShape shape;
    const char* name;
};

int findFreeTrack (const Project& project, juce::Range<juce::int64> range);
const std::vector<AutomationShapeInfo>& getAutomationShapes();
std::vector<AutomationShapeInfo> getAutomationShapes (const juce::String& target);
void applyAutomationShape (UiContext& context, Automation automation, juce::Range<juce::int64> range, AutomationShape shape,
                           juce::UndoManager* undo);

void showTargetMenu (UiContext& context, const juce::String& target, ParameterSlider& slider);
void attachTarget (UiContext& context, ParameterSlider& slider, std::function<juce::String()> getTarget);
void showAutomatedValue (UiContext& context, ParameterSlider& slider, const juce::String& target, float modelValue);
} // namespace syntra
