#include "ui/ProcessorEdit.h"

namespace syntra
{
namespace
{
    class ProcessorStateAction final : public juce::UndoableAction
    {
    public:
        ProcessorStateAction (Project& p, EngineFacade& e, juce::String id, juce::String oldState, juce::String newState)
            : project (p), engine (e), channelId (std::move (id)), before (std::move (oldState)), after (std::move (newState))
        {
        }

        bool perform() override
        {
            Channel channel = project.findChannel (channelId);
            if (channel.isValid() && channel.getProcessorState().isEmpty())
            {
                channel.setProcessorState (before, nullptr);
            }
            return apply (after);
        }

        bool undo() override { return apply (before); }
        int getSizeInUnits() override { return juce::jmax (1, (before.length() + after.length()) / 256); }

    private:
        bool apply (const juce::String& state)
        {
            Channel channel = project.findChannel (channelId);
            if (!channel.isValid())
                return true;

            channel.setProcessorState (state, nullptr);
            juce::AudioProcessor* processor = engine.getChannelProcessor (channelId);
            if (processor != nullptr && encodeProcessorState (*processor) != state)
            {
                restoreProcessorState (*processor, state);
            }
            return true;
        }

        Project& project;
        EngineFacade& engine;
        juce::String channelId;
        juce::String before;
        juce::String after;
    };

    juce::String formatPercent (float value) { return juce::String (juce::roundToInt (value * 100.0f)) + "%"; }
} // namespace

void changeProcessorState (UiContext& context, const juce::String& channelId, const juce::String& before, const juce::String& after,
                           juce::UndoManager* undo)
{
    if (before == after)
        return;

    std::unique_ptr<ProcessorStateAction> action =
        std::make_unique<ProcessorStateAction> (context.project, context.engine, channelId, before, after);
    if (undo == nullptr)
    {
        action->perform();
        return;
    }

    undo->perform (action.release());
}

juce::String formatParameter (const juce::RangedAudioParameter& parameter, float normalised)
{
    if (dynamic_cast<const juce::AudioParameterFloat*> (&parameter) == nullptr)
        return juce::translate (parameter.getText (normalised, 0));

    const juce::NormalisableRange<float>& range = parameter.getNormalisableRange();
    const float value = range.snapToLegalValue (parameter.convertFrom0to1 (normalised));
    const juce::String unit = parameter.getLabel();
    if (unit == "Hz")
        return value >= 1000.0f ? juce::String (value / 1000.0f, 2) + " kHz" : juce::String (value, value < 100.0f ? 2 : 0) + " Hz";
    if (unit == "ms")
        return value >= 1000.0f ? juce::String (value / 1000.0f, 2) + " s" : juce::String (value, value < 10.0f ? 1 : 0) + " ms";
    if (unit.isEmpty() && range.interval < 1.0f)
        return formatPercent (value);

    const bool whole = range.interval >= 1.0f || unit == "ct";
    const juce::String number = whole ? juce::String (juce::roundToInt (value)) : juce::String (value, 2);
    const bool showsPlus = range.start < 0.0f && value > 0.0f;
    return (showsPlus ? "+" : "") + number + (unit.isEmpty() ? juce::String() : " " + unit);
}
} // namespace syntra
