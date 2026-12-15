#include "ui/ObjectActions.h"

namespace syntra
{
namespace
{
    constexpr int kDeleteConfirmed = 1;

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
        if (context.showMessage == nullptr)
            return;

        context.showMessage (juce::MessageBoxOptions()
                                 .withIconType (juce::MessageBoxIconType::WarningIcon)
                                 .withTitle (title)
                                 .withMessage (message)
                                 .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), 0))
                                 .withButton (juce::MessageBoxButtonOptions (TRANS ("Delete"), kDeleteConfirmed)),
                             [onConfirmed = std::move (onConfirmed)] (int result)
                             {
                                 if (result == kDeleteConfirmed)
                                 {
                                     onConfirmed();
                                 }
                             });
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

void deleteChannel (UiContext& context, const juce::String& channelId)
{
    const juce::String next = findNeighbourId (context.project.getChannels(), channelId);
    const bool wasSelected = context.getSelectedChannel().isValid() && context.getSelectedChannel().getId() == channelId;
    if (wasSelected && next.isNotEmpty())
    {
        context.selectChannel (next);
    }
    context.project.removeChannel (channelId, context.beginEdit (TRANS ("Delete channel")));
}

void deletePattern (UiContext& context, const juce::String& patternId)
{
    juce::UndoManager* undo = context.beginEdit (TRANS ("Delete pattern"));
    juce::String next = findNeighbourId (context.project.getPatterns(), patternId);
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
} // namespace syntra
