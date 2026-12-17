#include "ui/NameText.h"

namespace syntra
{
namespace
{
    constexpr float kMaxMenuNameWidth = 640.0f;
    constexpr float kMaxTooltipWordWidth = 370.0f;
    constexpr int kTooltipDelayMs = 600;

    class HintedItem final : public juce::PopupMenu::CustomComponent, public juce::TooltipClient
    {
    public:
        HintedItem (const juce::String& itemName, const juce::String& itemHint) : shownName (itemName), hint (itemHint)
        {
            setPaintingIsUnclipped (true);
        }

        juce::String getTooltip() override { return hint; }

        void getIdealSize (int& width, int& height) override
        {
            const juce::PopupMenu::Item* entry = getItem();
            const juce::String shortcut = entry != nullptr ? entry->shortcutKeyDescription : juce::String();
            getLookAndFeel().getIdealPopupMenuItemSize (shortcut.isEmpty() ? shownName : shownName + "   " + shortcut, false, 0, width, height);
        }

        void paint (juce::Graphics& g) override
        {
            const juce::PopupMenu::Item* entry = getItem();
            if (entry == nullptr)
                return;

            const juce::Rectangle<int> area = getLocalBounds().expanded (getLookAndFeel().getPopupMenuBorderSize(), 0);
            getLookAndFeel().drawPopupMenuItem (g, area, false, entry->isEnabled, isItemHighlighted(), entry->isTicked, false, shownName,
                                                entry->shortcutKeyDescription,
                                                nullptr, entry->colour.isTransparent() ? nullptr : &entry->colour);
        }

    private:
        class Tooltip final : public juce::TooltipWindow
        {
        public:
            explicit Tooltip (juce::Component& itemToDescribe) : TooltipWindow (nullptr, kTooltipDelayMs), item (itemToDescribe) {}

            juce::String getTipFor (juce::Component& component) override
            {
                return &component == &item ? TooltipWindow::getTipFor (component) : juce::String();
            }

        private:
            juce::Component& item;
        };

        juce::String shownName;
        juce::String hint;
        Tooltip tooltip{*this};
    };
} // namespace

int countFittingCharacters (const juce::Font& font, const juce::String& text, float width)
{
    int fitting = 0;
    int tooLong = text.length() + 1;
    while (tooLong - fitting > 1)
    {
        const int middle = (fitting + tooLong) / 2;
        if (juce::GlyphArrangement::getStringWidth (font, text.substring (0, middle).trimEnd()) <= width)
        {
            fitting = middle;
        }
        else
        {
            tooLong = middle;
        }
    }

    return fitting;
}

juce::String shortenToFit (const juce::Font& font, const juce::String& text, float width)
{
    if (countFittingCharacters (font, text, width) >= text.length())
        return text;

    const juce::String dots = juce::String::charToString (0x2026);
    const float available = width - juce::GlyphArrangement::getStringWidth (font, dots);
    return text.substring (0, countFittingCharacters (font, text, available)).trimEnd() + dots;
}

juce::String createNameTooltip (const juce::String& name)
{
    const juce::Font font (juce::FontOptions (13.0f, juce::Font::bold));
    juce::StringArray words = juce::StringArray::fromTokens (name, " ", "");
    for (juce::String& word : words)
    {
        juce::StringArray parts;
        int fitting = countFittingCharacters (font, word, kMaxTooltipWordWidth);
        while (fitting > 0 && fitting < word.length())
        {
            parts.add (word.substring (0, fitting));
            word = word.substring (fitting);
            fitting = countFittingCharacters (font, word, kMaxTooltipWordWidth);
        }
        parts.add (word);
        word = parts.joinIntoString ("\n");
    }

    return words.joinIntoString (" ");
}

juce::PopupMenu::Item createMenuItem (const juce::String& name, const juce::String& shortcut, const juce::String& hint)
{
    juce::PopupMenu::Item item (name);
    item.shortcutKeyDescription = shortcut;
    if (hint.isNotEmpty())
    {
        item.setCustomComponent (*new HintedItem (name, hint));
    }

    return item;
}

juce::PopupMenu::Item createNameItem (const juce::String& name, std::function<void()> action)
{
    juce::PopupMenu::Item item (name);
    item.setAction (std::move (action));
    const juce::String shortName = shortenToFit (juce::LookAndFeel::getDefaultLookAndFeel().getPopupMenuFont(), name, kMaxMenuNameWidth);
    if (shortName != name)
    {
        item.setCustomComponent (*new HintedItem (shortName, createNameTooltip (name)));
    }

    return item;
}
} // namespace syntra
