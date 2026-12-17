#include "ui/FolderList.h"

#include "ui/Controls.h"
#include "ui/Cursors.h"
#include "ui/Preferences.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kButtonWidth = 170;
    constexpr int kButtonHeight = 28;
    constexpr int kGap = 6;
    constexpr int kGripWidth = 22;
    constexpr int kCrossWidth = 28;
    constexpr int kStatusWidth = 100;
    constexpr float kDotSize = 2.0f;
    constexpr float kDotDistance = 4.0f;
} // namespace

FolderList::FolderList (const juce::StringArray& initialFolders) : folders (initialFolders), addButton (TRANS ("Add folder") + "...")
{
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this] { chooseFolder(); };
    addAndMakeVisible (addButton);
    showStatus ({});
}

void FolderList::addFolder (const juce::String& folder)
{
    if (folder.isEmpty() || !folders.addIfNotAlreadyThere (folder))
        return;

    changed();
}

void FolderList::removeFolder (int index)
{
    if (!juce::isPositiveAndBelow (index, folders.size()))
        return;

    folders.remove (index);
    changed();
}

void FolderList::moveFolder (int index, int newIndex)
{
    if (index == newIndex || !juce::isPositiveAndBelow (index, folders.size()) || !juce::isPositiveAndBelow (newIndex, folders.size()))
        return;

    folders.move (index, newIndex);
    changed();
}

void FolderList::showStatus (const juce::File& newActiveFolder)
{
    activeFolder = newActiveFolder;
    available.clear();
    for (const juce::String& folder : folders)
    {
        available.push_back (Preferences::isFolderAvailable (juce::File (folder)));
    }
    repaint();
}

int FolderList::getNeededHeight() const { return folders.size() * kRowHeight + (folders.isEmpty() ? 0 : kGap) + kButtonHeight; }

juce::String FolderList::getTooltip()
{
    const juce::Point<int> position = getMouseXYRelative();
    return isOverCross (position) ? TRANS ("Remove from the list") : folders[findRow (position)];
}

void FolderList::paint (juce::Graphics& g)
{
    for (int i = 0; i < folders.size(); ++i)
    {
        paintRow (g, i);
    }

    if (insertion.has_value())
    {
        const float y = static_cast<float> (juce::jlimit (1, folders.size() * kRowHeight - 1, *insertion * kRowHeight));
        drawInsertionLine (g, {0.0f, y - 1.0f, static_cast<float> (getWidth()), 2.0f}, findColour (themeAccent));
    }
}

void FolderList::paintRow (juce::Graphics& g, int index) const
{
    const bool found = available[static_cast<size_t> (index)];
    const bool active = found && juce::File (folders[index]) == activeFolder;
    juce::Rectangle<int> area (0, index * kRowHeight, getWidth(), kRowHeight);
    g.setColour (findColour (themeControl).withAlpha (dragged == index ? 0.9f : (index % 2 == 0 ? 0.35f : 0.15f)));
    g.fillRect (area);

    const juce::Point<float> grip = area.removeFromLeft (kGripWidth).toFloat().getCentre();
    const juce::Rectangle<float> cross = area.removeFromRight (kCrossWidth).toFloat().withSizeKeepingCentre (9.0f, 9.0f);
    g.setColour (findColour (themeTextDim));
    for (int dot = 0; dot < 6; ++dot)
    {
        const juce::Point<float> offset ((static_cast<float> (dot % 2) - 0.5f) * kDotDistance,
                                         (static_cast<float> (dot / 2) - 1.0f) * kDotDistance);
        g.fillEllipse (juce::Rectangle<float> (kDotSize, kDotSize).withCentre (grip + offset));
    }
    g.drawLine ({cross.getTopLeft(), cross.getBottomRight()}, 1.5f);
    g.drawLine ({cross.getBottomLeft(), cross.getTopRight()}, 1.5f);

    g.setFont (juce::FontOptions (13.0f));
    if (active || !found)
    {
        g.setColour (findColour (active ? themeAccent : themeTextDim));
        g.drawText (active ? TRANS ("In use") : TRANS ("Not available"), area.removeFromRight (kStatusWidth),
                    juce::Justification::centredRight);
    }
    g.setColour (findColour (found ? themeText : themeTextDim));
    g.drawText (folders[index], area.withTrimmedRight (kGap), juce::Justification::centredLeft);
}

void FolderList::resized() { addButton.setBounds (0, getHeight() - kButtonHeight, kButtonWidth, kButtonHeight); }

int FolderList::findRow (juce::Point<int> position) const
{
    const bool inside = juce::isPositiveAndBelow (position.x, getWidth()) && juce::isPositiveAndBelow (position.y, folders.size() * kRowHeight);
    return inside ? position.y / kRowHeight : -1;
}

bool FolderList::isOverCross (juce::Point<int> position) const { return findRow (position) >= 0 && position.x >= getWidth() - kCrossWidth; }

void FolderList::mouseMove (const juce::MouseEvent& event)
{
    const bool overRow = findRow (event.getPosition()) >= 0;
    const juce::MouseCursor rowCursor = overRow ? getOpenHandCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor);
    setMouseCursor (isOverCross (event.getPosition()) ? juce::MouseCursor (juce::MouseCursor::PointingHandCursor) : rowCursor);
}

void FolderList::mouseDown (const juce::MouseEvent& event)
{
    const int row = findRow (event.getPosition());
    if (row < 0 || !event.mods.isLeftButtonDown() || isOverCross (event.getPosition()))
        return;

    dragged = row;
    setMouseCursor (getClosedHandCursor());
    repaint();
}

void FolderList::mouseDrag (const juce::MouseEvent& event)
{
    if (!dragged.has_value())
        return;

    const int target = juce::jlimit (0, folders.size(), juce::roundToInt (event.position.y / static_cast<float> (kRowHeight)));
    const bool moves = target != *dragged && target != *dragged + 1;
    insertion = moves ? std::optional<int> (target) : std::nullopt;
    repaint();
}

void FolderList::mouseUp (const juce::MouseEvent& event)
{
    const std::optional<int> source = std::exchange (dragged, std::nullopt);
    const std::optional<int> target = std::exchange (insertion, std::nullopt);
    mouseMove (event);
    repaint();

    if (source.has_value() && target.has_value())
    {
        moveFolder (*source, *target > *source ? *target - 1 : *target);
        return;
    }

    const juce::Point<int> start = event.getMouseDownPosition();
    const bool sameRow = findRow (start) == findRow (event.getPosition());
    if (event.mods.isLeftButtonDown() && sameRow && isOverCross (start) && isOverCross (event.getPosition()))
    {
        removeFolder (findRow (start));
    }
}

void FolderList::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose an alternative folder"), activeFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& result) { addFolder (result.getResult().getFullPathName()); });
}

void FolderList::changed()
{
    showStatus (activeFolder);
    juce::NullCheckedInvocation::invoke (onChanged, folders);
}
} // namespace syntra
