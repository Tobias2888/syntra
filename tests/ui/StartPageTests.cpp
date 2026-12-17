#include "engine/ProcessorRegistry.h"
#include "io/AppSettings.h"
#include "io/ProjectFile.h"
#include "ui/ChangeTracker.h"
#include "ui/CoverImage.h"
#include "ui/DemoProject.h"
#include "ui/NameText.h"
#include "ui/SongOpener.h"
#include "ui/StartPage.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct LookAndFeelScope
{
    LookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); }
    ~LookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    SyntraLookAndFeel lookAndFeel;
};

struct TemporaryFolder
{
    TemporaryFolder()
        : folder (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-start-page-" + juce::Uuid().toString()))
    {
        folder.createDirectory();
    }
    ~TemporaryFolder() { folder.deleteRecursively(); }

    juce::File writeImage (const juce::String& name) const
    {
        juce::Image image (juce::Image::RGB, 900, 300, true, juce::SoftwareImageType());
        image.clear ({0, 0, 300, 300}, juce::Colours::red);
        image.clear ({300, 0, 300, 300}, juce::Colours::lime);
        image.clear ({600, 0, 300, 300}, juce::Colours::blue);
        juce::MemoryOutputStream data;
        juce::PNGImageFormat().writeImageToStream (image, data);
        const juce::File file = folder.getChildFile (name);
        file.replaceWithData (data.getData(), data.getDataSize());
        return file;
    }

    juce::File folder;
};
} // namespace

TEST_CASE ("A cover image is cropped to its centre and saved with the song", "[ui][cover]")
{
    const TemporaryFolder temporary;
    const std::unique_ptr<Project> project = createEmptyProject();
    const juce::File file = temporary.folder.getChildFile ("Song.snt");
    REQUIRE (io::saveProject (*project, file).wasOk());
    const ProjectPreview plain = loadProjectPreview (file, {});
    CHECK (plain.exists);
    CHECK (plain.cover.isNull());

    CHECK_FALSE (setCover (*project, file, nullptr));
    CHECK_FALSE (setCover (*project, temporary.folder.getChildFile ("missing.png"), nullptr));
    CHECK_FALSE (hasCover (*project));

    REQUIRE (setCover (*project, temporary.writeImage ("wide.png"), &project->getUndoManager()));
    REQUIRE (io::saveProject (*project, file).wasOk());
    const ProjectPreview preview = loadProjectPreview (file, {});
    REQUIRE (preview.cover.isValid());
    CHECK (preview.cover.getWidth() == preview.cover.getHeight());
    for (const int x : {8, preview.cover.getWidth() / 2, preview.cover.getWidth() - 8})
    {
        const juce::Colour colour = preview.cover.getPixelAt (x, preview.cover.getHeight() / 2);
        CHECK (colour.getGreen() > 200);
        CHECK (colour.getRed() < 60);
        CHECK (colour.getBlue() < 60);
    }

    juce::String error;
    const std::unique_ptr<Project> loaded = io::loadProject (file, error);
    REQUIRE (loaded != nullptr);
    CHECK (loadCover (*loaded).isValid());
    project->getUndoManager().undo();
    CHECK_FALSE (hasCover (*project));
}

TEST_CASE ("Previews survive missing and broken files", "[ui][cover]")
{
    const TemporaryFolder temporary;
    CHECK_FALSE (loadProjectPreview (temporary.folder.getChildFile ("gone.snt"), {}).exists);
    CHECK_FALSE (loadProjectPreview (temporary.folder, {}).exists);

    const juce::File broken = temporary.folder.getChildFile ("broken.snt");
    for (const char* text : {"", "not a project", "<COVER image=\"", "<COVER image=\"%%%\"/>", "<COVER image=\"AAAA\"/>"})
    {
        broken.replaceWithText (text);
        const ProjectPreview preview = loadProjectPreview (broken, {});
        CHECK (preview.exists);
        CHECK (preview.cover.isNull());
    }
}

