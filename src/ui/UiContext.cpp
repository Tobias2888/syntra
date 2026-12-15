#include "ui/UiContext.h"

namespace syntra
{
namespace
{
    const juce::Identifier kSelectedChannel ("selectedChannel");
    const juce::Identifier kSelectedInsert ("selectedInsert");
    constexpr int kMeterRate = 30;
    constexpr float kMeterDecay = 0.86f;
} // namespace

UiContext::UiContext (Project& p, EngineFacade& e) : project (p), engine (e) { startTimerHz (kMeterRate); }

UiContext::~UiContext() { stopTimer(); }

juce::UndoManager* UiContext::beginEdit (const juce::String& name)
{
    project.getUndoManager().beginNewTransaction (name);
    return &project.getUndoManager();
}

juce::UndoManager* UiContext::continueEdit() { return &project.getUndoManager(); }

Pattern UiContext::getSelectedPattern() const { return project.getCurrentPattern(); }

Channel UiContext::getSelectedChannel() const
{
    const Channel selected = project.findChannel (project.getUiState()[kSelectedChannel].toString());
    if (selected.isValid())
        return selected;

    const std::vector<Channel> channels = project.getChannels();
    return channels.empty() ? Channel() : channels.front();
}

int UiContext::getSelectedInsert() const
{
    const int index = project.getUiState()[kSelectedInsert];
    return project.getInsert (index).isValid() ? index : 0;
}

void UiContext::selectPattern (const juce::String& id) { project.setCurrentPattern (id, nullptr); }

void UiContext::selectChannel (const juce::String& id) { project.getUiState().setProperty (kSelectedChannel, id, nullptr); }

void UiContext::selectInsert (int index) { project.getUiState().setProperty (kSelectedInsert, index, nullptr); }

void UiContext::toggleChannelSolo (const juce::String& channelId)
{
    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    std::vector<MuteItem> items;
    for (const Channel& channel : project.getChannels())
    {
        items.push_back ({channel.getId(), channel.isMuted(), [channel, undo] (bool muted) { Channel (channel).setMuted (muted, undo); }});
    }

    toggleSolo ("channel", items, channelId);
}

void UiContext::toggleTrackSolo (int trackIndex)
{
    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    std::vector<MuteItem> items;
    for (const Track& track : project.getTracks())
    {
        items.push_back (
            {juce::String (track.getIndex()), track.isMuted(), [track, undo] (bool muted) { Track (track).setMuted (muted, undo); }});
    }

    toggleSolo ("track", items, juce::String (trackIndex));
}

void UiContext::toggleInsertSolo (int insertIndex)
{
    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    const bool solo = !project.getInsert (insertIndex).isSolo();
    for (MixerInsert& insert : project.getInserts())
    {
        insert.setSolo (solo && insert.getIndex() == insertIndex, undo);
    }
}

void UiContext::toggleSolo (const juce::String& group, const std::vector<MuteItem>& items, const juce::String& target)
{
    const juce::Identifier soloKey (group + "Solo");
    const juce::Identifier mutedKey (group + "SoloMuted");
    juce::ValueTree uiState = project.getUiState();
    juce::UndoManager* undo = continueEdit();
    const juce::String current = uiState[soloKey].toString();
    juce::StringArray muted = juce::StringArray::fromTokens (uiState[mutedKey].toString(), " ", "");
    if (current == target)
    {
        for (const MuteItem& item : items)
        {
            item.setMuted (muted.contains (item.id));
        }
        uiState.setProperty (soloKey, "", undo);
        return;
    }
    if (current.isEmpty())
    {
        muted.clear();
        for (const MuteItem& item : items)
        {
            if (item.muted)
            {
                muted.add (item.id);
            }
        }
        uiState.setProperty (mutedKey, muted.joinIntoString (" "), undo);
    }

    for (const MuteItem& item : items)
    {
        item.setMuted (item.id != target);
    }
    uiState.setProperty (soloKey, target, undo);
}

juce::int64 UiContext::getBeatTicks() const { return kPpq * 4 / project.getTimeSigDenominator(); }

juce::int64 UiContext::getBarTicks() const { return getBeatTicks() * project.getTimeSigNumerator(); }

MeterReading UiContext::getMeter (int insert) const
{
    if (!juce::isPositiveAndBelow (insert, kMaxMeters))
        return {};

    return meters[static_cast<size_t> (insert)];
}

void UiContext::timerCallback()
{
    for (const MixerInsert& insert : project.getInserts())
    {
        const int index = insert.getIndex();
        if (!juce::isPositiveAndBelow (index, kMaxMeters))
            continue;

        const MeterReading reading = engine.getInsertMeter (index);
        MeterReading& meter = meters[static_cast<size_t> (index)];
        meter.peakL = juce::jmax (reading.peakL, meter.peakL * kMeterDecay);
        meter.peakR = juce::jmax (reading.peakR, meter.peakR * kMeterDecay);
        meter.rmsL = reading.rmsL;
        meter.rmsR = reading.rmsR;
    }
}

ModelView::ModelView (UiContext& c) : context (c), state (c.project.getState()) { state.addListener (this); }

ModelView::~ModelView()
{
    cancelPendingUpdate();
    state.removeListener (this);
}

void ModelView::handleAsyncUpdate() { modelChanged(); }

void ModelView::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) { triggerAsyncUpdate(); }

void ModelView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) { triggerAsyncUpdate(); }

void ModelView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) { triggerAsyncUpdate(); }

void ModelView::valueTreeChildOrderChanged (juce::ValueTree&, int, int) { triggerAsyncUpdate(); }
} // namespace syntra
