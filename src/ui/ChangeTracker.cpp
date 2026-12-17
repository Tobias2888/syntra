#include "ui/ChangeTracker.h"

#include "ui/CoverImage.h"
#include "ui/Scale.h"

namespace syntra
{
ChangeTracker::ChangeTracker (Project& project) : state (project.getState())
{
    for (const Channel& channel : project.getChannels())
    {
        processorStates[channel.getId()] = channel.getProcessorState();
    }
    for (const MixerInsert& insert : project.getInserts())
    {
        for (const Slot& slot : insert.getSlots())
        {
            processorStates[juce::String (insert.getIndex()) + "/" + juce::String (slot.getIndex())] = slot.getProcessorState();
        }
    }
    state.addListener (this);
}

ChangeTracker::~ChangeTracker() { state.removeListener (this); }

juce::String ChangeTracker::getProcessorKey (const juce::ValueTree& tree)
{
    const juce::String id = tree[ids::id].toString();
    return id.isNotEmpty() ? id : tree.getParent()[ids::index].toString() + "/" + tree[ids::index].toString();
}

void ChangeTracker::markChanged (bool affectsTab)
{
    if (std::exchange (changed, true) && !affectsTab)
        return;

    juce::NullCheckedInvocation::invoke (onChange);
}

void ChangeTracker::note (const juce::ValueTree& tree)
{
    for (juce::ValueTree node = tree; node.isValid(); node = node.getParent())
    {
        if (isCover (node))
        {
            markChanged (true);
            return;
        }
        if (Scale::isStoredIn (node))
            break;
        if (node.hasType (ids::UI_STATE))
            return;
    }

    markChanged (false);
}

void ChangeTracker::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (property == ids::currentPattern || property == ids::selectedChannel || property == ids::recordQuantize ||
        property == ids::recordMode)
        return;

    if (property == ids::processorState)
    {
        const juce::String current = tree[property].toString();
        const juce::String previous = std::exchange (processorStates[getProcessorKey (tree)], current);
        if (previous.isEmpty() || previous == current)
            return;
    }
    if (tree == state && property == ids::name)
    {
        markChanged (true);
        return;
    }
    note (tree);
}

void ChangeTracker::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) { note (isCover (child) ? child : parent); }

void ChangeTracker::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    note (isCover (child) ? child : parent);
}

void ChangeTracker::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) { note (parent); }
} // namespace syntra
