#pragma once

#include "model/Model.h"

#include <functional>
#include <map>

namespace syntra
{
class ChangeTracker final : private juce::ValueTree::Listener
{
public:
    explicit ChangeTracker (Project& project);
    ~ChangeTracker() override;

    bool hasChanges() const { return changed; }
    void markSaved() { changed = false; }
    void markUnsaved() { markChanged (true); }

    std::function<void()> onChange;

private:
    static juce::String getProcessorKey (const juce::ValueTree& tree);

    void note (const juce::ValueTree& tree);
    void markChanged (bool affectsTab);
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int index) override;
    void valueTreeChildOrderChanged (juce::ValueTree& parent, int oldIndex, int newIndex) override;

    juce::ValueTree state;
    std::map<juce::String, juce::String> processorStates;
    bool changed = false;
};
} // namespace syntra
