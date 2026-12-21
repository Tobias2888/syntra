#include "ui/QuickGuide.h"

#include "ui/ChannelActions.h"
#include "ui/ChannelRack.h"
#include "ui/MainComponent.h"
#include "ui/NotesPanel.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/Shortcuts.h"
#include "ui/StartPage.h"

namespace syntra
{
namespace
{
    struct Practice
    {
        juce::ValueTree pattern;
        juce::ValueTree before;
        juce::ValueTree channels;
        juce::ValueTree channelsBefore;
        bool hasPlayed = false;

        bool hasChanged() const
        {
            return (pattern.isValid() && !pattern.isEquivalentTo (before)) ||
                   (channels.isValid() && !channels.isEquivalentTo (channelsBefore));
        }
    };

    struct ListenPractice
    {
        bool hasPlayed = false;
        int presses = 0;
    };

    struct ClipPractice
    {
        Practice placing;
        juce::ValueTree playlist;
        juce::ValueTree clip;
        int index = -1;
    };

    struct WindowState
    {
        bool isFilled = false;
        bool isFloating = false;

        bool operator== (const WindowState&) const = default;
    };

    bool isCommandKey (const juce::KeyPress& key, char letter)
    {
        const juce::ModifierKeys mods = key.getModifiers();
        const juce::juce_wchar pressed = juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (key.getKeyCode()));
        return mods.isCommandDown() && !mods.isShiftDown() && !mods.isAltDown() && pressed == static_cast<juce::juce_wchar> (letter);
    }

    class GuideBuilder final
    {
    public:
        GuideBuilder (juce::Component& w, StartPage& page, GuideActions a) : window (&w), startPage (&page), actions (std::move (a)) {}

        std::vector<GuideStep> build()
        {
            addStartSteps();
            addTransportSteps();
            addBrowserSteps();
            addPatternSteps();
            addRackSteps();
            addPianoRollSteps();
            addPlaylistSteps();
            addMixerSteps();
            addClosingSteps();
            return std::move (steps);
        }

    private:
        using SongAction = std::function<void (MainComponent&)>;
        using SongArea = std::function<juce::Rectangle<int> (MainComponent&)>;

        GuideStep& addStart (GuideStep step, std::optional<StartPage::Spot> spot)
        {
            step.enter = actions.showStart;
            step.getArea = [window = window, page = startPage, spot]
            {
                return window != nullptr && page != nullptr && spot.has_value() ? window->getLocalArea (page, page->getSpot (*spot))
                                                                                : juce::Rectangle<int>();
            };
            steps.push_back (std::move (step));
            return steps.back();
        }

        GuideStep& addSong (GuideStep step, const SongArea& getArea, const SongAction& enter = {}, const SongAction& leave = {})
        {
            step.enter = [actions = actions, enter]
            {
                actions.showSong();
                MainComponent* song = actions.findSong();
                if (song == nullptr)
                    return;

                song->getToolbar().setVolumeUndoable (false);
                juce::NullCheckedInvocation::invoke (enter, *song);
            };
            step.leave = [actions = actions, leave]
            {
                MainComponent* song = actions.findSong();
                if (song == nullptr)
                    return;

                juce::NullCheckedInvocation::invoke (leave, *song);
                song->getToolbar().setVolumeUndoable (true);
            };
            step.getArea = [actions = actions, getArea]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr && getArea != nullptr ? getArea (*song) : juce::Rectangle<int>();
            };
            if (isVolumeFree)
            {
                step.getFreeArea = inSong (inToolbar (Toolbar::Section::Volume));
            }
            steps.push_back (std::move (step));
            return steps.back();
        }

        SongArea inToolbar (Toolbar::Section section) const
        {
            return [window = window, section] (MainComponent& song)
            {
                return window != nullptr ? window->getLocalArea (&song.getToolbar(), song.getToolbar().getArea (section).expanded (2))
                                         : juce::Rectangle<int>();
            };
        }

