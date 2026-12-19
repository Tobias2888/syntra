#include "ui/WelcomeView.h"

#include "ui/Icons.h"
#include "ui/KeyCaps.h"
#include "ui/ThemeCard.h"
#include "ui/ThemeLibrary.h"

#include <cmath>

namespace syntra
{
namespace
{
    constexpr juce::uint32 kSlideMs = 420;
    constexpr juce::uint32 kRiseMs = 700;
    constexpr int kPageWidth = 860;
    constexpr int kPageHeight = 430;
    constexpr int kLogoSize = 72;
    constexpr int kChoiceHeight = 300;
    constexpr int kChoiceGap = 28;
    constexpr int kFooterHeight = 44;
    constexpr int kNextWidth = 180;
    constexpr int kBackWidth = 110;
    constexpr int kWaveHeight = 90;
    constexpr int kWaveBars = 64;
    constexpr float kKeyRow = 38.0f;
    constexpr float kChoiceCorner = 12.0f;

    float easeOut (float progress)
    {
        const float rest = 1.0f - progress;
        return 1.0f - rest * rest * rest;
    }

    float getProgress (juce::uint32 start, juce::uint32 duration)
    {
        return juce::jmin (1.0f, static_cast<float> (juce::Time::getMillisecondCounter() - start) / static_cast<float> (duration));
    }
} // namespace

class WelcomeView::Choice final : public juce::Button
{
public:
    Choice (const juce::String& title, const juce::String& choiceHint) : Button (title), hint (choiceHint)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void (juce::Graphics&, juce::Rectangle<float>, const juce::Component&)> paintContent;

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool selected = getToggleState();
        const juce::Rectangle<float> area = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (findColour (themePanel));
        g.fillRoundedRectangle (area, kChoiceCorner);
        if (selected)
        {
            g.setColour (findColour (themeAccent).withAlpha (0.1f));
            g.fillRoundedRectangle (area, kChoiceCorner);
        }
        g.setColour (
            findColour (selected || highlighted ? themeAccent : themeOutline).withMultipliedAlpha (selected || !highlighted ? 1.0f : 0.6f));
        g.drawRoundedRectangle (area, kChoiceCorner, selected ? 3.0f : 1.5f);

        juce::Rectangle<float> inner = area.reduced (20.0f, 16.0f);
        juce::Rectangle<float> titleArea = inner.removeFromTop (26.0f);
        paintMark (g, titleArea.removeFromRight (24.0f), selected);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText (getName(), titleArea, juce::Justification::centredLeft);
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (13.5f));
        g.drawText (hint, inner.removeFromTop (24.0f), juce::Justification::centredLeft);
        inner.removeFromTop (10.0f);
        juce::NullCheckedInvocation::invoke (paintContent, g, inner, *this);
    }

private:
    void paintMark (juce::Graphics& g, juce::Rectangle<float> area, bool selected) const
    {
        const juce::Rectangle<float> circle = area.withSizeKeepingCentre (20.0f, 20.0f);
        g.setColour (findColour (selected ? themeAccent : themeOutline));
        if (!selected)
        {
            g.drawEllipse (circle, 1.5f);
            return;
        }

        g.fillEllipse (circle);
        const juce::Point<float> centre = circle.getCentre();
        juce::Path tick;
        tick.startNewSubPath (centre.translated (-4.5f, 0.5f));
        tick.lineTo (centre.translated (-1.2f, 3.8f));
        tick.lineTo (centre.translated (4.8f, -3.4f));
        g.setColour (findColour (themeAccentText));
        g.strokePath (tick, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::String hint;
};

class WelcomeView::PageView final : public juce::Component
{
public:
    PageView (const juce::String& pageTitle, const juce::String& pageText) : title (pageTitle), text (pageText)
    {
        setInterceptsMouseClicks (false, true);
    }

    Choice& addChoice (const juce::String& name, const juce::String& hint)
    {
        choices.push_back (std::make_unique<Choice> (name, hint));
        addAndMakeVisible (*choices.back());
        return *choices.back();
    }

    void select (int index)
    {
        for (size_t i = 0; i < choices.size(); ++i)
        {
            choices[i]->setToggleState (static_cast<int> (i) == index, juce::dontSendNotification);
        }
    }

    void paint (juce::Graphics& g) override
    {
        juce::Rectangle<int> area = getLocalBounds();
        if (choices.empty())
        {
            area.removeFromTop (110);
        }
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (32.0f, juce::Font::bold));
        g.drawText (title, area.removeFromTop (46), juce::Justification::centred);
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText (text, area.removeFromTop (choices.empty() ? 84 : 52).reduced (90, 0), juce::Justification::centredTop,
                          choices.empty() ? 4 : 2, 1.0f);
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds().removeFromBottom (kChoiceHeight);
        const int count = static_cast<int> (choices.size());
        const int width = count > 0 ? (area.getWidth() - kChoiceGap * (count - 1)) / count : 0;
        for (const std::unique_ptr<Choice>& choice : choices)
        {
            choice->setBounds (area.removeFromLeft (width));
            area.removeFromLeft (kChoiceGap);
        }
    }

private:
    juce::String title;
    juce::String text;
    std::vector<std::unique_ptr<Choice>> choices;
};

