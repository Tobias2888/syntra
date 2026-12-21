#include "ui/BeatShow.h"
#include "ui/ChannelRack.h"
#include "ui/CrashQuestion.h"
#include "ui/DemoProject.h"
#include "ui/Localisation.h"
#include "ui/MainComponent.h"
#include "ui/QuickGuide.h"
#include "ui/StartPage.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/ThemeLibrary.h"
#include "ui/WelcomeView.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace syntra;

namespace
{
struct LookAndFeelScope
{
    LookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); }
    ~LookAndFeelScope()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        setLanguage (Language::English);
    }

    SyntraLookAndFeel lookAndFeel;
};

struct GuideFixture
{
    GuideFixture (int width, int height)
    {
        window.setSize (width, height);
        startPage.setSongTabs (tabs);
        startPage.setBounds (window.getLocalBounds());
        main.setBounds (window.getLocalBounds());
        window.addAndMakeVisible (startPage);
        window.addChildComponent (main);
        GuideActions actions;
        actions.showStart = [this] { show (false); };
        actions.showSong = [this] { show (true); };
        actions.findSong = [this] { return isSongShown ? &main : nullptr; };
        guide = createQuickGuide (window, startPage, std::move (actions));
        guide->onFinished = [this] { finished = true; };
        window.addAndMakeVisible (*guide);
        guide->setBounds (window.getLocalBounds());
        guide->start();
    }

    void show (bool song)
    {
        isSongShown = song;
        startPage.setVisible (!song);
        main.setVisible (song);
    }

    bool isNextShown() const
    {
        const juce::Component& bubble = *guide->getChildComponent (0);
        for (const juce::Component* child : bubble.getChildren())
        {
            if (dynamic_cast<const PrimaryButton*> (child) != nullptr)
                return child->isVisible();
        }
        return false;
    }

    void goTo (const juce::String& title)
    {
        while (!finished && guide->getStep().title != title)
        {
            guide->next();
        }
        REQUIRE_FALSE (finished);
    }

    std::unique_ptr<Project> project = createDemoProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    juce::Component window;
    juce::TemporaryFile settingsFile{".settings"};
    juce::PropertiesFile settings{settingsFile.getFile(), juce::PropertiesFile::Options()};
    SongTabs tabs;
    StartPage startPage{settings};
    MainComponent main{*project, *engine};
    std::unique_ptr<GuideOverlay> guide;
    bool isSongShown = false;
    bool finished = false;
};

juce::ValueTree copyMusic (const Project& project)
{
    juce::ValueTree copy = project.getStateCopy();
    copy.removeChild (copy.getChildWithName (ids::UI_STATE), nullptr);
    copy.removeProperty (ids::currentPattern, nullptr);
    copy.removeProperty (ids::selectedChannel, nullptr);
    return copy;
}

} // namespace

