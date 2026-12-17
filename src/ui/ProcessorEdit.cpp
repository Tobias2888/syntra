#include "ui/ProcessorEdit.h"

namespace syntra
{
namespace
{
    class ProcessorStateAction final : public juce::UndoableAction
    {
    public:
        ProcessorStateAction (Project& p, EngineFacade& e, ProcessorPlace location, juce::String oldState, juce::String newState)
            : project (p), engine (e), place (std::move (location)), before (std::move (oldState)), after (std::move (newState))
        {
        }

        bool perform() override
        {
            if (getState().isEmpty())
            {
                setState (before);
            }
            return apply (after);
        }

        bool undo() override { return apply (before); }
        int getSizeInUnits() override { return juce::jmax (1, (before.length() + after.length()) / 256); }

    private:
        bool isInSlot() const { return place.insert >= 0; }
        Slot getSlot() const { return project.getInsert (place.insert).getSlot (place.slot); }

        std::optional<MidiEffect> getMidiEffect() const
        {
            const Channel channel = project.findChannel (place.channelId);
            const std::vector<MidiEffect> effects = channel.isValid() ? channel.getMidiEffects() : std::vector<MidiEffect>();
            const bool isThere = juce::isPositiveAndBelow (place.midiEffect, static_cast<int> (effects.size()));
            return isThere ? std::optional<MidiEffect> (effects[static_cast<size_t> (place.midiEffect)]) : std::nullopt;
        }

        juce::AudioProcessor* getProcessor() const
        {
            if (place.midiEffect >= 0)
                return engine.getMidiEffectProcessor (place.channelId, place.midiEffect);

            return isInSlot() ? engine.getSlotProcessor (place.insert, place.slot) : engine.getChannelProcessor (place.channelId);
        }

        bool exists() const
        {
            if (place.midiEffect >= 0)
                return getMidiEffect().has_value();

            return isInSlot() ? project.getInsert (place.insert).isValid() && getSlot().isValid()
                              : project.findChannel (place.channelId).isValid();
        }

        juce::String getState() const
        {
            if (!exists())
                return {};
            if (place.midiEffect >= 0)
                return getMidiEffect()->getProcessorState();

            return isInSlot() ? getSlot().getProcessorState() : project.findChannel (place.channelId).getProcessorState();
        }

        void setState (const juce::String& state)
        {
            if (!exists())
                return;
            if (place.midiEffect >= 0)
            {
                getMidiEffect()->setProcessorState (state, nullptr);
                return;
            }
            if (isInSlot())
            {
                getSlot().setProcessorState (state, nullptr);
                return;
            }

            project.findChannel (place.channelId).setProcessorState (state, nullptr);
        }

        bool apply (const juce::String& state)
        {
            if (!exists())
                return true;

            setState (state);
            juce::AudioProcessor* processor = getProcessor();
            if (processor != nullptr && encodeProcessorState (*processor) != state)
            {
                restoreProcessorState (*processor, state);
            }
            return true;
        }

        Project& project;
        EngineFacade& engine;
        ProcessorPlace place;
        juce::String before;
        juce::String after;
    };

    juce::String formatPercent (float value) { return juce::String (juce::roundToInt (value * 100.0f)) + "%"; }
} // namespace

void changeProcessorState (UiContext& context, const juce::String& channelId, const juce::String& before, const juce::String& after,
                           juce::UndoManager* undo)
{
    changeProcessorState (context, ProcessorPlace{channelId}, before, after, undo);
}

void changeProcessorState (UiContext& context, const ProcessorPlace& place, const juce::String& before, const juce::String& after,
                           juce::UndoManager* undo)
{
    if (before == after)
        return;

    std::unique_ptr<ProcessorStateAction> action =
        std::make_unique<ProcessorStateAction> (context.project, context.engine, place, before, after);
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
    if (unit == ":1" || unit == "x")
        return juce::String (value, 1) + unit;
    if (unit.isEmpty() && range.interval < 1.0f && range.end <= 2.0f)
        return formatPercent (value);

    const bool whole = range.interval >= 1.0f || unit == "ct";
    const juce::String number = whole ? juce::String (juce::roundToInt (value)) : juce::String (value, 2);
    const bool showsPlus = range.start < 0.0f && value > 0.0f;
    return (showsPlus ? "+" : "") + number + (unit.isEmpty() ? juce::String() : " " + unit);
}
} // namespace syntra
