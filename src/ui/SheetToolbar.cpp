#include "ui/SheetToolbar.h"

namespace syntra
{
namespace
{
    constexpr int kRowHeight = 36;
    constexpr int kButtonSize = 26;
    constexpr int kGap = 10;
    constexpr int kKeyWidth = 148;
    constexpr int kClefWidth = 116;
    constexpr int kLowestFifths = -7;
    constexpr int kNumKeys = 15;
    constexpr float kZoomStep = 1.2f;

    const std::vector<std::pair<const char*, juce::String>>& getClefs()
    {
        static const std::vector<std::pair<const char*, juce::String>> clefs{{"treble", "Treble clef"},
                                                                             {"bass", "Bass clef"},
                                                                             {"grand", "Piano (two staves)"},
                                                                             {"alto", "Alto clef"},
                                                                             {"tenor", "Tenor clef"},
                                                                             {"percussion", "Drums"}};
        return clefs;
    }

    juce::StringArray getClefNames()
    {
        return {TRANS ("Treble clef"), TRANS ("Bass clef"), TRANS ("Piano (two staves)"),
                TRANS ("Alto clef"),   TRANS ("Tenor clef"), TRANS ("Drums")};
    }

    juce::StringArray getKeyNames()
    {
        return {TRANS ("C flat major / A flat minor"), TRANS ("G flat major / E flat minor"), TRANS ("D flat major / B flat minor"),
                TRANS ("A flat major / F minor"),      TRANS ("E flat major / C minor"),      TRANS ("B flat major / G minor"),
                TRANS ("F major / D minor"),           TRANS ("C major / A minor"),           TRANS ("G major / E minor"),
                TRANS ("D major / B minor"),           TRANS ("A major / F sharp minor"),     TRANS ("E major / C sharp minor"),
                TRANS ("B major / G sharp minor"),     TRANS ("F sharp major / D sharp minor"), TRANS ("C sharp major / A sharp minor")};
    }

    juce::Path createText (const juce::String& text)
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)), text, 0.0f, 0.0f);
        juce::Path path;
        glyphs.createPath (path);
        return path;
    }

    juce::Path createTie()
    {
        juce::Path path;
        path.addEllipse (0.0f, 6.0f, 7.0f, 5.0f);
        path.addEllipse (17.0f, 6.0f, 7.0f, 5.0f);
        path.startNewSubPath (4.0f, 13.0f);
        path.quadraticTo (12.0f, 20.0f, 20.0f, 13.0f);
        path.quadraticTo (12.0f, 17.0f, 4.0f, 13.0f);
        path.closeSubPath();
        return path;
    }
} // namespace

class SheetToolbar::SymbolButton final : public juce::Button
{
public:
    SymbolButton (juce::Path shape, const juce::String& tooltip) : Button (tooltip), symbol (std::move (shape))
    {
        setTooltip (tooltip);
        setWantsKeyboardFocus (false);
    }

private:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const juce::Rectangle<float> area = getLocalBounds().toFloat().reduced (0.5f);
        const juce::Colour base = findColour (themeControl).brighter (down ? 0.2f : (highlighted ? 0.1f : 0.0f));
        const juce::Colour active = findColour (themeAccent);
        g.setColour (getToggleState() ? active.withAlpha (0.2f).overlaidWith (base.withAlpha (0.3f)) : base);
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (getToggleState() ? active : findColour (themeText).withAlpha (isEnabled() ? 0.85f : 0.3f));
        g.fillPath (symbol, symbol.getTransformToScaleToFit (area.reduced (5.0f, 4.0f), true));
    }

    juce::Path symbol;
};

