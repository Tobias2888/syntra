#pragma once

#include "ui/Controls.h"
#include "ui/ProcessorView.h"
#include "ui/UserPresets.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace syntra
{
class PluginView final : public ProcessorView, private juce::AudioProcessorListener, private juce::ComponentListener, private juce::Timer
{
public:
    PluginView (UiContext& context, const ProcessorPlace& place);
    ~PluginView() override;

    juce::String getTitle() const override;
    juce::Rectangle<int> getPreferredSize() override;
    juce::Rectangle<int> getSmallestSize() override;
    bool isResizable() const override;
    bool shows (const juce::String& processorType) const override { return processorType == type; }
    void aboutToClose() override { storeChanges(); }

    bool hasEditor() const { return editor != nullptr; }
    void storeChanges();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void timerCallback() override;
    void audioProcessorParameterChanged (juce::AudioProcessor* source, int index, float value) override;
    void audioProcessorChanged (juce::AudioProcessor* source, const ChangeDetails& details) override;
    void componentMovedOrResized (juce::Component& component, bool wasMoved, bool wasResized) override;

    struct RemovalWatcher final : public juce::ValueTree::Listener
    {
        explicit RemovalWatcher (PluginView& v) : view (v) {}

        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& property) override;
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { view.detachIfGone(); }

        PluginView& view;
    };

    bool isEffect() const { return place.insert >= 0; }
    bool stillExists() const;
    Slot findSlot() const;
    juce::AudioProcessor* findProcessor() const;
    void attach();
    void detach();
    void detachIfGone();
    juce::Rectangle<int> getEditorArea() const;

    RemovalWatcher watcher{*this};
    juce::ValueTree state;
    juce::ValueTree owner;
    juce::String type;
    LedButton power;
    Knob mix;
    juce::Label mixLabel;
    PresetMenu ownPresets;
    juce::AudioProcessor* processor = nullptr;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::String storedState;
    std::atomic<bool> changed{false};
    juce::uint32 changedAt = 0;
    int numAttempts = 0;
    bool layingOut = false;
};
} // namespace syntra