WelcomeView::WelcomeView (const Preferences& initial, bool onlyReports)
    : preferences (initial)
    , asksOnlyForReports (onlyReports)
    , page (onlyReports ? Page::Reports : Page::Look)
    , nextButton (TRANS ("Next"))
    , backButton (TRANS ("Back"))
    , skipButton (TRANS ("Skip"))
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    std::unique_ptr<PageView> look = std::make_unique<PageView> (
        TRANS ("Welcome to SYNTRA"), TRANS ("How should it look? You can change this and every single colour later in the settings."));
    const std::array<std::tuple<juce::String, juce::String, const char*>, 2> looks{
        {{TRANS ("Dark mode"), TRANS ("Easy on the eyes at night"), ThemeLibrary::kDarkId},
         {TRANS ("Light mode"), TRANS ("Clear and bright"), ThemeLibrary::kLightId}}};
    for (const auto& [title, hint, id] : looks)
    {
        Choice& choice = look->addChoice (title, hint);
        const Theme theme = juce::String (id) == ThemeLibrary::kLightId ? Theme::createLight() : Theme::createDark();
        choice.paintContent = [theme] (juce::Graphics& g, juce::Rectangle<float> area, const juce::Component&)
        { paintThemePreview (g, area, theme); };
        choice.onClick = [this, themeId = juce::String (id)] { chooseTheme (themeId); };
    }
    pages.push_back (std::move (look));

    std::unique_ptr<PageView> keys =
        std::make_unique<PageView> (TRANS ("Which keyboard shortcuts?"),
                                    TRANS ("If you have never used FL Studio, take Modern. You can switch at any time in the settings."));
    const std::array<std::tuple<juce::String, juce::String, Keymap>, 2> keymaps{
        {{TRANS ("Modern"), TRANS ("Works like most other programs"), Keymap::Modern},
         {"FL Studio", TRANS ("The keys you already know from there"), Keymap::FlStudio}}};
    for (const auto& [title, hint, keymap] : keymaps)
    {
        Choice& choice = keys->addChoice (title, hint);
        const std::array<std::pair<juce::String, juce::String>, 5> rows{
            {{TRANS ("Space"), doesSpacePause (keymap) ? TRANS ("Play and pause") : TRANS ("Play and stop")},
             {getShortcutText (Shortcut::Duplicate, keymap), TRANS ("Duplicate")},
             {getShortcutText (Shortcut::ShowChannelRack, keymap), TRANS ("Channel rack")},
             {getShortcutText (Shortcut::ShowPianoRoll, keymap), TRANS ("Piano roll")},
             {getShortcutText (Shortcut::ShowMixer, keymap), TRANS ("Mixer")}}};
        choice.paintContent = [rows] (juce::Graphics& g, juce::Rectangle<float> area, const juce::Component& colours)
        {
            for (const std::pair<juce::String, juce::String>& entry : rows)
            {
                const juce::Rectangle<float> row = area.removeFromTop (kKeyRow);
                paintKeyCaps (g, {row.getX(), row.getCentreY()}, entry.first, colours);
                g.setColour (colours.findColour (themeText));
                g.setFont (juce::FontOptions (14.5f));
                g.drawText (entry.second, row.withTrimmedLeft (130.0f), juce::Justification::centredLeft);
            }
        };
        choice.onClick = [this, chosen = keymap] { chooseKeymap (chosen); };
    }
    pages.push_back (std::move (keys));

    pages.push_back (std::make_unique<PageView> (
        TRANS ("Help us improve SYNTRA"),
        TRANS ("If SYNTRA ever crashes, it can send us a short technical report so we can fix the problem. Your songs and sounds are never "
               "part of it. You can change this at any time in the settings.")));
    reportsSwitch.setButtonText (TRANS ("Send crash reports when SYNTRA crashes"));
    reportsSwitch.setToggleState (preferences.sendsCrashReports, juce::dontSendNotification);
    reportsSwitch.setWantsKeyboardFocus (false);
    reportsSwitch.onClick = [this] { preferences.sendsCrashReports = reportsSwitch.getToggleState(); };

    pages.push_back (std::make_unique<PageView> (
        TRANS ("Start quick guide?"),
        TRANS ("It shows you around in about six minutes, with a song to play with. You can also start it later in the Help menu.")));

    for (const std::unique_ptr<PageView>& view : pages)
    {
        addAndMakeVisible (*view);
    }
    for (juce::TextButton* button : std::initializer_list<juce::TextButton*>{&nextButton, &backButton, &skipButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
    addChildComponent (reportsSwitch);
    position = static_cast<float> (page);
    slideFrom = position;
    nextButton.onClick = [this] { next(); };
    backButton.onClick = [this] { back(); };
    skipButton.onClick = [this] { finish (false); };
    refresh();
    startTimerHz (60);
}

WelcomeView::~WelcomeView() { stopTimer(); }

void WelcomeView::chooseTheme (const juce::String& id)
{
    preferences.theme = id;
    showTheme (ThemeLibrary().find (id).theme);
    refresh();
}

void WelcomeView::chooseKeymap (Keymap keymap)
{
    preferences.keymap = keymap;
    preferences.spacePauses = doesSpacePause (keymap);
    refresh();
}

void WelcomeView::setSendsReports (bool shouldSend)
{
    preferences.sendsCrashReports = shouldSend;
    reportsSwitch.setToggleState (shouldSend, juce::dontSendNotification);
}

void WelcomeView::chooseOther()
{
    if (page == Page::Reports)
    {
        setSendsReports (!preferences.sendsCrashReports);
    }
    if (page == Page::Look)
    {
        chooseTheme (preferences.theme == ThemeLibrary::kLightId ? ThemeLibrary::kDarkId : ThemeLibrary::kLightId);
    }
    if (page == Page::Keys)
    {
        chooseKeymap (preferences.keymap == Keymap::Modern ? Keymap::FlStudio : Keymap::Modern);
    }
}

void WelcomeView::refresh()
{
    pages[static_cast<size_t> (Page::Look)]->select (preferences.theme == ThemeLibrary::kLightId ? 1 : 0);
    pages[static_cast<size_t> (Page::Keys)]->select (preferences.keymap == Keymap::Modern ? 0 : 1);
    const bool asksForGuide = page == Page::Guide;
    nextButton.setButtonText (asksForGuide ? TRANS ("Yes") : TRANS ("Next"));
    skipButton.setVisible (asksForGuide);
    reportsSwitch.setVisible (page == Page::Reports);
    backButton.setVisible (page != Page::Look && !asksOnlyForReports);
    resized();
    repaint();
}

void WelcomeView::showPage (Page newPage)
{
    page = newPage;
    slideFrom = position;
    slideStart = juce::Time::getMillisecondCounter();
    refresh();
}

void WelcomeView::next()
{
    if (asksOnlyForReports)
    {
        finish (false);
        return;
    }
    if (page == Page::Guide)
    {
        finish (true);
        return;
    }

    showPage (static_cast<Page> (static_cast<int> (page) + 1));
}

void WelcomeView::back()
{
    if (page != Page::Look && !asksOnlyForReports)
    {
        showPage (static_cast<Page> (static_cast<int> (page) - 1));
    }
}

void WelcomeView::finish (bool startsGuide)
{
    if (std::exchange (finished, true))
        return;

    preferences.isSetUp = true;
    preferences.knowsCrashReports = true;
    juce::NullCheckedInvocation::invoke (onFinished, preferences, startsGuide);
}

void WelcomeView::skipAnimations()
{
    slideStart = juce::Time::getMillisecondCounter() - kSlideMs;
    openedAt = juce::Time::getMillisecondCounter() - kRiseMs;
    timerCallback();
}

void WelcomeView::timerCallback()
{
    const float target = static_cast<float> (page);
    const float moved = slideFrom + (target - slideFrom) * easeOut (getProgress (slideStart, kSlideMs));
    const bool isRising = getProgress (openedAt, kRiseMs + 100) < 1.0f;
    if (!juce::exactlyEqual (moved, position) || isRising)
    {
        position = moved;
        placePages();
        repaint();
        return;
    }

    repaint (getLocalBounds().removeFromBottom (kWaveHeight));
}

void WelcomeView::placePages()
{
    const juce::Rectangle<int> area = getLocalBounds().withSizeKeepingCentre (kPageWidth, kPageHeight).translated (0, 10);
    const float risen = easeOut (getProgress (openedAt, kRiseMs));
    for (size_t i = 0; i < pages.size(); ++i)
    {
        const float offset = static_cast<float> (i) - position;
        pages[i]->setBounds (
            area.translated (juce::roundToInt (offset * static_cast<float> (getWidth())), juce::roundToInt ((1.0f - risen) * 60.0f)));
        pages[i]->setVisible (std::abs (offset) < 1.0f);
    }
}

void WelcomeView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themeBackground));
    const juce::Colour accent = findColour (themeAccent);
    const float risen = easeOut (getProgress (openedAt, kRiseMs));
    const int logoY = getHeight() / 2 + 10 - kPageHeight / 2 - kLogoSize - 18;
    const juce::Rectangle<float> logo = juce::Rectangle<int> (getWidth() / 2 - kLogoSize / 2, logoY, kLogoSize, kLogoSize)
                                            .toFloat()
                                            .translated (0.0f, (1.0f - risen) * 40.0f);
    g.setGradientFill ({accent.brighter (0.15f), logo.getTopLeft(), accent.darker (0.5f), logo.getBottomRight(), false});
    g.fillRoundedRectangle (logo, 16.0f);
    const juce::Rectangle<float> symbol = logo.reduced (15.0f);
    g.setColour (findColour (themeAccentText));
    g.fillPath (createIcon (Icon::Note),
                juce::AffineTransform::scale (symbol.getWidth() / 24.0f).translated (symbol.getX(), symbol.getY()));

    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const float barWidth = static_cast<float> (getWidth()) / static_cast<float> (kWaveBars);
    g.setColour (accent.withAlpha (0.2f));
    for (int i = 0; i < kWaveBars; ++i)
    {
        const double level = 0.5 + 0.28 * std::sin (time * 1.7 + i * 0.33) + 0.2 * std::sin (time * 2.9 - i * 0.71);
        const float height = juce::jlimit (4.0f, static_cast<float> (kWaveHeight), static_cast<float> (level * kWaveHeight * 0.85));
        g.fillRoundedRectangle (static_cast<float> (i) * barWidth + barWidth * 0.2f, static_cast<float> (getHeight()) - height,
                                barWidth * 0.6f, height + 6.0f, 3.0f);
    }

    const int numDots = asksOnlyForReports ? 0 : static_cast<int> (pages.size());
    for (int i = 0; i < numDots; ++i)
    {
        const bool active = i == static_cast<int> (page);
        const juce::Rectangle<float> dot = juce::Rectangle<float> (active ? 22.0f : 8.0f, 8.0f)
                                               .withCentre ({static_cast<float> (dotsArea.getCentreX() + i * 26 - (numDots - 1) * 13),
                                                             static_cast<float> (dotsArea.getCentreY())});
        g.setColour (findColour (active ? themeAccent : themeOutline));
        g.fillRoundedRectangle (dot, 4.0f);
    }
}

