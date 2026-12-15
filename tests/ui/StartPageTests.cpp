#include "engine/ProcessorRegistry.h"
#include "io/AppSettings.h"
#include "io/ProjectFile.h"
#include "ui/ChangeTracker.h"
#include "ui/CoverImage.h"
#include "ui/DemoProject.h"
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
        : folder (juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("syntra-start-page", {}))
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

TEST_CASE ("Favorites move out of the recent songs and back", "[ui][library]")
{
    const TemporaryFolder temporary;
    AppSettings settings (temporary.folder.getChildFile ("test.settings"));
    const juce::File first = temporary.folder.getChildFile ("First.snt");
    const juce::File second = temporary.folder.getChildFile ("Second.snt");
    settings.addRecentProject (first);
    settings.addRecentProject (second);

    ProjectLibrary library (settings.getProperties());
    CHECK (library.getRecents() == juce::StringArray{second.getFullPathName(), first.getFullPathName()});
    library.setFavorite (first.getFullPathName(), true);
    library.setFavorite (first.getFullPathName(), true);
    CHECK (library.getFavorites() == juce::StringArray{first.getFullPathName()});
    CHECK (library.getRecents() == juce::StringArray{second.getFullPathName()});

    settings.addRecentProject (first);
    CHECK (library.getRecents() == juce::StringArray{second.getFullPathName()});

    for (int i = 0; i < 30; ++i)
    {
        settings.addRecentProject (temporary.folder.getChildFile ("Other" + juce::String (i) + ".snt"));
    }
    CHECK (library.isFavorite (first.getFullPathName()));
    library.setFavorite (first.getFullPathName(), false);
    CHECK (library.getFavorites().isEmpty());
    CHECK (library.getRecents().contains (first.getFullPathName()));

    library.setFavorite (first.getFullPathName(), true);
    library.remove (first.getFullPathName());
    CHECK_FALSE (library.isFavorite (first.getFullPathName()));
    CHECK_FALSE (library.getRecents().contains (first.getFullPathName()));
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
