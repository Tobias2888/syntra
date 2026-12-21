#pragma once

#include "engine/EngineFacade.h"
#include "model/Model.h"
#include "ui/AutomationFollower.h"
#include "ui/Recording.h"
#include "ui/Scale.h"
#include "ui/ScrollOptions.h"
#include "ui/SoundTarget.h"
#include "ui/StretchOptions.h"
#include "ui/TimeGrid.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace syntra
{
enum class PanelId
{
    ChannelRack,
    Playlist,
    PianoRoll,
    Mixer,
    Browser,
    Instrument
};

enum class EditCommand
{
    Cut,
    Copy,
    Paste,
    Duplicate,
    SelectAll,
    DeselectAll,
    Delete
};

class UiContext final : private juce::Timer, private juce::MidiInputCallback, private juce::MouseListener, private juce::ChangeListener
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

    bool isChannelHeard (const juce::String& channelId) const;
    void toggleChannel (const juce::String& channelId, juce::UndoManager* undo);
    void toggleChannelSolo (const juce::String& channelId);
    void toggleTrackSolo (int trackIndex);
    void toggleInsertSolo (int insertIndex);

    struct NoteListener
    {
        virtual ~NoteListener() = default;
        virtual void noteChanged (const juce::String& channelId, int key, bool isDown) = 0;
    };

    void playNote (const juce::String& channelId, int key, float velocity, bool isDown);
    void performNote (const juce::String& channelId, int key, float velocity, bool isDown);
    bool isNoteDown (const juce::String& channelId, int key) const;
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    void showKeyboardNotes();
    void addNoteListener (NoteListener* listener) { noteListeners.add (listener); }
    void removeNoteListener (NoteListener* listener) { noteListeners.remove (listener); }

    void playSound (const juce::File& file);
    void stopSound();
    void playRendered (std::function<void (const juce::File&)> render);
    bool isSoundStarted() const { return soundStarted.has_value(); }

    void togglePlay();
    void playFromStart (PlayMode mode);
    void togglePause();
    void stop();
    void rewind();
    juce::int64 skip (int direction);
    bool restart();
    int getNumStarts() const { return numStarts; }
    void toggleRecording();
    void setPlayMode (PlayMode mode);
    void panelSelected (PanelId id);

    juce::Range<juce::int64> getLoop (PlayMode mode) const;
    juce::Range<juce::int64> getPlayingRange (PlayMode mode) const;
    void setLoop (PlayMode mode, juce::Range<juce::int64> loop);
    void moveToLoopStart (PlayMode mode);
    juce::int64 getStartPoint (PlayMode mode) const;
    void setStartPoint (PlayMode mode, juce::int64 tick);

    juce::int64 getBeatTicks() const;
    juce::int64 getBarTicks() const;
    MeterReading getMeter (int insert) const;

    Project& project;
    EngineFacade& engine;
    std::function<void (PanelId)> showPanel;
    std::function<void (int insert, int slot)> openEffect;
    std::function<void (const juce::String& channelId)> openInstrument;
    std::function<void()> showPluginSettings;
    std::function<void()> showAudioSettings;
    std::function<juce::File()> findRecordingFolder;
    juce::File getRecordingFolder() const;
    std::function<void (const juce::String& automationId)> showAutomation;
    std::function<void (const juce::MessageBoxOptions&, std::function<void (int)>)> showMessage;
    std::function<void (const juce::String& packId)> showPackMaker;
    std::function<void (const SoundTarget& target)> editSound;
    juce::ValueTree noteClipboard;
    juce::ValueTree stepBlock;
    juce::ValueTree noteBlock;
    juce::ValueTree clipBlock;
    FollowMode followMode = FollowMode::Centre;
    std::optional<FollowMode> notesFollowMode;
    bool playsSelectedPanel = true;
    bool asksBeforeDeleting = false;
    bool loopsFromStartPoint = true;
    bool slicesOnce = true;
    bool stretchesTogether = true;
    ScrollOptions scrolling;
    bool matchesTempo = true;
    StretchOptions stretching;
    int velocityHeight = 72;
    bool knowsMonitoring = false;
    std::function<void()> optionsChanged;
    std::map<juce::String, SoundInfo> sounds;
    Recording recording;
    AutomationFollower automation;

    Scale getScale() const { return Scale::loadForChannel (project.getUiState(), getSelectedChannel().getId()); }
    void setScale (const Scale& scale, juce::UndoManager* undo = nullptr);

private:
    static constexpr int kMaxMeters = 128;

    struct MuteItem
    {
        juce::String id;
        bool muted;
        std::function<void (bool)> setMuted;
    };

    struct RenderThread
    {
        juce::ThreadPool pool{1};
    };

    void toggleSolo (const juce::String& group, const std::vector<MuteItem>& items, const juce::String& target);

    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void markNote (const juce::String& channelId, int key, bool isDown);
    void start();

    int numStarts = 0;
    void applySelectedMode();
    void changePlayMode (PlayMode mode);
    PlayMode getPlayMode() const;
    juce::String getLoopTarget (PlayMode mode) const;
    void sendLoop();
    void sendLoopRestart();
    juce::int64 getRestartTick (PlayMode mode) const;
    void returnToStart();
    void updateRecording();
    void adoptEngineLoop();
    void timerCallback() override;
    void mouseDown (const juce::MouseEvent& event) override;

    std::optional<juce::Time> soundStarted;
    std::shared_ptr<std::atomic<int>> soundRequest = std::make_shared<std::atomic<int>> (0);
    juce::SharedResourcePointer<RenderThread> renderThread;
    std::optional<PlayMode> selectedMode;
    std::optional<PlayMode> requestedMode;
    juce::Range<juce::int64> sentLoop;
    juce::Range<juce::int64> seenLoop;
    juce::int64 sentLoopRestart = 0;
    juce::uint32 loopSentAt = 0;
    std::array<MeterReading, static_cast<size_t> (kMaxMeters)> meters;
    std::set<std::pair<juce::String, int>> notesDown;
    juce::ListenerList<NoteListener> noteListeners;
    juce::CriticalSection keyboardLock;
    std::vector<juce::MidiMessage> keyboardMessages;
    std::map<int, juce::String> keyboardNotes;

    JUCE_DECLARE_WEAK_REFERENCEABLE (UiContext)
};

class ModelView : public juce::Component,
                  private juce::ValueTree::Listener,
                  private juce::AsyncUpdater,
                  private AutomationFollower::Listener
{
public:
    explicit ModelView (UiContext& context);
    ~ModelView() override;

    virtual bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods);
    virtual bool runCommand (EditCommand command);
    virtual bool enterPressed();
    virtual bool escapePressed();
    virtual bool handleToolKey (const juce::KeyPress&) { return false; }
    virtual void hideKeyCursor() {}
    /** Keys of the panel itself, asked before the global shortcuts while the panel is active. */
    virtual bool shortcutPressed (const juce::KeyPress&) { return false; }

protected:
    virtual void modelChanged() = 0;
    virtual void valuesChanged() {}
    void automationMoved() override {}
    virtual bool showsValue (const juce::ValueTree&, const juce::Identifier&) const { return false; }
    virtual bool showsNotes() const { return true; }

    UiContext& context;

private:
    void handleAsyncUpdate() override;
    void updateEverything();
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int index) override;
    void valueTreeChildOrderChanged (juce::ValueTree& parent, int oldIndex, int newIndex) override;

    juce::ValueTree state;
    bool needsFullUpdate = false;
};
} // namespace syntra