void WelcomeView::resized()
{
    const int pageBottom = getHeight() / 2 + 10 + kPageHeight / 2;
    juce::Rectangle<int> footer (getWidth() / 2 - kPageWidth / 2, pageBottom + 22, kPageWidth, kFooterHeight);
    dotsArea = footer;
    if (page == Page::Guide)
    {
        dotsArea = footer;
        juce::Rectangle<int> row = footer.withSizeKeepingCentre (kNextWidth * 2 + 16, kFooterHeight).translated (0, -190);
        nextButton.setBounds (row.removeFromLeft (kNextWidth));
        skipButton.setBounds (row.removeFromRight (kNextWidth));
    }
    else
    {
        nextButton.setBounds (footer.removeFromRight (kNextWidth));
    }
    reportsSwitch.setSize (reportsSwitch.getWidth(), kFooterHeight);
    reportsSwitch.changeWidthToFitText();
    reportsSwitch.setCentrePosition (getWidth() / 2, pageBottom - 125);
    backButton.setBounds (footer.removeFromLeft (kBackWidth));
    placePages();
}

bool WelcomeView::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey)
    {
        next();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && page == Page::Guide)
    {
        finish (false);
        return true;
    }
    if (key == juce::KeyPress::backspaceKey || key == juce::KeyPress::escapeKey)
    {
        back();
        return true;
    }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        chooseOther();
    }

    return true;
}
} // namespace syntra