TEST_CASE ("Groups keep their songs, colours and order", "[ui][library]")
{
    const TemporaryFolder temporary;
    const juce::File file = temporary.folder.getChildFile ("test.settings");
    juce::String limbo;
    juce::String lust;
    {
        AppSettings settings (file);
        settings.addRecentProject (temporary.folder.getChildFile ("Recent.snt"));
        ProjectLibrary library (settings.getProperties());
        limbo = library.addGroup ("Limbo");
        lust = library.addGroup ("Lust & <Love>");
        for (const char* song : {"/one.snt", "/two.snt", "/three.snt", "/one.snt"})
        {
            library.setInGroup (limbo, song, true);
        }
        library.setInGroup (lust, "/one.snt", true);
        library.moveSong (limbo, 2, 0);
        library.setGroupColour (lust, juce::Colours::red);
        library.moveGroup (1, 0);
        library.setInGroup ("unknown", "/one.snt", true);
        library.moveGroup (0, 7);
    }

    AppSettings settings (file);
    ProjectLibrary library (settings.getProperties());
    const std::vector<SongGroup> groups = library.getGroups();
    REQUIRE (groups.size() == 2);
    CHECK (groups[0].name == "Lust & <Love>");
    CHECK (groups[0].colour == juce::Colours::red);
    CHECK (groups[1].songs == juce::StringArray ({"/three.snt", "/one.snt", "/two.snt"}));
    CHECK (library.getRecents().size() == 1);

    library.setInGroup (limbo, "/two.snt", false);
    library.remove ("/one.snt");
    CHECK (library.getGroups()[0].songs.isEmpty());
    CHECK (library.getGroups()[1].songs == juce::StringArray ({"/three.snt"}));
    library.removeGroup (lust);
    library.renameGroup (limbo, "Limbo 2");
    REQUIRE (library.getGroups().size() == 1);
    CHECK (library.getGroups()[0].name == "Limbo 2");
}

TEST_CASE ("Old favorites become a group", "[ui][library]")
{
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    settings.getProperties().setValue ("favoriteProjects", "/one.snt\n/two.snt");
    settings.getProperties().setValue ("recentProjects", "/one.snt\n/three.snt");
    CHECK (ProjectLibrary (settings.getProperties()).getGroups().size() == 1);
    const ProjectLibrary library (settings.getProperties());
    REQUIRE (library.getGroups().size() == 1);
    CHECK (library.getGroups()[0].songs == juce::StringArray ({"/one.snt", "/two.snt"}));
    CHECK (library.getRecents() == juce::StringArray ({"/one.snt", "/three.snt"}));
}

TEST_CASE ("Groups have their own cover", "[ui][library][cover]")
{
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    ProjectLibrary library (settings.getProperties());
    const juce::String id = library.addGroup ("Album");
    CHECK (library.loadGroupCover (library.getGroups()[0]).isNull());
    CHECK_FALSE (library.setGroupCover (id, temporary.folder.getChildFile ("missing.png")));
    REQUIRE (library.setGroupCover (id, temporary.writeImage ("cover.png")));
    REQUIRE (library.setGroupCover (id, temporary.writeImage ("cover.png")));
    CHECK (library.loadGroupCover (library.getGroups()[0]).isValid());

    const juce::File covers = temporary.folder.getChildFile ("Group covers");
    CHECK (covers.getNumberOfChildFiles (juce::File::findFiles) == 1);
    library.removeGroupCover (id);
    CHECK (library.loadGroupCover (library.getGroups()[0]).isNull());
    CHECK (covers.getNumberOfChildFiles (juce::File::findFiles) == 0);
}

