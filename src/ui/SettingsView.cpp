#include "ui/SettingsView.h"

#include "ui/Theme.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
namespace
{
    constexpr int kNavigationWidth = 160;
    constexpr int kNavigationRowHeight = 34;
    constexpr int kHeaderHeight = 52;
    constexpr int kMargin = 20;
    constexpr int kResetWidth = 170;
    constexpr int kRowHeight = 30;
    constexpr int kRowGap = 14;
    constexpr int kLabelWidth = 170;
    constexpr int kHintHeight = 48;
    constexpr std::array<int, 8> kScales{80, 90, 100, 110, 125, 150, 175, 200};
} // namespace

class SettingsView::NavigationButton final : public juce::Button
{
public:
    explicit NavigationButton (const juce::String& title) : Button (title)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool active = getToggleState();
        if (active || highlighted)
        {
            g.setColour (findColour (themeControl).withAlpha (active ? 1.0f : 0.5f));
            g.fillRect (getLocalBounds());
        }
        if (active)
        {
            g.setColour (findColour (themeAccent));
            g.fillRect (getLocalBounds().withWidth (3));
        }

        g.setColour (findColour (active ? themeText : themeTextDim));
        g.setFont (juce::FontOptions (14.0f, active ? juce::Font::bold : juce::Font::plain));
        g.drawText (getName(), getLocalBounds().withTrimmedLeft (18), juce::Justification::centredLeft);
    }
};

class SettingsView::OptionsPage final : public juce::Component
{
public:
    juce::ComboBox& addChoice (const juce::String& label, const juce::String& hint)
    {
        std::unique_ptr<juce::ComboBox> box = std::make_unique<juce::ComboBox> (label);
        juce::ComboBox& reference = *box;
        addRow (label, hint, std::move (box));
        return reference;
    }

    juce::ToggleButton& addSwitch (const juce::String& label, const juce::String& hint)
    {
        std::unique_ptr<juce::ToggleButton> button = std::make_unique<juce::ToggleButton> (label);
        juce::ToggleButton& reference = *button;
        addRow ({}, hint, std::move (button));
        return reference;
    }

    void paint (juce::Graphics& g) override
    {
        for (const Row& row : rows)
        {
            const juce::Rectangle<int> control = row.control->getBounds();
            g.setFont (juce::FontOptions (14.0f));
            g.setColour (findColour (themeText));
            g.drawText (row.label, 0, control.getY(), kLabelWidth, control.getHeight(), juce::Justification::centredLeft);
            g.setFont (juce::FontOptions (12.0f));
            g.setColour (findColour (themeTextDim));
            g.drawFittedText (row.hint, getHintArea (row), juce::Justification::topLeft, 3, 1.0f);
        }
    }

    void resized() override
    {
        int y = 0;
        for (const Row& row : rows)
        {
            const int x = row.label.isEmpty() ? 0 : kLabelWidth;
            row.control->setBounds (x, y, getWidth() - x, kRowHeight);
            y = getHintArea (row).getBottom() + kRowGap;
        }
    }

private:
    struct Row
    {
        juce::String label;
        juce::String hint;
        std::unique_ptr<juce::Component> control;
    };

    juce::Rectangle<int> getHintArea (const Row& row) const
    {
        const int x = row.label.isEmpty() ? kRowHeight : kLabelWidth;
        return {x, row.control->getBottom() + 4, getWidth() - x, row.hint.isEmpty() ? 0 : kHintHeight};
    }

    void addRow (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> control)
    {
        addAndMakeVisible (*control);
        rows.push_back ({label, hint, std::move (control)});
    }

    std::vector<Row> rows;
};

SettingsView::SettingsView (juce::AudioDeviceManager& manager, const Preferences& initial)
    : deviceManager (manager), preferences (initial), resetButton (TRANS ("Reset to default"))
{
    resetButton.setWantsKeyboardFocus (false);
    resetButton.onClick = [this] { resetPage (currentPage); };
    addAndMakeVisible (resetButton);
    addPage (TRANS ("General"), createGeneralPage());
    addPage (TRANS ("Audio"), std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager, 0, 2, 0, 2, true, false, true, false));
    addPage (TRANS ("Graphics"), createGraphicsPage());
    setSize (kNavigationWidth + 560, 560);
    showPage (Page::General);
}

SettingsView::~SettingsView() = default;

void SettingsView::addPage (const juce::String& title, std::unique_ptr<juce::Component> page)
{
    const Page id = static_cast<Page> (entries.size());
    std::unique_ptr<NavigationButton> button = std::make_unique<NavigationButton> (title);
    button->onClick = [this, id] { showPage (id); };
    addAndMakeVisible (*button);
    addChildComponent (*page);
    entries.push_back ({std::move (button), std::move (page)});
}

