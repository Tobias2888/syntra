#include "ui/ThemeSettings.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace syntra
{
namespace
{
    constexpr int kColumns = 3;
    constexpr int kCardHeight = 108;
    constexpr int kGap = 12;
    constexpr int kRowHeight = 30;
    constexpr int kColourRowHeight = 28;
    constexpr int kHintHeight = 34;
    constexpr int kButtonWidth = 130;
    constexpr int kPickerWidth = 280;
    constexpr int kPickerHeight = 300;

    juce::String getColourTitle (ThemeColour id)
    {
        switch (id)
        {
        case themeBackground:
            return TRANS ("Window background");
        case themePanel:
            return TRANS ("Panels");
        case themePanelHeader:
            return TRANS ("Title bars and menus");
        case themeCanvas:
            return TRANS ("Editor background");
        case themeCanvasAlt:
            return TRANS ("Editor background, stripes");
        case themeGrid:
            return TRANS ("Grid lines");
        case themeGridStrong:
            return TRANS ("Strong grid lines");
        case themeControl:
            return TRANS ("Buttons and empty steps");
        case themeOutline:
            return TRANS ("Outlines");
        case themeText:
            return TRANS ("Text");
        case themeTextDim:
            return TRANS ("Secondary text");
        case themeAccent:
            return TRANS ("Main colour");
        case themeAccentText:
            return TRANS ("Text on the main colour");
        case themeMeter:
            return TRANS ("Volume meters");
        case themeMeterHigh:
            return TRANS ("Volume meters, loud");
        case themeWarning:
            return TRANS ("Warnings and recording");
        case themeColourEnd:
            break;
        }

        return {};
    }

    juce::String getThemeTitle (const ThemeLibrary::Entry& entry)
    {
        if (entry.id == ThemeLibrary::kDarkId)
            return TRANS ("Dark mode");
        if (entry.id == ThemeLibrary::kLightId)
            return TRANS ("Light mode");

        return entry.theme.getName();
    }
} // namespace

class ThemeSettings::ColourButton final : public juce::Button
{
public:
    explicit ColourButton (ThemeColour colourId) : Button (getColourTitle (colourId)), id (colourId)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    ThemeColour getColourId() const { return id; }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        juce::Rectangle<float> area = getLocalBounds().toFloat().reduced (1.0f, 2.0f);
        if (highlighted)
        {
            g.setColour (findColour (themeControl).withAlpha (0.5f));
            g.fillRoundedRectangle (area, 4.0f);
        }

        const juce::Rectangle<float> swatch = area.removeFromLeft (34.0f).reduced (3.0f);
        g.setColour (findColour (id));
        g.fillRoundedRectangle (swatch, 4.0f);
        g.setColour (findColour (highlighted ? themeAccent : themeOutline));
        g.drawRoundedRectangle (swatch, 4.0f, 1.2f);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (getName(), area.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
    }

private:
    ThemeColour id;
};

ThemeSettings::ThemeSettings (const juce::String& id, ThemeLibrary themes)
    : library (std::move (themes)), themeId (library.find (id).id), newButton (TRANS ("New theme")), deleteButton (TRANS ("Delete theme"))
{
    newButton.setTooltip (TRANS ("Makes a copy of the selected theme that you can change"));
    newButton.onClick = [this] { createTheme(); };
    deleteButton.onClick = [this] { deleteTheme(); };
    for (juce::TextButton* button : {&newButton, &deleteButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    const auto rename = [this] { renameTheme (nameEditor.getText()); };
    nameEditor.onReturnKey = rename;
    nameEditor.onFocusLost = rename;
    nameEditor.setIndents (8, 6);
    addAndMakeVisible (nameEditor);

    for (int colour = themeBackground; colour < themeColourEnd; ++colour)
    {
        std::unique_ptr<ColourButton> button = std::make_unique<ColourButton> (static_cast<ThemeColour> (colour));
        button->onClick = [this, pressed = button.get()] { openPicker (*pressed); };
        addAndMakeVisible (*button);
        colourButtons.push_back (std::move (button));
    }
    rebuildCards();
}

ThemeSettings::~ThemeSettings() { saveEdits(); }

void ThemeSettings::choose (const juce::String& id)
{
    saveEdits();
    themeId = library.find (id).id;
    refresh();
    showTheme (getEntry().theme);
    juce::NullCheckedInvocation::invoke (onChanged, themeId);
}

void ThemeSettings::createTheme()
{
    saveEdits();
    Theme theme = getEntry().theme;
    theme.setName (TRANS ("My theme"));
    themeId = library.add (theme);
    rebuildCards();
    juce::NullCheckedInvocation::invoke (onChanged, themeId);
}

void ThemeSettings::renameTheme (const juce::String& name)
{
    const ThemeLibrary::Entry& entry = getEntry();
    if (entry.isBuiltIn || name.trim().isEmpty() || entry.theme.getName() == name.trim())
        return;

    Theme theme = entry.theme;
    theme.setName (name.trim());
    edited (theme);
}

void ThemeSettings::deleteTheme()
{
    const ThemeLibrary::Entry& entry = getEntry();
    if (entry.isBuiltIn)
        return;

    const juce::String next = entry.theme.isLight() ? ThemeLibrary::kLightId : ThemeLibrary::kDarkId;
    hasUnsavedEdits = false;
    library.remove (juce::String (themeId));
    themeId = next;
    rebuildCards();
    showTheme (getEntry().theme);
    juce::NullCheckedInvocation::invoke (onChanged, themeId);
}

void ThemeSettings::changeColour (ThemeColour id, juce::Colour colour)
{
    if (getEntry().theme.get (id) == colour)
        return;
    if (getEntry().isBuiltIn)
    {
        createTheme();
    }

    Theme theme = getEntry().theme;
    theme.set (id, colour);
    edited (theme);
    showTheme (theme);
}

void ThemeSettings::edited (const Theme& theme)
{
    library.update (themeId, theme);
    hasUnsavedEdits = true;
    saveTimer.startTimer (kSaveDelayMs);
    refresh();
}

void ThemeSettings::saveEdits()
{
    saveTimer.stopTimer();
    if (std::exchange (hasUnsavedEdits, false))
    {
        library.store (themeId, getEntry().theme);
    }
}

void ThemeSettings::openPicker (ColourButton& button)
{
    pickedColour = button.getColourId();
    std::unique_ptr<juce::ColourSelector> selector = std::make_unique<juce::ColourSelector> (
        juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showColourspace);
    selector->setName (button.getName());
    selector->setCurrentColour (getEntry().theme.get (pickedColour), juce::dontSendNotification);
    selector->addChangeListener (this);
    selector->setSize (kPickerWidth, kPickerHeight);
    picker.show (button, button.getLocalBounds().withWidth (34), std::move (selector));
}

void ThemeSettings::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    const juce::ColourSelector* selector = dynamic_cast<juce::ColourSelector*> (source);
    if (selector != nullptr)
    {
        changeColour (pickedColour, selector->getCurrentColour().withAlpha (1.0f));
    }
}

void ThemeSettings::rebuildCards()
{
    cards.clear();
    for (const ThemeLibrary::Entry& entry : library.getEntries())
    {
        std::unique_ptr<ThemeCard> card = std::make_unique<ThemeCard> (getThemeTitle (entry), entry.theme);
        card->onClick = [this, id = entry.id] { choose (id); };
        addAndMakeVisible (*card);
        cards.push_back (std::move (card));
    }
    refresh();
    resized();
    juce::NullCheckedInvocation::invoke (onHeightChanged);
}

void ThemeSettings::refresh()
{
    const std::vector<ThemeLibrary::Entry>& entries = library.getEntries();
    for (size_t i = 0; i < cards.size(); ++i)
    {
        cards[i]->setTheme (entries[i].theme);
        cards[i]->setTitle (getThemeTitle (entries[i]));
        cards[i]->setToggleState (entries[i].id == themeId, juce::dontSendNotification);
    }

    const ThemeLibrary::Entry& entry = getEntry();
    if (!nameEditor.hasKeyboardFocus (true))
    {
        nameEditor.setText (getThemeTitle (entry), juce::dontSendNotification);
    }
    nameEditor.setEnabled (!entry.isBuiltIn);
    deleteButton.setEnabled (!entry.isBuiltIn);
    repaint();
}

int ThemeSettings::getCardsHeight() const
{
    const int rows = (static_cast<int> (cards.size()) + kColumns - 1) / kColumns;
    return rows * (kCardHeight + ThemeCard::kLabelHeight + kGap);
}

int ThemeSettings::getNeededHeight() const
{
    const int colourRows = (static_cast<int> (colourButtons.size()) + 1) / 2;
    return getCardsHeight() + kRowHeight + kHintHeight + colourRows * kColourRowHeight;
}

void ThemeSettings::paint (juce::Graphics& g)
{
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    const juce::Rectangle<int> hint (0, getCardsHeight() + kRowHeight, getWidth(), kHintHeight);
    g.drawText (getEntry().isBuiltIn ? TRANS ("Click a colour to change it. This makes your own copy of the theme.")
                                     : TRANS ("Click a colour to change it."),
                hint, juce::Justification::centredLeft);
}

void ThemeSettings::lookAndFeelChanged() { nameEditor.applyColourToAllText (findColour (juce::TextEditor::textColourId)); }

void ThemeSettings::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> grid = area.removeFromTop (getCardsHeight());
    const int cardWidth = (grid.getWidth() - kGap * (kColumns - 1)) / kColumns;
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const int column = static_cast<int> (i) % kColumns;
        const int row = static_cast<int> (i) / kColumns;
        const int height = kCardHeight + ThemeCard::kLabelHeight;
        cards[i]->setBounds (grid.getX() + column * (cardWidth + kGap), grid.getY() + row * (height + kGap), cardWidth, height);
    }

    juce::Rectangle<int> row = area.removeFromTop (kRowHeight);
    deleteButton.setBounds (row.removeFromRight (kButtonWidth));
    row.removeFromRight (8);
    newButton.setBounds (row.removeFromRight (kButtonWidth));
    row.removeFromRight (8);
    nameEditor.setBounds (row);

    area.removeFromTop (kHintHeight);
    const int rows = (static_cast<int> (colourButtons.size()) + 1) / 2;
    const int columnWidth = area.getWidth() / 2;
    for (size_t i = 0; i < colourButtons.size(); ++i)
    {
        const int index = static_cast<int> (i);
        colourButtons[i]->setBounds (area.getX() + index / rows * columnWidth, area.getY() + index % rows * kColourRowHeight, columnWidth,
                                     kColourRowHeight);
    }
}
} // namespace syntra