TEST_CASE ("The start page shows recent songs, groups and the songs of a group", "[ui][library]")
{
    const LookAndFeelScope look;
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    for (int i = 0; i < 3; ++i)
    {
        settings.addRecentProject (temporary.folder.getChildFile ("Song" + juce::String (i) + ".snt"));
    }
    ProjectLibrary library (settings.getProperties());
    const juce::String id = library.addGroup ("Limbo");
    library.addGroup ("Lust");
    library.setInGroup (id, "/one.snt", true);

    StartPage page (settings.getProperties());
    page.setSize (1200, 800);
    CHECK (page.getNumCards() == 3);
    page.showTab (StartPage::Tab::Groups);
    CHECK (page.getNumCards() == 2);
    page.showGroup (id);
    CHECK (page.getNumCards() == 1);
    CHECK (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
    library.removeGroup (id);
    page.refresh();
    CHECK (page.getNumCards() == 1);

    StartPage reopened (settings.getProperties());
    CHECK (reopened.getNumCards() == 1);
}

TEST_CASE ("Cards can be dragged into another order", "[ui][library]")
{
    CardGrid grid;
    std::vector<std::unique_ptr<CoverCard>> cards;
    for (int i = 0; i < 5; ++i)
    {
        cards.push_back (std::make_unique<CoverCard> (juce::String (i), CoverCard::Look()));
    }
    grid.setCards (std::move (cards), 4);
    grid.layout (CardGrid::kMargin * 2 + CoverCard::kCoverSize * 3 + 60);
    CHECK (grid.getCards()[3]->getY() > grid.getCards()[0]->getY());

    std::vector<std::pair<int, int>> moves;
    grid.onMove = [&moves] (int from, int to) { moves.emplace_back (from, to); };
    const juce::MouseInputSource mouse = juce::Desktop::getInstance().getMainMouseSource();
    const juce::Time now = juce::Time::getCurrentTime();
    const auto drag = [&] (int index, juce::Point<int> target)
    {
        CoverCard& card = *grid.getCards()[static_cast<size_t> (index)];
        const juce::Point<float> start (60.0f, 60.0f);
        const juce::Point<float> end = card.getLocalPoint (&grid, target).toFloat();
        const juce::MouseEvent event (mouse, end, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &card, &card, now,
                                      start, now, 1, true);
        card.mouseDrag (event);
        card.mouseUp (event);
    };
    drag (0, grid.getCards()[2]->getBounds().getCentre().translated (60, 0));
    drag (3, grid.getCards()[0]->getBounds().getCentre().translated (-60, 0));
    drag (1, grid.getCards()[1]->getBounds().getCentre());
    drag (4, grid.getCards()[0]->getBounds().getCentre());
    CHECK (moves == std::vector<std::pair<int, int>>{{0, 2}, {3, 0}});
}

TEST_CASE ("Long card titles use two lines at most", "[ui][library]")
{
    const LookAndFeelScope lookAndFeel;
    CoverCard::Look look;
    look.title = "Short";
    CoverCard card ("id", look);
    card.setSize (CoverCard::kCoverSize, CoverCard::kHeight);
    CHECK (card.getTitleLines() == juce::StringArray ("Short"));
    const int singleHeight = card.getTitleArea().getHeight();

    look.title = "Midnight drive through the city";
    card.setLook (look);
    CHECK (card.getTitleLines().size() == 2);
    CHECK (card.getTitleLines().joinIntoString (" ") == look.title);
    CHECK (card.getTitleArea().getHeight() == singleHeight * 2);
    CHECK (card.getTooltip().isEmpty());

    look.title = juce::String::repeatedString ("A", 200);
    card.setLook (look);
    CHECK (card.getTitleLines().size() == 2);
    CHECK (card.getTitleLines().joinIntoString ("") == look.title);
    CHECK (card.getTooltip().containsChar ('\n'));
    CHECK (card.getTooltip().removeCharacters ("\n") == look.title);
    card.setTooltip ("/songs/A.snt");
    CHECK (card.getTooltip() == "/songs/A.snt");

    look.title = {};
    card.setLook (look);
    CHECK (card.getTitleLines().size() == 1);
}

TEST_CASE ("Menus show long names and explain the ones they cut", "[ui][library]")
{
    const LookAndFeelScope look;
    const juce::String longName = "ULTRAKILL - a song with a long name that still has to be readable in the menu";
    CHECK (createNameItem (longName, nullptr).customComponent == nullptr);

    const juce::String hugeName = juce::String::repeatedString ("ULTRAKILL ", 40).trim();
    int opened = 0;
    const juce::PopupMenu::Item item = createNameItem (hugeName, [&opened] { ++opened; });
    CHECK (item.text == hugeName);
    REQUIRE (item.customComponent != nullptr);
    juce::TooltipClient* client = dynamic_cast<juce::TooltipClient*> (item.customComponent.get());
    REQUIRE (client != nullptr);
    CHECK (client->getTooltip() == hugeName);
    int width = 0;
    int height = 0;
    item.customComponent->getIdealSize (width, height);
    CHECK (width > 500);
    CHECK (width < 750);
    item.action();
    CHECK (opened == 1);
}

TEST_CASE ("Adding a group finishes naming the previous one", "[ui][library]")
{
    const LookAndFeelScope look;
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    StartPage page (settings.getProperties());
    page.setSize (1200, 800);
    page.showTab (StartPage::Tab::Groups);

    const std::function<CardGrid*(juce::Component&)> findGrid = [&findGrid] (juce::Component& parent) -> CardGrid*
    {
        for (juce::Component* child : parent.getChildren())
        {
            CardGrid* grid = dynamic_cast<CardGrid*> (child);
            if (grid == nullptr)
            {
                grid = findGrid (*child);
            }
            if (grid != nullptr)
                return grid;
        }

        return nullptr;
    };
    CardGrid* grid = findGrid (page);
    REQUIRE (grid != nullptr);
    const auto addGroup = [grid]
    {
        const std::function<void()> add = grid->getCards().back()->onOpen;
        add();
    };

    addGroup();
    CHECK (page.getNumCards() == 1);
    CHECK (grid->isBusy());
    for (juce::Component* child : grid->getChildren())
    {
        NameEditor* editor = dynamic_cast<NameEditor*> (child);
        if (editor != nullptr)
        {
            editor->setText ("Limbo", juce::dontSendNotification);
        }
    }

    addGroup();
    CHECK (page.getNumCards() == 2);
    CHECK (grid->isBusy());
    const std::vector<SongGroup> groups = ProjectLibrary (settings.getProperties()).getGroups();
    REQUIRE (groups.size() == 2);
    CHECK (groups[0].name == "Limbo");
    CHECK (grid->getCards()[0]->getLook().title == "Limbo");
}

TEST_CASE ("The start page opens existing songs only", "[ui][library]")
{
    const LookAndFeelScope look;
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    const juce::File song = temporary.folder.getChildFile ("Song.snt");
    REQUIRE (io::saveProject (*createEmptyProject(), song).wasOk());
    settings.addRecentProject (song);
    settings.addRecentProject (temporary.folder.getChildFile ("Deleted.snt"));

    StartPage page (settings.getProperties());
    page.setSize (1000, 700);
    CHECK (page.getNumCards() == 2);
    CHECK (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());

    juce::File opened;
    page.onOpenProject = [&opened] (const juce::File& file) { opened = file; };
    page.openProject (song.getFullPathName());
    CHECK (opened == song);

    int created = 0;
    page.onNew = [&created] { ++created; };
    CHECK (page.keyPressed (juce::KeyPress ('n', juce::ModifierKeys::commandModifier, 0)));
    CHECK (created == 1);
}

TEST_CASE ("The cover of a song shows that it is being opened", "[ui][library]")
{
    const LookAndFeelScope look;
    CoverCard::Look cover;
    cover.title = "Song";
    CoverCard card ("Song", cover);
    card.setSize (CoverCard::kCoverSize, CoverCard::kHeight);
    const juce::Point<int> centre (CoverCard::kCoverSize / 2, 8);
    const juce::Image usual = card.createComponentSnapshot (card.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
    cover.isLoading = true;
    card.setLook (cover);
    const juce::Image loading = card.createComponentSnapshot (card.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
    CHECK (loading.getPixelAt (centre.x, centre.y).getBrightness() < usual.getPixelAt (centre.x, centre.y).getBrightness());
}

TEST_CASE ("Songs are opened one after the other", "[ui][library]")
{
    const juce::File broken ("/songs/Broken.snt");
    const juce::File first ("/songs/First.snt");
    const juce::File second ("/songs/Second.snt");
    juce::StringArray events;
    SongOpener opener;
    opener.load = [&] (const juce::File& file) { return file == broken ? nullptr : createEmptyProject(); };
    opener.finish = [&] (std::unique_ptr<Project> project, const juce::File& file)
    { events.add ((project != nullptr ? "finish " : "empty ") + file.getFileNameWithoutExtension()); };
    opener.showLoading = [&] (const juce::File& file, const juce::String&) { events.add ("show " + file.getFileNameWithoutExtension()); };
    opener.open (broken);
    CHECK_FALSE (opener.isOpening());
    opener.open (first);
    opener.open (first);
    opener.open (second);
    CHECK (opener.isOpening());
    CHECK (events == juce::StringArray ("show First"));
    for (int i = 0; i < 100 && opener.isOpening(); ++i)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    CHECK (events == juce::StringArray ("show First", "finish First", "show ", "show Second", "finish Second", "show "));
}

TEST_CASE ("The unsaved star follows real changes only", "[ui][tabs]")
{
    const TemporaryFolder temporary;
    const std::unique_ptr<Project> project = createEmptyProject();
    project->addChannel ("Synth", makeBuiltinProcessorType ("synth"), nullptr);
    ChangeTracker changes (*project);
    int notifications = 0;
    changes.onChange = [&notifications] { ++notifications; };

    project->getUiState().setProperty ("anything", 1, nullptr);
    project->setSelectedChannel (project->getChannels().front().getId());
    CHECK_FALSE (changes.hasChanges());

    project->setBpm (99.0, nullptr);
    project->setBpm (98.0, nullptr);
    CHECK (changes.hasChanges());
    CHECK (notifications == 1);

    changes.markSaved();
    REQUIRE (setCover (*project, temporary.writeImage ("cover.png"), nullptr));
    CHECK (changes.hasChanges());
    changes.markSaved();
    removeCover (*project, nullptr);
    CHECK (changes.hasChanges());
}

TEST_CASE ("Saving the state of two effects does not count as a change", "[ui][tabs]")
{
    const std::unique_ptr<Project> project = createEmptyProject();
    ChangeTracker changes (*project);
    juce::ValueTree first (ids::SLOT);
    juce::ValueTree second (ids::SLOT);
    first.setProperty (ids::index, 0, nullptr);
    second.setProperty (ids::index, 1, nullptr);
    juce::ValueTree insert = project->getState().getChildWithName (ids::MIXER).getChild (0);
    REQUIRE (insert.isValid());
    insert.appendChild (first, nullptr);
    insert.appendChild (second, nullptr);
    changes.markSaved();

    first.setProperty (ids::processorState, "one", nullptr);
    second.setProperty (ids::processorState, "two", nullptr);
    CHECK_FALSE (changes.hasChanges());
    first.setProperty (ids::processorState, "three", nullptr);
    CHECK (changes.hasChanges());
}

TEST_CASE ("Song tabs shrink to fit and stay readable", "[ui][tabs]")
{
    const LookAndFeelScope look;
    SongTabs tabs;
    tabs.setSize (600, SongTabs::kHeight);
    std::vector<SongTabs::Item> items;
    for (int i = 0; i < 12; ++i)
    {
        items.push_back ({"Song " + juce::String (i), i % 2 == 0, {}});
    }
    tabs.setItems (items, 11);
    CHECK (tabs.getTabArea (11).getRight() <= tabs.getWidth());
    CHECK (tabs.getCloseArea (0).isEmpty());
    CHECK_FALSE (tabs.getCloseArea (11).isEmpty());

    std::vector<std::pair<int, int>> moves;
    tabs.onMove = [&moves] (int from, int to) { moves.emplace_back (from, to); };
    const juce::Point<float> start = tabs.getTabArea (11).getCentre().toFloat().translated (-12.0f, 0.0f);
    const juce::Point<float> end = tabs.getTabArea (9).getCentre().toFloat().translated (-12.0f, 0.0f);
    const juce::MouseInputSource mouse = juce::Desktop::getInstance().getMainMouseSource();
    const juce::Time now = juce::Time::getCurrentTime();
    const auto makeEvent = [&] (juce::Point<float> position, bool dragged)
    {
        return juce::MouseEvent (mouse, position, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tabs, &tabs, now,
                                 start, now, 1, dragged);
    };
    tabs.mouseDown (makeEvent (start, false));
    tabs.mouseDrag (makeEvent (end, true));
    tabs.mouseUp (makeEvent (end, true));
    CHECK (moves == std::vector<std::pair<int, int>>{{11, 9}});

    CHECK (tabs.createComponentSnapshot (tabs.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
}
