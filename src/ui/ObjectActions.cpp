#include "ui/ObjectActions.h"

#include "io/ProjectFile.h"
#include "notation/SheetConversion.h"
#include "ui/ChannelActions.h"

namespace syntra
{
namespace
{
    constexpr int kDeleteConfirmed = 1;
    constexpr int kConvertChosen = 1;
    constexpr int kSheetBars = 4;

    template <typename Item> juce::String findNeighbourId (const std::vector<Item>& items, const juce::String& id)
    {
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].getId() == id && items.size() > 1)
                return items[i + 1 < items.size() ? i + 1 : i - 1].getId();
        }

        return {};
    }

    void confirm (UiContext& context, const juce::String& title, const juce::String& message, std::function<void()> onConfirmed)
    {
        if (!context.asksBeforeDeleting)
        {
            onConfirmed();
            return;
        }
        if (context.showMessage == nullptr)
            return;

        context.showMessage (
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::WarningIcon)
                .withTitle (title)
                .withMessage (message)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), 0).withRole (juce::MessageBoxButtonRole::cancel))
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Delete"), kDeleteConfirmed).withPreferredAction()),
            [onConfirmed = std::move (onConfirmed)] (int result)
            {
                if (result == kDeleteConfirmed)
                {
                    onConfirmed();
                }
            });
    }

    juce::String describeConversion (const Project& project, const Pattern& pattern)
    {
        if (pattern.isSheetMusic())
            return TRANS ("Every note stays exactly as it sounds now. In the piano roll you can then place notes anywhere, which sheet "
                          "music cannot show.");

        const SheetConversion conversion = previewSheetConversion (project, pattern);
        juce::StringArray lines{TRANS ("Sheet music only knows certain note lengths and positions, down to 32nd notes and triplets. Notes "
                                       "in between are moved to the closest one.")};
        lines.add (TRANS ("Notes that change: %1 of %2.")
                       .replace ("%1", juce::String (conversion.numMoved))
                       .replace ("%2", juce::String (conversion.numNotes)));
        if (conversion.numSlides > 0)
        {
            lines.add (TRANS ("Slides that become normal notes: %1.").replace ("%1", juce::String (conversion.numSlides)));
        }
        if (conversion.numDetuned > 0)
        {
            lines.add (TRANS ("Notes that lose their fine tuning: %1.").replace ("%1", juce::String (conversion.numDetuned)));
        }
        lines.add (TRANS ("You can undo this. Going back to the piano roll later does not bring back the old timing."));
        return lines.joinIntoString ("\n\n");
    }

    juce::String createQuestion (const juce::String& name, const juce::String& details)
    {
        const juce::String question = TRANS ("Are you sure you want to delete \"%1\"?").replace ("%1", name);
        return question + "\n" + (details.isEmpty() ? juce::String() : details + "\n");
    }

    int countPatternsWithNotes (const Project& project, const juce::String& channelId)
    {
        int count = 0;
        for (Pattern pattern : project.getPatterns())
        {
            const NoteList list = pattern.getNoteList (channelId, false, nullptr);
            count += list.isValid() && !list.getNotes().empty() ? 1 : 0;
        }

        return count;
    }

    int countClips (const Project& project, const juce::String& patternId)
    {
        const std::vector<Clip> clips = project.getClips();
        return static_cast<int> (std::count_if (clips.begin(), clips.end(), [&patternId] (const Clip& clip)
                                                { return clip.getKind() == "pattern" && clip.getRefId() == patternId; }));
    }

    void selectNeighbour (UiContext& context, const juce::String& channelId)
    {
        const Channel selected = context.getSelectedChannel();
        const juce::String shown = findNeighbourId (getPatternChannels (context.project, context.getSelectedPattern()), channelId);
        const juce::String next = shown.isNotEmpty() ? shown : findNeighbourId (context.project.getChannels(), channelId);
        if (selected.isValid() && selected.getId() == channelId && next.isNotEmpty())
        {
            context.selectChannel (next);
        }
    }
} // namespace

juce::PopupMenu createColourMenu (const std::vector<juce::uint32>& colours, const std::function<void (juce::Colour)>& onChoose)
{
    juce::PopupMenu menu;
    for (const juce::uint32 argb : colours)
    {
        juce::PopupMenu::Item item (" ");
        std::unique_ptr<juce::DrawableRectangle> swatch = std::make_unique<juce::DrawableRectangle>();
        swatch->setRectangle (juce::Rectangle<float> (40.0f, 16.0f));
        swatch->setCornerSize ({3.0f, 3.0f});
        swatch->setFill (juce::Colour (argb));
        item.setImage (std::move (swatch));
        item.setAction ([onChoose, argb] { onChoose (juce::Colour (argb)); });
        menu.addItem (std::move (item));
    }

    return menu;
}

void removeChannelFromPattern (UiContext& context, const juce::String& channelId)
{
    const Pattern pattern = context.getSelectedPattern();
    if (!isInOtherPattern (context.project, pattern, channelId))
    {
        deleteChannel (context, channelId);
        return;
    }

    selectNeighbour (context, channelId);
    removeFromPattern (pattern, channelId, context.beginEdit (TRANS ("Remove from this pattern")));
}

void makeChannelUnique (UiContext& context, const juce::String& channelId)
{
    const Pattern pattern = context.getSelectedPattern();
    const Channel channel = context.project.findChannel (channelId);
    if (!channel.isValid() || !isInPattern (pattern, channelId) || !isInOtherPattern (context.project, pattern, channelId))
        return;

    juce::UndoManager* undo = context.beginEdit (TRANS ("Make unique"));
    io::storeProcessorStates (context.project, context.engine);
    const Channel copy = cloneChannel (context.project, channel, undo);
    copyToPattern (pattern, channelId, pattern, copy.getId(), undo);
    removeFromPattern (pattern, channelId, undo);
    context.selectChannel (copy.getId());
}

