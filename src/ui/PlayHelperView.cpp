#include "ui/PlayHelperView.h"

#include "instruments/PlayHelper.h"

namespace syntra
{
namespace
{
    const std::vector<SectionSpec>& getHelperSections()
    {
        static const std::vector<SectionSpec> sections{
            {"Chords",
             {{"chord", "Chord", "Turns every single note into a whole chord. Major sounds happy, minor sad"},
              {"strum", "Strum", "Plays the notes of a chord one after the other, like on a guitar"}}},
            {"Arpeggio and note repeat",
             {{"pattern", "Pattern", "Plays held notes one after the other in this order. All together repeats them as a chord"},
              {"rate", "Speed", "How fast the notes follow each other. T means triplets"},
              {"octaves", "Octaves", "Continues the arpeggio in higher octaves"},
              {"gate", "Length", "Short notes sound plucked, long ones flow into each other"}}},
            {"Groove",
             {{"groove", "Groove", "Moves notes a little off the grid, so a beat swings or sounds like played by hand"},
              {"groove_amount", "Amount", "How strong the groove is"}}}};
        return sections;
    }
} // namespace

PlayHelperView::PlayHelperView (UiContext& c) : context (c), sections (c, *this) { addAndMakeVisible (sections); }

void PlayHelperView::setChannel (const juce::String& newChannelId)
{
    channelId = newChannelId;
    sections.clear();
    refresh();
}

bool PlayHelperView::isActive() const
{
    const Channel channel = context.project.findChannel (channelId);
    return channel.isValid() && !channel.getMidiEffects().empty();
}

void PlayHelperView::toggle()
{
    Channel channel = context.project.findChannel (channelId);
    if (!channel.isValid())
        return;
    if (isActive())
    {
        channel.removeMidiEffect (0, context.beginEdit (TRANS ("Remove play helper")));
        return;
    }

    channel.addMidiEffect (makeBuiltinProcessorType (PlayHelper::kTypeId), context.beginEdit (TRANS ("Add play helper")));
}

bool PlayHelperView::refresh()
{
    BuiltinProcessor* processor = isActive() ? getProcessor() : nullptr;
    const bool wasEmpty = sections.isEmpty();
    if (processor == nullptr)
    {
        sections.clear();
        return !wasEmpty;
    }
    if (wasEmpty)
    {
        sections.build (*processor, getHelperSections());
    }

    sections.refresh();
    return wasEmpty;
}

int PlayHelperView::arrange (int width)
{
    const int height = sections.isEmpty() ? 0 : sections.arrange (width);
    setSize (width, height);
    return height;
}

BuiltinProcessor* PlayHelperView::getProcessor() const
{
    return dynamic_cast<BuiltinProcessor*> (context.engine.getMidiEffectProcessor (channelId, 0));
}

void PlayHelperView::beginChange (const juce::String& editName, bool continuesEdit)
{
    BuiltinProcessor* processor = getProcessor();
    stateBefore = processor != nullptr ? encodeProcessorState (*processor) : juce::String();
    if (!continuesEdit)
    {
        context.beginEdit (editName);
    }
}

void PlayHelperView::commitChange()
{
    BuiltinProcessor* processor = getProcessor();
    const juce::String before = std::exchange (stateBefore, {});
    if (processor == nullptr || before.isEmpty())
        return;

    ProcessorPlace place{channelId};
    place.midiEffect = 0;
    changeProcessorState (context, place, before, encodeProcessorState (*processor), context.continueEdit());
}
} // namespace syntra