TEST_CASE ("Every step of the guide points at something and fits the window", "[ui][guide]")
{
    LookAndFeelScope scope;
    setLanguage (GENERATE (Language::English, Language::German));
    GuideFixture fixture (1180, 700);
    const juce::ValueTree before = copyMusic (*fixture.project);
    int steps = 0;
    bool isVolumeKnown = false;
    while (!fixture.finished)
    {
        REQUIRE (++steps < 60);
        fixture.guide->skipAnimations();
        const GuideStep& step = fixture.guide->getStep();
        INFO (step.title);
        CHECK (step.title.isNotEmpty());
        CHECK (fixture.window.getLocalBounds().contains (fixture.guide->getBubbleArea()));
        const juce::Rectangle<int> area = step.getArea != nullptr ? step.getArea() : juce::Rectangle<int>();
        const bool isGreeting = steps == 1 || step.title == TRANS ("You are ready!");
        CHECK (area.isEmpty() == isGreeting);
        if (step.title == TRANS ("Be kind to your ears"))
        {
            isVolumeKnown = true;
        }
        if (isVolumeKnown && fixture.isSongShown)
        {
            REQUIRE (step.getFreeArea != nullptr);
            const juce::Point<int> knob = step.getFreeArea().getCentre();
            CHECK_FALSE (fixture.guide->getBubbleArea().intersects (step.getFreeArea()));
            CHECK_FALSE (fixture.guide->hitTest (knob.x, knob.y));
        }
        else
        {
            CHECK (step.getFreeArea == nullptr);
        }
        if (step.allowsClicks)
        {
            CHECK_FALSE (fixture.guide->getBubbleArea().intersects (area));
            const juce::Point<int> spot = (step.getClickArea != nullptr ? step.getClickArea() : area).getCentre();
            CHECK (area.contains (spot));
            CHECK_FALSE (fixture.guide->hitTest (spot.x, spot.y));
        }
        fixture.window.createComponentSnapshot (fixture.window.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        const int index = fixture.guide->getStepIndex();
        const bool hasTask = step.task.isNotEmpty();
        CHECK (fixture.guide->isWaitingForTask() == hasTask);
        CHECK (fixture.isNextShown() != hasTask);
        fixture.guide->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        if (hasTask)
        {
            CHECK (fixture.guide->getStepIndex() == index);
            fixture.guide->next();
        }
    }
    CHECK (steps > 15);
    CHECK (copyMusic (*fixture.project).isEquivalentTo (before));
}

TEST_CASE ("The guide lets you practise and takes it back", "[ui][guide]")
{
    LookAndFeelScope scope;
    GuideFixture fixture (1600, 900);
    const juce::ValueTree before = copyMusic (*fixture.project);

    fixture.goTo ("Nothing can go wrong");
    fixture.guide->skipAnimations();
    CHECK_FALSE (fixture.guide->getStep().isDone());
    fixture.guide->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
    CHECK (fixture.guide->getStep().isDone());
    CHECK (copyMusic (*fixture.project).isEquivalentTo (before));

    fixture.goTo ("The biggest time saver");
    fixture.guide->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
    fixture.guide->keyPressed (juce::KeyPress (getKeymap() == Keymap::Modern ? 'd' : 'b', juce::ModifierKeys::commandModifier, 0));
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK (copyMusic (*fixture.project).isEquivalentTo (before));

    fixture.guide->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    CHECK (fixture.finished);
}

TEST_CASE ("Pressing space twice finishes the listening step without an audio device", "[ui][guide]")
{
    LookAndFeelScope scope;
    GuideFixture fixture (1600, 900);
    fixture.goTo ("Listen first");
    const juce::KeyPress space (juce::KeyPress::spaceKey);
    fixture.guide->keyPressed (space);
    fixture.engine->stop();
    fixture.guide->keyPressed (space);
    fixture.engine->stop();
    CHECK (fixture.guide->getStep().isDone());
}

TEST_CASE ("The guide takes a clip out of the song and lets you place it again", "[ui][guide]")
{
    LookAndFeelScope scope;
    GuideFixture fixture (1600, 900);
    const juce::ValueTree before = copyMusic (*fixture.project);
    const size_t numClips = fixture.project->getClips().size();
    fixture.goTo ("Something is missing");
    CHECK (fixture.project->getClips().size() == numClips - 1);
    CHECK_FALSE (fixture.guide->getStep().isDone());
    const Pattern chords = fixture.project->getPatterns()[2];
    fixture.main.getContext().selectPattern (chords.getId());
    CHECK (fixture.guide->getStep().isDone());

    fixture.goTo ("Place the pattern");
    CHECK (fixture.project->getClips().size() == numClips - 1);
    CHECK_FALSE (fixture.guide->getStep().isDone());
    juce::UndoManager* undo = fixture.main.getContext().beginEdit ("Place clip");
    fixture.project->addClip ("pattern", chords.getId(), 2, 0, chords.getLengthTicks(), undo);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys::currentModifiers.withoutMouseButtons();
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK (copyMusic (*fixture.project).isEquivalentTo (before));

    fixture.goTo ("More room");
    Workspace& workspace = fixture.main.getWorkspace();
    CHECK_FALSE (fixture.guide->getStep().isDone());
    workspace.toggleFullscreen (PanelId::Playlist);
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK (workspace.isPanelFullscreen (PanelId::Playlist));
    CHECK_FALSE (fixture.guide->getStep().isDone());
    workspace.toggleFullscreen (PanelId::Playlist);
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK_FALSE (workspace.isPanelFullscreen (PanelId::Playlist));

    fixture.goTo ("A window of its own");
    CHECK_FALSE (fixture.guide->getStep().isDone());
    CHECK_FALSE (fixture.guide->getStep().hasOwnFrame());
    workspace.toggleFloating (PanelId::Playlist);
    CHECK (fixture.guide->getStep().hasOwnFrame());
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK (workspace.isPanelFloating (PanelId::Playlist));
    workspace.toggleFloating (PanelId::Playlist);
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK_FALSE (workspace.isPanelFloating (PanelId::Playlist));
}

TEST_CASE ("The guide lets you solo a sound while the beat plays", "[ui][guide]")
{
    LookAndFeelScope scope;
    GuideFixture fixture (1600, 900);
    const juce::ValueTree before = copyMusic (*fixture.project);
    UiContext& context = fixture.main.getContext();
    const juce::String clap = fixture.project->getChannels()[1].getId();
    fixture.goTo ("Hear one sound alone");
    CHECK (fixture.engine->getTransportState().playing);
    CHECK_FALSE (fixture.guide->getStep().isDone());
    context.toggleChannelSolo (clap);
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK_FALSE (context.isChannelHeard (fixture.project->getChannels()[0].getId()));
    CHECK_FALSE (fixture.guide->getStep().isDone());
    context.toggleChannelSolo (clap);
    CHECK (fixture.guide->getStep().isDone());
    context.toggleChannelSolo (clap);
    fixture.guide->next();
    CHECK_FALSE (fixture.engine->getTransportState().playing);
    CHECK (copyMusic (*fixture.project).isEquivalentTo (before));
}

TEST_CASE ("The volume chosen during the guide stays, whatever is taken back", "[ui][guide]")
{
    LookAndFeelScope scope;
    GuideFixture fixture (1600, 900);
    Toolbar& toolbar = fixture.main.getToolbar();
    ParameterSlider* volume = nullptr;
    for (juce::Component* child : toolbar.getChildren())
    {
        ParameterSlider* slider = dynamic_cast<ParameterSlider*> (child);
        volume = slider != nullptr && toolbar.getArea (Toolbar::Section::Volume).contains (slider->getBounds()) ? slider : volume;
    }
    REQUIRE (volume != nullptr);

    fixture.goTo ("Your first edit");
    UiContext& context = fixture.main.getContext();
    juce::UndoManager* undo = context.beginEdit ("Edit steps");
    context.getSelectedPattern()
        .getNoteList (fixture.project->getChannels()[0].getId(), true, undo)
        .addNote (kPpq / 4, kPpq / 4, 60, 0.8f, undo);
    fixture.guide->next();
    volume->setValue (0.25, juce::sendNotificationSync);
    CHECK (std::abs (fixture.project->getMasterVolume() - 0.25f) < 0.001f);
    fixture.project->getUndoManager().undo();
    CHECK (fixture.guide->getStep().isDone());
    fixture.guide->next();
    CHECK (std::abs (fixture.project->getMasterVolume() - 0.25f) < 0.001f);
}

TEST_CASE ("The guide shows the keys of the chosen keymap", "[ui][guide][keymap]")
{
    LookAndFeelScope scope;
    const Keymap before = getKeymap();
    const Keymap keymap = GENERATE (Keymap::Modern, Keymap::FlStudio);
    setKeymap (keymap);
    {
        GuideFixture fixture (1600, 900);
        Preferences preferences;
        preferences.keymap = keymap;
        fixture.main.setPreferences (preferences);
        fixture.goTo ("2. Channel rack");
        CHECK (fixture.guide->getStep().keys.front().keys == (keymap == Keymap::Modern ? "Ctrl+2" : "F6"));
        fixture.goTo ("The biggest time saver");
        CHECK (fixture.guide->getStep().keys.back().keys == (keymap == Keymap::Modern ? "Ctrl+D" : "Ctrl+B"));
        CHECK (fixture.guide->getStep().task.contains (getShortcutText (Shortcut::Duplicate, keymap)));
    }
    setKeymap (before);
}

TEST_CASE ("The first start stores what was chosen", "[ui][welcome]")
{
    LookAndFeelScope scope;
    WelcomeView welcome ({});
    std::optional<Preferences> stored;
    bool guideWanted = false;
    welcome.onFinished = [&stored, &guideWanted] (const Preferences& chosen, bool startsGuide)
    {
        stored = chosen;
        guideWanted = startsGuide;
    };
    welcome.setSize (1180, 700);
    welcome.chooseTheme (ThemeLibrary::kLightId);
    CHECK (scope.lookAndFeel.findColour (themePanel) == Theme::createLight().get (themePanel));
    welcome.next();
    CHECK (welcome.getPage() == WelcomeView::Page::Keys);
    welcome.chooseKeymap (Keymap::FlStudio);
    CHECK_FALSE (welcome.getPreferences().spacePauses);
    welcome.next();
    CHECK (welcome.getPage() == WelcomeView::Page::Reports);
    CHECK_FALSE (welcome.getPreferences().sendsCrashReports);
    const bool sendsReports = GENERATE (true, false);
    welcome.setSendsReports (sendsReports);
    welcome.next();
    CHECK (welcome.getPage() == WelcomeView::Page::Guide);
    CHECK_FALSE (stored.has_value());

    const bool startsGuide = GENERATE (true, false);
    welcome.keyPressed (juce::KeyPress (startsGuide ? juce::KeyPress::returnKey : juce::KeyPress::escapeKey));
    REQUIRE (stored.has_value());
    CHECK (stored->isSetUp);
    CHECK (stored->theme == ThemeLibrary::kLightId);
    CHECK (stored->keymap == Keymap::FlStudio);
    CHECK (guideWanted == startsGuide);
    CHECK (stored->canSendCrashReports() == sendsReports);
}

TEST_CASE ("The question after a crash starts without consent", "[ui][crash]")
{
    LookAndFeelScope scope;
    CrashQuestion::Answer given;
    int numAnswers = 0;
    CrashQuestion question (
        [&given, &numAnswers] (const CrashQuestion::Answer& answer)
        {
            given = answer;
            ++numAnswers;
        });
    CHECK_FALSE (question.getAlwaysBox().getToggleState());
    CHECK_FALSE (question.getNeverBox().getToggleState());

    SECTION ("sending once changes nothing else")
    {
        question.answer (true);
        CHECK (given.sends);
        CHECK_FALSE (given.alwaysSends);
        CHECK (given.asksAgain);
    }
    SECTION ("always sending makes the other choice pointless")
    {
        question.getNeverBox().setToggleState (true, juce::sendNotificationSync);
        question.getAlwaysBox().setToggleState (true, juce::sendNotificationSync);
        CHECK_FALSE (question.getNeverBox().isEnabled());
        CHECK_FALSE (question.getNeverBox().getToggleState());
        CHECK_FALSE (question.getRefuseButton().isEnabled());
        question.answer (true);
        CHECK (given.alwaysSends);
        CHECK (given.asksAgain);
    }
    SECTION ("the question can be switched off")
    {
        question.getNeverBox().setToggleState (true, juce::sendNotificationSync);
        question.answer (false);
        CHECK_FALSE (given.sends);
        CHECK_FALSE (given.alwaysSends);
        CHECK_FALSE (given.asksAgain);
    }
    question.answer (true);
    CHECK (numAnswers == 1);
}

TEST_CASE ("Earlier users are only asked about crash reports", "[ui][welcome]")
{
    LookAndFeelScope scope;
    WelcomeView welcome ({}, true);
    bool isFinished = false;
    welcome.onFinished = [&isFinished] (const Preferences& chosen, bool startsGuide)
    { isFinished = chosen.knowsCrashReports && !startsGuide; };
    welcome.setSize (1180, 700);
    welcome.back();
    CHECK (welcome.getPage() == WelcomeView::Page::Reports);
    welcome.next();
    CHECK (isFinished);
}

TEST_CASE ("The beat show swaps every column after it was played and ends with the original", "[ui][guide][rack]")
{
    BeatShow::Beat original{};
    original[0][0] = 0.8f;
    original[3][15] = 0.5f;
    BeatShow show (original);
    CHECK (show.advance (1.5, 1.0).empty());
    REQUIRE (show.getLooks (3, 15, 1.0).size() == 1);

    show.advance (8.0, 2.0);
    CHECK (show.getBeat()[1][4] > 0.0f);
    CHECK (show.getBeat()[1][12] == 0.0f);
    CHECK (show.getBeat()[3][15] == 0.5f);
    show.advance (17.0, 3.0);
    CHECK (show.getBeat()[1][12] > 0.0f);
    CHECK (show.getBeat()[3][15] == 0.0f);
    const BeatShow::Beat first = show.getBeat();
    show.advance (33.0, 4.0);
    CHECK (show.getBeat() == first);
    show.advance (50.0, 5.0);
    CHECK (show.getBeat() != first);

    show.finish (6.0);
    CHECK (show.getBeat() == original);
    CHECK (show.advance (90.0, 6.1).empty());
    CHECK_FALSE (show.isOver (6.1));
    CHECK (show.isOver (20.0));
    for (int row = 0; row < BeatShow::kNumRows; ++row)
    {
        for (int step = 0; step < BeatShow::kNumSteps; ++step)
        {
            const std::vector<BeatShow::Look> looks = show.getLooks (row, step, 20.0);
            const float expected = original[static_cast<size_t> (row)][static_cast<size_t> (step)];
            CHECK (looks.size() == (expected > 0.0f ? 1u : 0u));
            if (!looks.empty())
            {
                CHECK (looks.front().velocity == expected);
                CHECK (looks.front().scale == 1.0f);
                CHECK (looks.front().lift == 0.0f);
            }
        }
    }
}

TEST_CASE ("The beat show plays its beats and gives the pattern back", "[ui][guide][rack]")
{
    LookAndFeelScope scope;
    const std::unique_ptr<Project> project = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
    const juce::ValueTree before = copyMusic (*project);
    ChannelRack rack (context);
    rack.setSize (670, 340);
    context.setPlayMode (PlayMode::Pattern);
    rack.startBeatShow();
    REQUIRE (rack.isShowingBeats());
    context.togglePlay();
    for (const int step : {0, 6, 12, 15, 1, 4})
    {
        engine->setPositionTicks (step * kPpq / 4);
        rack.updateBeatShow();
        rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
    }
    CHECK_FALSE (copyMusic (*project).isEquivalentTo (before));
    Pattern drums = context.getSelectedPattern();
    const std::vector<Note> clap = drums.getNoteList (project->getChannels()[1].getId(), false, nullptr).getNotes();
    CHECK (clap.size() == 2);

    rack.finishBeatShow();
    CHECK (copyMusic (*project).isEquivalentTo (before));
    context.selectPattern (project->getPatterns().back().getId());
    rack.startBeatShow();
    CHECK_FALSE (rack.isShowingBeats());
}

TEST_CASE ("Closing the crash question means not sending", "[ui][crash]")
{
    LookAndFeelScope scope;
    for (const bool usesEscape : {false, true})
    {
        juce::Component centre;
        centre.setSize (800, 600);
        std::vector<CrashQuestion::Answer> answers;
        const std::unique_ptr<juce::DialogWindow> window =
            CrashQuestion::createWindow (centre, [&answers] (const CrashQuestion::Answer& answer) { answers.push_back (answer); });
        if (usesEscape)
        {
            juce::Component& pressed = *window;
            CHECK (pressed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
        }
        else
        {
            window->closeButtonPressed();
        }
        window->closeButtonPressed();
        REQUIRE (answers.size() == 1);
        CHECK_FALSE (answers.front().sends);
        CHECK_FALSE (answers.front().alwaysSends);
        CHECK (answers.front().asksAgain);
    }
}