void deleteChannel (UiContext& context, const juce::String& channelId)
{
    selectNeighbour (context, channelId);
    context.project.removeChannel (channelId, context.beginEdit (TRANS ("Delete channel")));
}

void deletePattern (UiContext& context, const juce::String& patternId)
{
    juce::UndoManager* undo = context.beginEdit (TRANS ("Delete pattern"));
    juce::String next = findNeighbourId (getListedPatterns (context.project), patternId);
    if (next.isEmpty())
    {
        next = context.project.addPattern (TRANS ("Pattern") + " 1", undo).getId();
    }
    if (context.getSelectedPattern().getId() == patternId)
    {
        context.selectPattern (next);
    }
    context.project.removePattern (patternId, undo);
}

void askToDeleteChannel (UiContext& context, const juce::String& channelId, std::function<void()> beforeDelete)
{
    const Channel channel = context.project.findChannel (channelId);
    if (!channel.isValid())
        return;

    const int patterns = countPatternsWithNotes (context.project, channelId);
    const juce::String details =
        patterns == 0
            ? juce::String()
            : TRANS ("Its notes are deleted too. Patterns with notes of this channel: %1.").replace ("%1", juce::String (patterns));
    confirm (context, TRANS ("Delete channel"), createQuestion (channel.getName(), details),
             [&context, channelId, beforeDelete = std::move (beforeDelete)]
             {
                 juce::NullCheckedInvocation::invoke (beforeDelete);
                 deleteChannel (context, channelId);
             });
}

void askToRemoveChannel (UiContext& context, const juce::String& channelId, std::function<void()> beforeRemove)
{
    if (!isInOtherPattern (context.project, context.getSelectedPattern(), channelId))
    {
        askToDeleteChannel (context, channelId, std::move (beforeRemove));
        return;
    }

    const juce::String name = context.project.findChannel (channelId).getName();
    confirm (context, TRANS ("Remove from this pattern"),
             TRANS ("Are you sure you want to remove \"%1\" from this pattern? Other patterns keep it.").replace ("%1", name) + "\n",
             [&context, channelId, beforeRemove = std::move (beforeRemove)]
             {
                 juce::NullCheckedInvocation::invoke (beforeRemove);
                 removeChannelFromPattern (context, channelId);
             });
}

void askToDeletePattern (UiContext& context, const juce::String& patternId, std::function<void()> beforeDelete)
{
    const Pattern pattern = context.project.findPattern (patternId);
    if (!pattern.isValid())
        return;

    const int clips = countClips (context.project, patternId);
    const juce::String details =
        clips == 0 ? juce::String()
                   : TRANS ("It is also removed from the playlist. Clips that use this pattern: %1.").replace ("%1", juce::String (clips));
    confirm (context, TRANS ("Delete pattern"), createQuestion (pattern.getName(), details),
             [&context, patternId, beforeDelete = std::move (beforeDelete)]
             {
                 juce::NullCheckedInvocation::invoke (beforeDelete);
                 deletePattern (context, patternId);
             });
}

Pattern createPattern (UiContext& context, bool isSheetMusic)
{
    const size_t count = getListedPatterns (context.project).size();
    juce::UndoManager* undo = context.beginEdit (TRANS ("Add pattern"));
    Pattern pattern = context.project.addPattern (TRANS ("Pattern") + " " + juce::String (static_cast<int> (count) + 1), undo);
    pattern.setColour (juce::Colour (kPatternColours[count % kPatternColours.size()]), undo);
    pattern.setLengthTicks (context.getBarTicks() * (isSheetMusic ? kSheetBars : 1), undo);
    if (isSheetMusic)
    {
        pattern.setSheetMusic (true, undo);
    }
    context.selectPattern (pattern.getId());
    return pattern;
}

juce::String getConversionName (const Pattern& pattern)
{
    return pattern.isSheetMusic() ? TRANS ("Convert to piano roll...") : TRANS ("Convert to sheet music...");
}

void convertPattern (UiContext& context, const juce::String& patternId)
{
    const Pattern pattern = context.project.findPattern (patternId);
    if (!pattern.isValid())
        return;

    context.stop();
    if (pattern.isSheetMusic())
    {
        convertToPianoRoll (pattern, context.beginEdit (TRANS ("Convert to piano roll")));
    }
    else
    {
        convertToSheet (context.project, pattern, context.beginEdit (TRANS ("Convert to sheet music")));
    }
    context.selectPattern (patternId);
    juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
}

void askToConvertPattern (UiContext& context, const juce::String& patternId)
{
    const Pattern pattern = context.project.findPattern (patternId);
    if (!pattern.isValid())
        return;

    const std::vector<NoteList> lists = pattern.getNoteLists();
    if (std::ranges::all_of (lists, [] (const NoteList& list) { return list.getNotes().empty(); }))
    {
        convertPattern (context, patternId);
        return;
    }
    if (context.showMessage == nullptr)
        return;

    const juce::String title =
        pattern.isSheetMusic() ? TRANS ("Convert \"%1\" to the piano roll?") : TRANS ("Convert \"%1\" to sheet music?");
    context.showMessage (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (title.replace ("%1", pattern.getName()))
            .withMessage (describeConversion (context.project, pattern))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Convert"), kConvertChosen).withPreferredAction())
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), 0).withRole (juce::MessageBoxButtonRole::cancel)),
        [target = juce::WeakReference<UiContext> (&context), patternId] (int result)
        {
            if (target != nullptr && result == kConvertChosen)
            {
                convertPattern (*target, patternId);
            }
        });
}
} // namespace syntra