        SongArea ofPanel (PanelId id) const
        {
            return [window = window, id] (MainComponent& song)
            {
                const juce::Component* content = song.getWorkspace().getContent (id);
                const juce::Component* panel = content != nullptr ? content->getParentComponent() : nullptr;
                return window != nullptr && panel != nullptr ? window->getLocalArea (panel, panel->getLocalBounds())
                                                             : juce::Rectangle<int>();
            };
        }

        SongArea inRack (juce::Rectangle<int> (ChannelRack::*getPart)() const) const
        {
            return [window = window, getPart] (MainComponent& song)
            {
                const ChannelRack& rack = getRack (song);
                return window != nullptr ? window->getLocalArea (&rack, (rack.*getPart)()) : juce::Rectangle<int>();
            };
        }

        static ChannelRack& getRack (MainComponent& song)
        {
            return *static_cast<ChannelRack*> (song.getWorkspace().getContent (PanelId::ChannelRack));
        }

        static void openPattern (MainComponent& song, size_t index, PanelId panel)
        {
            UiContext& context = song.getContext();
            const std::vector<Pattern> patterns = context.project.getPatterns();
            if (index < patterns.size())
            {
                context.selectPattern (patterns[index].getId());
                for (const Channel& channel : context.project.getChannels())
                {
                    Pattern pattern = patterns[index];
                    if (pattern.getNoteList (channel.getId(), false, nullptr).isValid())
                    {
                        context.selectChannel (channel.getId());
                        break;
                    }
                }
            }
            song.getWorkspace().showPanel (panel);
        }

        static void remember (Practice& practice, MainComponent& song)
        {
            practice.pattern = song.getContext().getSelectedPattern().getTree();
            practice.before = practice.pattern.createCopy();
        }

        static void restore (const Practice& practice, MainComponent& song)
        {
            juce::UndoManager& undo = song.getContext().project.getUndoManager();
            while (practice.hasChanged() && undo.undo())
            {
            }
        }

        static PlaylistView& getPlaylist (MainComponent& song)
        {
            return *static_cast<PlaylistView*> (song.getWorkspace().getContent (PanelId::Playlist));
        }

        static juce::String getPatternId (MainComponent& song, size_t index)
        {
            const std::vector<Pattern> patterns = song.getContext().project.getPatterns();
            return index < patterns.size() ? patterns[index].getId() : juce::String();
        }

        static void takeFirstClip (ClipPractice& practice, MainComponent& song, const juce::String& patternId)
        {
            for (const Clip& clip : song.getContext().project.getClips())
            {
                if (clip.getRefId() == patternId && (!practice.clip.isValid() || clip.getStart() < Clip (practice.clip).getStart()))
                {
                    practice.clip = clip.getTree();
                }
            }
            if (!practice.clip.isValid())
                return;

            practice.playlist = practice.clip.getParent();
            practice.index = practice.playlist.indexOf (practice.clip);
            practice.playlist.removeChild (practice.clip, nullptr);
            practice.placing.pattern = practice.playlist;
            practice.placing.before = practice.playlist.createCopy();
        }

        static void returnClip (ClipPractice& practice, MainComponent& song)
        {
            if (!practice.clip.isValid())
                return;

            restore (practice.placing, song);
            practice.playlist.addChild (practice.clip, practice.index, nullptr);
            practice = {};
        }

        static WindowState getWindowState (MainComponent& song)
        {
            const Workspace& workspace = song.getWorkspace();
            return {workspace.isPanelFullscreen (PanelId::Playlist), workspace.isPanelFloating (PanelId::Playlist)};
        }

        static void setWindowState (MainComponent& song, const WindowState& wanted)
        {
            Workspace& workspace = song.getWorkspace();
            if (workspace.isPanelFloating (PanelId::Playlist) != wanted.isFloating)
            {
                workspace.toggleFloating (PanelId::Playlist);
            }
            if (workspace.isPanelFullscreen (PanelId::Playlist) != wanted.isFilled)
            {
                workspace.toggleFullscreen (PanelId::Playlist);
            }
        }

