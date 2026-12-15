#pragma once

#include "engine/EngineFacade.h"
#include "model/Model.h"
#include "ui/TimeGrid.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

namespace syntra
{
enum class PanelId
{
    ChannelRack,
    Playlist,
    PianoRoll,
    Mixer,
    Browser
};

class UiContext final : private juce::Timer
{
public:
    UiContext (Project& project, EngineFacade& engine);
    ~UiContext() override;

    juce::UndoManager* beginEdit (const juce::String& name);
    juce::UndoManager* continueEdit();

    Pattern getSelectedPattern() const;
    Channel getSelectedChannel() const;
    int getSelectedInsert() const;
    void selectPattern (const juce::String& id);
    void selectChannel (const juce::String& id);
    void selectInsert (int index);

    void toggleChannelSolo (const juce::String& channelId);
    void toggleTrackSolo (int trackIndex);
    void toggleInsertSolo (int insertIndex);

    juce::int64 getBeatTicks() const;
    juce::int64 getBarTicks() const;
    MeterReading getMeter (int insert) const;

    Project& project;
    EngineFacade& engine;
    std::function<void (PanelId)> showPanel;
    juce::ValueTree noteClipboard;
    FollowMode followMode = FollowMode::Centre;

private:
    static constexpr int kMaxMeters = 128;

    struct MuteItem
    {
        juce::String id;
        bool muted;
        std::function<void (bool)> setMuted;
    };

    void toggleSolo (const juce::String& group, const std::vector<MuteItem>& items, const juce::String& target);

    void timerCallback() override;

    std::array<MeterReading, static_cast<size_t> (kMaxMeters)> meters;
};

class ModelView : public juce::Component, private juce::ValueTree::Listener, private juce::AsyncUpdater
{
public:
    explicit ModelView (UiContext& context);
    ~ModelView() override;

protected:
    virtual void modelChanged() = 0;

    UiContext& context;

private:
    void handleAsyncUpdate() override;
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int index) override;
    void valueTreeChildOrderChanged (juce::ValueTree& parent, int oldIndex, int newIndex) override;

    juce::ValueTree state;
};
} // namespace syntra