std::unique_ptr<juce::Component> SettingsView::createGeneralPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    juce::ComboBox& language = page->addChoice (TRANS ("Language"), {});
    language.addItemList ({TRANS ("Same as the system"), "English", "Deutsch"}, 1);
    language.setSelectedItemIndex (static_cast<int> (preferences.language), juce::dontSendNotification);
    language.onChange = [this, &language]
    {
        preferences.language = static_cast<LanguageChoice> (language.getSelectedItemIndex());
        changed();
    };

    juce::ComboBox& follow = page->addChoice (TRANS ("Follow playhead"), TRANS ("How the view moves along while something is playing."));
    follow.addItem (TRANS ("Keep the playhead centred"), static_cast<int> (FollowMode::Centre) + 1);
    follow.addItem (TRANS ("Keep the playhead near the beginning"), static_cast<int> (FollowMode::Start) + 1);
    follow.addItem (TRANS ("Scroll when it gets near the edge"), static_cast<int> (FollowMode::Edge) + 1);
    follow.addItem (TRANS ("Turn the page at the edge"), static_cast<int> (FollowMode::Page) + 1);
    follow.addItem (TRANS ("Do not follow"), static_cast<int> (FollowMode::Off) + 1);
    follow.setSelectedId (static_cast<int> (preferences.followMode) + 1, juce::dontSendNotification);
    follow.onChange = [this, &follow]
    {
        preferences.followMode = static_cast<FollowMode> (follow.getSelectedId() - 1);
        changed();
    };

    juce::ToggleButton& mode =
        page->addSwitch (TRANS ("Play mode follows the selected panel"),
                         TRANS ("Play starts the song if you last clicked the playlist, and the pattern if it was the channel rack or the "
                                "piano roll."));
    mode.setToggleState (preferences.playsSelectedPanel, juce::dontSendNotification);
    mode.onClick = [this, &mode]
    {
        preferences.playsSelectedPanel = mode.getToggleState();
        changed();
    };
    return page;
}

std::unique_ptr<juce::Component> SettingsView::createGraphicsPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    juce::ComboBox& scale = page->addChoice (
        TRANS ("Interface size"), TRANS ("Makes everything bigger or smaller. Sizes that do not fit your screen are greyed out."));
    for (const int percent : kScales)
    {
        scale.addItem (juce::String (percent) + "%", percent);
        scale.setItemEnabled (percent, doesScaleFitScreen (percent));
    }
    scale.setSelectedId (preferences.scalePercent, juce::dontSendNotification);
    scale.onChange = [this, &scale]
    {
        preferences.scalePercent = scale.getSelectedId();
        changed();
    };
    return page;
}

void SettingsView::resetPage (Page page)
{
    const Preferences defaults;
    switch (page)
    {
    case Page::General:
        preferences.language = defaults.language;
        preferences.followMode = defaults.followMode;
        preferences.playsSelectedPanel = defaults.playsSelectedPanel;
        replacePage (page, createGeneralPage());
        break;
    case Page::Audio:
        resetAudio();
        return;
    case Page::Graphics:
        preferences.scalePercent = defaults.scalePercent;
        replacePage (page, createGraphicsPage());
        break;
    }
    changed();
}

void SettingsView::replacePage (Page page, std::unique_ptr<juce::Component> content)
{
    std::unique_ptr<juce::Component>& current = entries[static_cast<size_t> (page)].page;
    addChildComponent (*content);
    content->setBounds (current->getBounds());
    content->setVisible (current->isVisible());
    current = std::move (content);
}

void SettingsView::resetAudio()
{
    for (const juce::MidiDeviceInfo& device : juce::MidiInput::getAvailableDevices())
    {
        deviceManager.setMidiInputDeviceEnabled (device.identifier, true);
    }

    for (juce::AudioIODeviceType* type : deviceManager.getAvailableDeviceTypes())
    {
        if (!type->getDeviceNames (false).isEmpty())
        {
            deviceManager.setCurrentAudioDeviceType (type->getTypeName(), false);
            break;
        }
    }

    const juce::String error = deviceManager.initialiseWithDefaultDevices (0, 2);
    if (error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Audio"), error, {}, this);
    }
}

void SettingsView::changed() { juce::NullCheckedInvocation::invoke (onChanged, preferences); }

void SettingsView::showPage (Page page)
{
    currentPage = page;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const bool active = static_cast<Page> (i) == page;
        entries[i].button->setToggleState (active, juce::dontSendNotification);
        entries[i].page->setVisible (active);
    }
    repaint();
}

juce::Component* SettingsView::getPage (Page page) const { return entries[static_cast<size_t> (page)].page.get(); }

void SettingsView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeBackground));
    g.fillRect (getLocalBounds().withWidth (kNavigationWidth));
    g.setColour (findColour (themeOutline));
    g.fillRect (kNavigationWidth, 0, 1, getHeight());
    for (const Entry& entry : entries)
    {
        if (entry.page->isVisible())
        {
            g.setColour (findColour (themeText));
            g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
            g.drawText (entry.button->getName(), getLocalBounds().withTrimmedLeft (kNavigationWidth + kMargin).withHeight (kHeaderHeight),
                        juce::Justification::centredLeft);
        }
    }
}

void SettingsView::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> navigation = area.removeFromLeft (kNavigationWidth).withTrimmedTop (10);
    resetButton.setBounds (area.withHeight (kHeaderHeight).reduced (kMargin, 12).removeFromRight (kResetWidth));
    area = area.withTrimmedTop (kHeaderHeight).reduced (kMargin, 0).withTrimmedBottom (kMargin);
    for (const Entry& entry : entries)
    {
        entry.button->setBounds (navigation.removeFromTop (kNavigationRowHeight));
        entry.page->setBounds (area);
    }
}
} // namespace syntra