        static bool isSolo (MainComponent& song, size_t index)
        {
            const UiContext& context = song.getContext();
            const std::vector<Channel> channels = getPatternChannels (context.project, context.getSelectedPattern());
            for (size_t i = 0; i < channels.size(); ++i)
            {
                if (context.isChannelHeard (channels[i].getId()) != (i == index))
                    return false;
            }
            return !channels.empty();
        }

        static bool isEverythingOn (MainComponent& song)
        {
            const UiContext& context = song.getContext();
            const std::vector<Channel> channels = getPatternChannels (context.project, context.getSelectedPattern());
            return std::all_of (channels.begin(), channels.end(),
                                [&context] (const Channel& channel) { return context.isChannelHeard (channel.getId()); });
        }

        std::function<juce::Rectangle<int>()> inSong (const SongArea& getArea) const
        {
            return [actions = actions, getArea]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr ? getArea (*song) : juce::Rectangle<int>();
            };
        }

        SongArea inPlaylist (std::function<juce::Rectangle<int> (MainComponent&, const PlaylistView&)> getPart) const
        {
            return [window = window, getPart = std::move (getPart)] (MainComponent& song)
            {
                const PlaylistView& playlist = getPlaylist (song);
                return window != nullptr ? window->getLocalArea (&playlist, getPart (song, playlist)) : juce::Rectangle<int>();
            };
        }

        std::function<bool (const juce::KeyPress&)> passOn (std::function<bool (const juce::KeyPress&)> accepts) const
        {
            return [actions = actions, accepts = std::move (accepts)] (const juce::KeyPress& key)
            {
                MainComponent* song = actions.findSong();
                return accepts (key) && song != nullptr && (song->keyPressed (key) || true);
            };
        }

        juce::String getSpaceLabel() const { return actions.spacePauses ? TRANS ("Play and pause") : TRANS ("Play and stop"); }

        static int getMenuWidth (juce::MenuBarComponent& bar)
        {
            const juce::StringArray names = bar.getModel()->getMenuBarNames();
            int width = 0;
            for (int i = 0; i < names.size(); ++i)
            {
                width += bar.getLookAndFeel().getMenuBarItemWidth (bar, i, names[i]);
            }

            return width;
        }

        static void addPracticeStep (MainComponent& song)
        {
            UiContext& context = song.getContext();
            juce::UndoManager& undo = context.project.getUndoManager();
            undo.beginNewTransaction();
            NoteList notes = context.getSelectedPattern().getNoteList (context.getSelectedChannel().getId(), true, &undo);
            notes.addNote (kStepTicks, kStepTicks, kStepKey, kStepVelocity, &undo);
        }

        void addStartSteps()
        {
            addStart (
                {TRANS ("Welcome to the quick guide"),
                 TRANS ("It takes about six minutes and shows you everything you need for your first beat. Press Next, or use these keys:"),
                 {{TRANS ("Enter"), TRANS ("Next")}, {TRANS ("Esc"), TRANS ("Skip")}}},
                std::nullopt);
            addStart ({TRANS ("New song"),
                       TRANS ("This is where every idea starts: an empty song, ready for your first beat."),
                       {{"Ctrl+N", TRANS ("New song")}}},
                      StartPage::Spot::New);
            addStart ({TRANS ("Open song"),
                       TRANS ("Opens a song from your computer. SYNTRA also reads MIDI files, sheet music and FL Studio projects."),
                       {{"Ctrl+O", TRANS ("Open song")}}},
                      StartPage::Spot::Open);
            addStart ({TRANS ("Recent and Groups"), TRANS ("Recent lists the songs you worked on last. With groups you can sort songs that "
                                                           "belong together, for example an album.")},
                      StartPage::Spot::Pages);
            addStart ({TRANS ("Your songs"), TRANS ("Your songs show up here with their cover. Click one to go on where you stopped.")},
                      StartPage::Spot::Songs);
            addStart ({TRANS ("Tabs"),
                       TRANS ("Every open song gets its own tab, like in a web browser. The house always brings you back to this page.")},
                      StartPage::Spot::Tabs);
            GuideStep& demo = addStart ({TRANS ("Let's open a song"),
                                         TRANS ("The demo project is a finished little song. We will use it to look around."),
                                         {},
                                         TRANS ("Click on \"Demo project\".")},
                                        StartPage::Spot::Demo);
            demo.allowsClicks = true;
            demo.isPraised = false;
            demo.isDone = [actions = actions] { return actions.findSong() != nullptr; };
        }

        void addTransportSteps()
        {
            const std::shared_ptr<ListenPractice> listening = std::make_shared<ListenPractice>();
            addSong (
                {TRANS ("This is your studio"), TRANS ("It looks like a lot, but it is only five areas: browser, channel rack, piano roll, "
                                                       "playlist and mixer. We will go through them one by one.")},
                [window = window] (MainComponent& song)
                {
                    const Workspace& workspace = song.getWorkspace();
                    return window != nullptr ? window->getLocalArea (&workspace, workspace.getLocalBounds()).reduced (6)
                                             : juce::Rectangle<int>();
                },
                [] (MainComponent& song) { song.getWorkspace().resetLayout(); });
            isVolumeFree = true;
            GuideStep& volume =
                addSong ({TRANS ("Be kind to your ears"), TRANS ("This knob sets how loud everything is. For this guide it is turned down. "
                                                                 "Start quietly and turn it up bit by bit while the song plays.")},
                         inToolbar (Toolbar::Section::Volume));
            volume.allowsClicks = true;
            GuideStep& play = addSong (
                {TRANS ("Listen first"),
                 TRANS ("These buttons play and stop. You will use the space bar for it all the time."),
                 {{TRANS ("Space"), getSpaceLabel()}},
                 TRANS ("Press the space bar, listen for a moment and press it again.")},
                inToolbar (Toolbar::Section::Transport),
                [listening] (MainComponent& song)
                {
                    *listening = {};
                    song.getContext().rewind();
                    song.getContext().setPlayMode (PlayMode::Song);
                },
                [] (MainComponent& song) { song.getContext().stop(); });
            play.allowsClicks = true;
            play.tryKey = passOn (
                [listening] (const juce::KeyPress& key)
                {
                    const bool isSpace = key.isKeyCode (juce::KeyPress::spaceKey);
                    listening->presses += isSpace ? 1 : 0;
                    return isSpace;
                });
            play.isDone = [actions = actions, listening]
            {
                MainComponent* song = actions.findSong();
                const bool isPlaying = song != nullptr && song->getContext().engine.getTransportState().playing;
                listening->hasPlayed = listening->hasPlayed || isPlaying || listening->presses > 1;
                return listening->hasPlayed && !isPlaying;
            };
            addSong ({TRANS ("Tempo"),
                      TRANS ("BPM is the speed of your song. Drag the number up or down, or double-click it to type. Next to it are the "
                             "metronome, which clicks along, and the beats per bar."),
                      {{getShortcutText (Shortcut::Metronome), TRANS ("Metronome")}}},
                     inToolbar (Toolbar::Section::Tempo));
        }

        void addBrowserSteps()
        {
            addSong ({"1. " + TRANS ("Browser"),
                      TRANS ("All your sounds, instruments and effects. Click a sound to hear it, then drag it into the channel rack or "
                             "the playlist. Your own sound folders can be added at the top."),
                      {{getShortcutText (Shortcut::ShowBrowser), TRANS ("Show or hide")}}},
                     ofPanel (PanelId::Browser), [] (MainComponent& song) { song.getWorkspace().showPanel (PanelId::Browser); });
        }

        void addPatternSteps()
        {
            const SongArea ofPatterns = [window = window] (MainComponent& song)
            {
                const PlaylistView& playlist = *static_cast<PlaylistView*> (song.getWorkspace().getContent (PanelId::Playlist));
                return window != nullptr ? window->getLocalArea (&playlist, playlist.getPatternsArea()) : juce::Rectangle<int>();
            };
            const auto openFirst = [] (MainComponent& song) { openPattern (song, 0, PanelId::Playlist); };
            addSong ({TRANS ("What is a pattern?"),
                      TRANS ("A pattern is a small building block of your song, for example a drum beat or a melody. You make it once and "
                             "use it as often as you like. This song is built from only four: drums, bass, chords and a lead melody.")},
                     ofPatterns, openFirst);

            GuideStep& select = addSong ({TRANS ("Select a pattern"),
                                          TRANS ("You always work on one pattern at a time. The channel rack and the piano roll show the "
                                                 "one you selected. The arrows at the top of the window switch patterns too."),
                                          {},
                                          TRANS ("Click on another pattern and watch the channel rack.")},
                                         ofPatterns, openFirst);
            select.allowsClicks = true;
            select.isDone = [actions = actions]
            {
                MainComponent* song = actions.findSong();
                if (song == nullptr)
                    return false;

                const UiContext& context = song->getContext();
                return context.getSelectedPattern().getId() != context.project.getPatterns().front().getId();
            };
            addSong ({TRANS ("Pattern or song"),
                      TRANS ("Pattern plays only the part you are working on, again and again. Song plays everything in the playlist from "
                             "start to end."),
                      {{"Ctrl+L", TRANS ("Switch between them")}}},
                     inToolbar (Toolbar::Section::PlayMode));
        }

        void addRackSteps()
        {
            const auto openDrums = [] (MainComponent& song) { openPattern (song, 0, PanelId::ChannelRack); };
            addSong (
                {"2. " + TRANS ("Channel rack"),
                 TRANS ("Here you fill a pattern with a beat. Every row is one sound, and every box is a short moment in time. A lit box "
                        "plays the sound. Listen how the beat changes when the boxes do:"),
                 {{getShortcutText (Shortcut::ShowChannelRack), TRANS ("Show or hide")}}},
                ofPanel (PanelId::ChannelRack),
                [openDrums] (MainComponent& song)
                {
                    openDrums (song);
                    getRack (song).startBeatShow();
                    song.getContext().playFromStart (PlayMode::Pattern);
                },
                [] (MainComponent& song)
                {
                    song.getContext().stop();
                    getRack (song).finishBeatShow();
                });

            const std::shared_ptr<Practice> practice = std::make_shared<Practice>();
            GuideStep& edit = addSong ({TRANS ("Your first edit"),
                                        TRANS ("A left click turns a box on or off. Hold the button and drag to fill several."),
                                        {},
                                        TRANS ("Click an empty box.")},
                                       inRack (&ChannelRack::getStepsArea),
                                       [practice, openDrums] (MainComponent& song)
                                       {
                                           openDrums (song);
                                           remember (*practice, song);
                                       });
            edit.allowsClicks = true;
            edit.isDone = [practice] { return practice->hasChanged(); };

            GuideStep& undo = addSong (
                {TRANS ("Nothing can go wrong"),
                 TRANS ("Every change can be taken back, as many steps as you like. So just try things out."),
                 {{"Ctrl+Z", TRANS ("Undo")}, {"Ctrl+Y", TRANS ("Redo")}},
                 TRANS ("Press Ctrl+Z to take your click back.")},
                inRack (&ChannelRack::getStepsArea),
                [practice, openDrums] (MainComponent& song)
                {
                    openDrums (song);
                    if (!practice->hasChanged())
                    {
                        remember (*practice, song);
                        addPracticeStep (song);
                    }
                },
                [practice] (MainComponent& song) { restore (*practice, song); });
            undo.tryKey = passOn ([] (const juce::KeyPress& key) { return isCommandKey (key, 'Z'); });
            undo.isDone = [practice] { return !practice->hasChanged(); };

            addSong ({TRANS ("The controls of a row"),
                      TRANS ("The light turns a sound on or off. The two knobs set left or right and the volume. The number is the mixer "
                             "track the sound goes to. A right click on the name shows more.")},
                     inRack (&ChannelRack::getControlsArea), openDrums);

            addSoloStep ({TRANS ("Hear one sound alone"),
                          TRANS ("This one saves you a lot of time: hold Ctrl and click a light, and you hear only that sound "
                                 "in this pattern. It is called solo, and it works in the playlist and the mixer too."),
                          {},
                          TRANS ("Hold Ctrl and click the light of \"Clap\".")},
                         false);
            addSoloStep ({TRANS ("Everything back on"),
                          TRANS ("Now only the clap is playing. The same click brings all the other sounds back."),
                          {},
                          TRANS ("Hold Ctrl and click the same light again.")},
                         true);
        }

        void addSoloStep (GuideStep step, bool startsSolo)
        {
            constexpr int kClap = 1;
            const std::shared_ptr<Practice> practice = std::make_shared<Practice>();
            step.allowsClicks = true;
            step.getClickArea = inSong (
                [window = window] (MainComponent& song)
                {
                    const ChannelRack& rack = getRack (song);
                    return window != nullptr ? window->getLocalArea (&rack, rack.getLightArea (kClap)) : juce::Rectangle<int>();
                });
            step.isDone = [actions = actions, startsSolo]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr && (startsSolo ? isEverythingOn (*song) : isSolo (*song, kClap));
            };
            addSong (
                std::move (step), inRack (&ChannelRack::getControlsArea),
                [practice, startsSolo] (MainComponent& song)
                {
                    openPattern (song, 0, PanelId::ChannelRack);
                    UiContext& context = song.getContext();
                    remember (*practice, song);
                    practice->channels = context.project.getChannels().front().getTree().getParent();
                    practice->channelsBefore = practice->channels.createCopy();
                    if (startsSolo)
                    {
                        context.toggleChannelSolo (context.project.getChannels()[kClap].getId());
                    }
                    song.getContext().playFromStart (PlayMode::Pattern);
                },
                [practice] (MainComponent& song)
                {
                    song.getContext().stop();
                    restore (*practice, song);
                });
        }

        void addPianoRollSteps()
        {
            constexpr size_t kMelody = 3;
            const auto openMelody = [] (MainComponent& song) { openPattern (song, kMelody, PanelId::PianoRoll); };
            addSong ({"3. " + TRANS ("Piano roll"),
                      TRANS ("Here you write melodies and chords. Up means higher, right means later. Click to place a note, drag its edge "
                             "to make it longer, and right-click to delete it. \"Snap\" at the top right keeps notes in time."),
                      {{getShortcutText (Shortcut::ShowPianoRoll), TRANS ("Show or hide")}}},
                     ofPanel (PanelId::PianoRoll), openMelody);

            const std::shared_ptr<Practice> practice = std::make_shared<Practice>();
            const juce::String duplicate = getShortcutText (Shortcut::Duplicate);
            GuideStep& copy = addSong (
                {TRANS ("The biggest time saver"),
                 TRANS ("Music is full of repetition. Duplicate puts a copy right behind the original. This works in the channel rack and "
                        "the playlist too."),
                 {{"Ctrl+A", TRANS ("Select all")}, {duplicate, TRANS ("Duplicate")}},
                 TRANS ("Press Ctrl+A and then %1.").replace ("%1", duplicate.replace ("Ctrl", TRANS ("Ctrl")))},
                ofPanel (PanelId::PianoRoll),
                [practice, openMelody] (MainComponent& song)
                {
                    openMelody (song);
                    remember (*practice, song);
                },
                [practice] (MainComponent& song)
                {
                    restore (*practice, song);
                    PianoRoll* pianoRoll = static_cast<NotesPanel*> (song.getWorkspace().getContent (PanelId::PianoRoll))->getPianoRoll();
                    if (pianoRoll != nullptr)
                    {
                        pianoRoll->showStart();
                    }
                });
            copy.tryKey =
                passOn ([] (const juce::KeyPress& key) { return isCommandKey (key, 'A') || isShortcut (key, Shortcut::Duplicate); });
            copy.isDone = [practice] { return practice->hasChanged(); };
        }

        void addPlaylistSteps()
        {
            constexpr size_t kChords = 2;
            addSong ({"4. " + TRANS ("Playlist"),
                      TRANS ("Here your patterns become a song. Time runs from left to right, and everything above each other plays "
                             "together. The blocks are your patterns, and you can use each of them as often as you like."),
                      {{getShortcutText (Shortcut::ShowPlaylist), TRANS ("Show or hide")},
                       {juce::String::fromUTF8 ("\xe2\x86\x90+\xe2\x86\x92"), TRANS ("Jump 5 seconds back or forward")},
                       {"Alt+V", TRANS ("Show all notes")}}},
                     ofPanel (PanelId::Playlist), [] (MainComponent& song) { openPattern (song, 0, PanelId::Playlist); });

            const std::shared_ptr<ClipPractice> practice = std::make_shared<ClipPractice>();
            GuideStep& choose = addSong (
                {TRANS ("Something is missing"),
                 TRANS (
                     "We took the chords out of the beginning of the song. Put them back! First you choose the pattern you want to place."),
                 {},
                 TRANS ("Click on \"Chords\".")},
                inPlaylist ([] (MainComponent& song, const PlaylistView& playlist)
                            { return playlist.getPatternArea (getPatternId (song, kChords)); }),
                [practice] (MainComponent& song)
                {
                    openPattern (song, 0, PanelId::Playlist);
                    getPlaylist (song).showStart();
                    takeFirstClip (*practice, song, getPatternId (song, kChords));
                },
                [practice] (MainComponent& song) { returnClip (*practice, song); });
            choose.allowsClicks = true;
            choose.isDone = [actions = actions]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr && song->getContext().getSelectedPattern().getId() == getPatternId (*song, kChords);
            };

            const auto getGap = [practice] (const PlaylistView& playlist, juce::int64 length)
            {
                const Clip clip (practice->clip);
                return clip.isValid() ? playlist.getClipArea (clip.getTrack(),
                                                              {clip.getStart(), clip.getStart() + (length > 0 ? length : clip.getLength())})
                                      : juce::Rectangle<int>();
            };
            GuideStep& place = addSong (
                {TRANS ("Place the pattern"),
                 TRANS ("This gap is where the chords were. A click places the pattern, and it begins in the bar you clicked. Afterwards "
                        "you can drag it around, and a right click removes it."),
                 {},
                 TRANS ("Click on the marked spot.")},
                inPlaylist ([getGap] (MainComponent&, const PlaylistView& playlist) { return getGap (playlist, 0); }),
                [practice] (MainComponent& song)
                {
                    openPattern (song, kChords, PanelId::Playlist);
                    getPlaylist (song).showStart();
                    takeFirstClip (*practice, song, getPatternId (song, kChords));
                },
                [practice] (MainComponent& song) { returnClip (*practice, song); });
            place.allowsClicks = true;
            place.getClickArea = inSong (inPlaylist ([getGap] (MainComponent& song, const PlaylistView& playlist)
                                                     { return getGap (playlist, song.getContext().getBarTicks()); }));
            place.isDone = [actions = actions, practice]
            {
                MainComponent* song = actions.findSong();
                const Clip missing (practice->clip);
                if (song == nullptr || !missing.isValid() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
                    return false;

                const std::vector<Clip> clips = song->getContext().project.getClips();
                return std::any_of (clips.begin(), clips.end(),
                                    [&missing] (const Clip& clip)
                                    {
                                        return clip.getRefId() == missing.getRefId() && clip.getStart() == missing.getStart() &&
                                               clip.getTrack() == missing.getTrack();
                                    });
            };
        }

        void addMixerSteps()
        {
            addSong ({"5. " + TRANS ("Mixer"),
                      TRANS ("Every sound runs through a track of the mixer. The faders set how loud it is. In the list on the right you "
                             "add effects such as reverb. If the meters reach the top, turn something down."),
                      {{getShortcutText (Shortcut::ShowMixer), TRANS ("Show or hide")}}},
                     ofPanel (PanelId::Mixer), [] (MainComponent& song) { song.getWorkspace().showPanel (PanelId::Mixer); });
            addSong ({TRANS ("Too crowded?"), TRANS ("These buttons show and hide the areas. Close what you do not need right now. You can "
                                                     "also drag an area by its title to another place.")},
                     inToolbar (Toolbar::Section::Panels));

            addWindowStep ({TRANS ("More room"),
                            TRANS ("Every area can fill the whole window. That helps when you work on something for longer. The square "
                                   "button next to the X does the same."),
                            {},
                            TRANS ("Double-click on the title bar.")},
                           {}, {true, false});
            addWindowStep ({TRANS ("And back again"),
                            TRANS ("The same double click brings the other areas back."),
                            {},
                            TRANS ("Double-click on the title bar again.")},
                           {true, false}, {});
            addWindowStep ({TRANS ("A window of its own"),
                            TRANS ("A right click on the title bar turns an area into its own window. You can move it anywhere, even to a "
                                   "second screen."),
                            {},
                            TRANS ("Right-click on the title bar.")},
                           {}, {false, true});
            addWindowStep ({TRANS ("Back in its place"),
                            TRANS ("The playlist is a window of its own now, and you can drag it by its title bar. Another right click "
                                   "puts it back where it was."),
                            {},
                            TRANS ("Right-click on the title bar again.")},
                           {false, true}, {});
        }

        void addWindowStep (GuideStep step, WindowState before, WindowState after)
        {
            const SongArea ofWhole = ofPanel (PanelId::Playlist);
            const SongArea ofTitle = [ofWhole] (MainComponent& song) { return ofWhole (song).withHeight (PanelWindow::kTitleHeight); };
            const std::shared_ptr<WindowState> original = std::make_shared<WindowState>();
            step.allowsClicks = true;
            step.getClickArea =
                inSong ([ofTitle] (MainComponent& song) { return ofTitle (song).reduced (PanelWindow::kTitleHeight + 4, 0); });
            step.isDone = [actions = actions, after]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr && getWindowState (*song) == after;
            };
            step.hasOwnFrame = [actions = actions]
            {
                MainComponent* song = actions.findSong();
                return song != nullptr && getWindowState (*song).isFloating;
            };
            addSong (
                std::move (step), before.isFloating || after.isFloating ? ofWhole : ofTitle,
                [before, original] (MainComponent& song)
                {
                    song.getWorkspace().showPanel (PanelId::Playlist);
                    *original = getWindowState (song);
                    setWindowState (song, before);
                },
                [original] (MainComponent& song) { setWindowState (song, *original); });
        }

        void addClosingSteps()
        {
            addSong ({TRANS ("Settings"),
                      TRANS ("You find them in the Edit menu. No sound, or a delay when you play? Look at \"Audio\". Themes and the size "
                             "of everything are under \"Graphics\", and the keyboard shortcuts under \"General\"."),
                      {{"Ctrl+,", TRANS ("Settings")}}},
                     [window = window] (MainComponent& song)
                     {
                         juce::MenuBarComponent& menu = song.getMenuBar();
                         return window != nullptr ? window->getLocalArea (&menu, menu.getLocalBounds().withWidth (getMenuWidth (menu)))
                                                  : juce::Rectangle<int>();
                     });
            addSong ({TRANS ("You are ready!"),
                      TRANS ("These keys are worth remembering. You can repeat this guide any time in the Help menu."),
                      {{TRANS ("Space"), getSpaceLabel()},
                       {"Ctrl+Z", TRANS ("Undo")},
                       {"Ctrl+S", TRANS ("Save")},
                       {getShortcutText (Shortcut::Duplicate), TRANS ("Duplicate")},
                       {getShortcutText (Shortcut::Record), TRANS ("Record")},
                       {"F2", TRANS ("Rename")}}},
                     {});
        }

        static constexpr juce::int64 kStepTicks = kPpq / 4;
        static constexpr float kStepVelocity = 0.78f;

        juce::Component::SafePointer<juce::Component> window;
        juce::Component::SafePointer<StartPage> startPage;
        GuideActions actions;
        std::vector<GuideStep> steps;
        bool isVolumeFree = false;
    };
} // namespace

std::unique_ptr<GuideOverlay> createQuickGuide (juce::Component& window, StartPage& startPage, GuideActions actions)
{
    return std::make_unique<GuideOverlay> (GuideBuilder (window, startPage, std::move (actions)).build());
}
} // namespace syntra
