#include "engine/Engine.h"
#include "ui/DemoProject.h"
#include "ui/Theme.h"
#include "ui/TimeSignature.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

TEST_CASE ("Changing the time signature adapts empty patterns and is one undo step", "[ui][signature]")
{
    registerCoreBuiltins();
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel channel = project->addChannel ("Tone", "builtin:testtone", nullptr);
    Pattern empty = project->getCurrentPattern();
    empty.setLengthTicks (2 * 3840, nullptr);
    Pattern filled = project->addPattern ("Filled", nullptr);
    filled.setLengthTicks (3840, nullptr);
    filled.getNoteList (channel.getId(), true, nullptr).addNote (0, 240, 60, 1.0f, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    UiContext context (*project, engine);

    changeTimeSignature (context, 6, 8);
    CHECK (formatTimeSignature (*project) == "6/8");
    CHECK (context.getBarTicks() == 2880);
    CHECK (empty.getLengthTicks() == 2 * 2880);
    CHECK (filled.getLengthTicks() == 3840);
    CHECK (getStepsPerGroup (*project) == 6);

    project->getUndoManager().undo();
    CHECK (formatTimeSignature (*project) == "4/4");
    CHECK (empty.getLengthTicks() == 2 * 3840);
    CHECK (getStepsPerGroup (*project) == 4);
}

TEST_CASE ("The time signature menu ticks the current one", "[ui][signature]")
{
    registerCoreBuiltins();
    const std::unique_ptr<Project> project = createDemoProject();
    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    UiContext context (*project, engine);
    changeTimeSignature (context, 3, 4);
    const juce::PopupMenu menu = createTimeSignatureMenu (context);
    juce::StringArray ticked;
    for (juce::PopupMenu::MenuItemIterator item (menu); item.next();)
    {
        if (item.getItem().isTicked)
        {
            ticked.add (item.getItem().text);
        }
    }
    CHECK (ticked == juce::StringArray{"3/4"});
}

TEST_CASE ("Grid lines start again at every bar", "[ui][signature]")
{
    struct Canvas final : juce::Component
    {
    } canvas;
    canvas.setColour (themeGridStrong, juce::Colours::white);
    canvas.setColour (themeGrid, juce::Colours::white);
    TimeGrid grid;
    grid.beatTicks = 960;
    grid.barTicks = 2400;
    grid.snapTicks = 960;
    grid.pixelsPerTick = 1.0 / 60.0;
    grid.scrollTick = 0;
    juce::Image image (juce::Image::ARGB, 100, 4, true, juce::SoftwareImageType());
    juce::Graphics g (image);
    grid.drawLines (g, image.getBounds(), canvas);
    juce::Array<int> lines;
    for (int x = 0; x < image.getWidth(); ++x)
    {
        if (image.getPixelAt (x, 1).getAlpha() > 0)
        {
            lines.add (x);
        }
    }
    CHECK (lines == juce::Array<int>{0, 16, 32, 40, 56, 72, 80, 96});
}