SheetToolbar::SheetToolbar (SheetCanvas& target)
    : canvas (target)
    , writeButton (Icon::Pencil, TRANS ("Write notes: click on the staff or play on a keyboard") + " (Enter, Esc)")
    , addBarButton (Icon::Plus, TRANS ("Add a bar at the end"))
    , fitButton (Icon::Maximise, TRANS ("Fit the page into the window"))
{
    writeButton.onClick = [this] { canvas.isWriting() ? canvas.stopWriting() : canvas.startWriting(); };
    addAndMakeVisible (writeButton);
    addValueButtons();
    addMarkButtons();

    clefBox.addItemList (getClefNames(), 1);
    clefBox.setTooltip (TRANS ("Clef of the selected instrument"));
    clefBox.onChange = [this] { canvas.setClef (getClefs()[static_cast<size_t> (clefBox.getSelectedItemIndex())].first); };
    keyBox.addItemList (getKeyNames(), 1);
    keyBox.setTooltip (TRANS ("Key signature: which notes are always raised or lowered"));
    keyBox.onChange = [this] { canvas.setKeySignature (keyBox.getSelectedItemIndex() + kLowestFifths); };
    for (juce::ComboBox* box : {&clefBox, &keyBox})
    {
        box->setWantsKeyboardFocus (false);
        addAndMakeVisible (*box);
    }

    addBarButton.onClick = [this] { canvas.addMeasure(); };
    smallerButton.onClick = [this] { canvas.zoom (1.0f / kZoomStep); };
    smallerButton.setTooltip (TRANS ("Smaller"));
    largerButton.onClick = [this] { canvas.zoom (kZoomStep); };
    largerButton.setTooltip (TRANS ("Larger"));
    fitButton.onClick = [this] { canvas.fitWidth(); };
    for (juce::Button* button : std::initializer_list<juce::Button*>{&addBarButton, &smallerButton, &largerButton, &fitButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
    refresh();
}

SheetToolbar::~SheetToolbar() = default;

SheetToolbar::SymbolButton& SheetToolbar::addButton (juce::Path symbol, const juce::String& tooltip, std::function<void()> action)
{
    buttons.push_back (std::make_unique<SymbolButton> (std::move (symbol), tooltip));
    buttons.back()->onClick = std::move (action);
    addAndMakeVisible (*buttons.back());
    return *buttons.back();
}

void SheetToolbar::addGap() { gapsBefore.push_back (static_cast<int> (buttons.size())); }

void SheetToolbar::addValueButtons()
{
    struct Value
    {
        juce::int64 ticks;
        char32_t symbol;
        juce::String name;
        int digit;
    };
    const std::array<Value, 6> values{{{kPpq / 8, 0xE1DB, TRANS ("32nd note"), 2},
                                       {kPpq / 4, 0xE1D9, TRANS ("16th note"), 3},
                                       {kPpq / 2, 0xE1D7, TRANS ("Eighth note"), 4},
                                       {kPpq, 0xE1D5, TRANS ("Quarter note"), 5},
                                       {kPpq * 2, 0xE1D3, TRANS ("Half note"), 6},
                                       {kPpq * 4, 0xE1D2, TRANS ("Whole note"), 7}}};
    addGap();
    for (const Value& value : values)
    {
        SymbolButton& button = addButton (canvas.getSymbol (value.symbol), value.name + " (Alt+" + juce::String (value.digit) + ")",
                                          [this, ticks = value.ticks] { canvas.chooseValue (ticks); });
        valueButtons.emplace_back (value.ticks, &button);
    }
}

void SheetToolbar::addMarkButtons()
{
    juce::Path dot;
    dot.addEllipse (9.0f, 9.0f, 6.0f, 6.0f);
    dot.addRectangle (0.0f, 0.0f, 0.01f, 0.01f);
    dot.addRectangle (24.0f, 24.0f, 0.01f, 0.01f);
    addGap();
    dotButton = &addButton (dot, TRANS ("Dotted: lasts half as long again") + " (Alt+.)", [this] { canvas.toggleDot(); });
    tripletButton = &addButton (createText ("3"), TRANS ("Triplet: three notes in the time of two") + " (Alt+9)",
                                [this] { canvas.toggleTriplet(); });
    tieButton = &addButton (createTie(), TRANS ("Tie: makes two notes of the same pitch sound as one") + " (Alt+T)",
                            [this] { canvas.tie(); });
    addButton (canvas.getSymbol (0xE4E5), TRANS ("Rest") + " (Alt+0)", [this] { canvas.writeRest(); });
    addGap();
    accidentalButtons.emplace_back (-1, &addButton (canvas.getSymbol (0xE260), TRANS ("Flat: half a step lower") + " (Alt+-)",
                                                    [this] { canvas.chooseAccidental (-1); }));
    accidentalButtons.emplace_back (0, &addButton (canvas.getSymbol (0xE261), TRANS ("Natural: neither raised nor lowered") + " (Alt+N)",
                                                   [this] { canvas.chooseAccidental (0); }));
    accidentalButtons.emplace_back (1, &addButton (canvas.getSymbol (0xE262), TRANS ("Sharp: half a step higher") + " (Alt++)",
                                                   [this] { canvas.chooseAccidental (1); }));
    addGap();
    for (const int voice : {0, 1})
    {
        const juce::String hint =
            voice == 0 ? TRANS ("First voice") : TRANS ("Second voice: notes with their own rhythm on the same staff");
        voiceButtons.push_back (&addButton (createText (juce::String (voice + 1)), hint + " (Alt+V)",
                                            [this, voice] { canvas.chooseVoice (voice); }));
    }
}

void SheetToolbar::refresh()
{
    const SheetTools& tools = canvas.getTools();
    writeButton.setToggleState (canvas.isWriting(), juce::dontSendNotification);
    writeButton.setEnabled (!canvas.getScore().parts.empty());
    for (const auto& [ticks, button] : valueButtons)
    {
        button->setToggleState (tools.value == ticks, juce::dontSendNotification);
    }
    for (const auto& [alter, button] : accidentalButtons)
    {
        button->setToggleState (canvas.showsAccidental (alter), juce::dontSendNotification);
    }
    for (size_t i = 0; i < voiceButtons.size(); ++i)
    {
        voiceButtons[i]->setToggleState (tools.voice == static_cast<int> (i), juce::dontSendNotification);
    }
    dotButton->setToggleState (tools.isDotted, juce::dontSendNotification);
    dotButton->setEnabled (tools.canBeDotted());
    tripletButton->setToggleState (tools.isTriplet, juce::dontSendNotification);
    tripletButton->setEnabled (tools.canBeTriplet());
    tieButton->setEnabled (canvas.hasSelection());

    const juce::String clef = canvas.getClef();
    int index = -1;
    for (size_t i = 0; i < getClefs().size(); ++i)
    {
        index = clef == getClefs()[i].first ? static_cast<int> (i) : index;
    }
    clefBox.setSelectedItemIndex (index, juce::dontSendNotification);
    clefBox.setEnabled (index >= 0);
    const int key = juce::jlimit (0, kNumKeys - 1, canvas.getScore().score.fifths - kLowestFifths);
    keyBox.setSelectedItemIndex (key, juce::dontSendNotification);
    keyBox.setEnabled (!canvas.getScore().parts.empty());
}

bool SheetToolbar::isWide (int width) const
{
    const int numButtons = static_cast<int> (buttons.size()) + 5;
    return width >= numButtons * (kButtonSize + 2) + static_cast<int> (gapsBefore.size() + 3) * kGap + kKeyWidth + kClefWidth + 16;
}

int SheetToolbar::getIdealHeight (int width) const { return isWide (width) ? kRowHeight : kRowHeight * 2 - 4; }

void SheetToolbar::paint (juce::Graphics& g) { g.fillAll (findColour (themePanel)); }

void SheetToolbar::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    const bool wide = isWide (area.getWidth());
    juce::Rectangle<int> row = area.removeFromTop (kRowHeight).reduced (8, 5);
    writeButton.setBounds (row.removeFromLeft (kButtonSize));
    for (int i = 0; i < static_cast<int> (buttons.size()); ++i)
    {
        const bool startsGroup = std::find (gapsBefore.begin(), gapsBefore.end(), i) != gapsBefore.end();
        row.removeFromLeft (startsGroup ? kGap : 2);
        buttons[static_cast<size_t> (i)]->setBounds (row.removeFromLeft (kButtonSize));
    }

    juce::Rectangle<int> rest =
        wide ? row.withTrimmedLeft (kGap) : area.removeFromTop (kRowHeight - 4).reduced (8, 0).withTrimmedBottom (6);
    clefBox.setBounds (rest.removeFromLeft (kClefWidth));
    rest.removeFromLeft (4);
    keyBox.setBounds (rest.removeFromLeft (kKeyWidth));
    rest.removeFromLeft (kGap);
    addBarButton.setBounds (rest.removeFromLeft (kButtonSize));
    fitButton.setBounds (rest.removeFromRight (kButtonSize));
    rest.removeFromRight (2);
    largerButton.setBounds (rest.removeFromRight (kButtonSize));
    rest.removeFromRight (2);
    smallerButton.setBounds (rest.removeFromRight (kButtonSize));
}
} // namespace syntra
