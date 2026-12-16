#include "ui/SettingsView.h"

#include "ui/PluginSettings.h"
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
    constexpr int kChooseWidth = 100;
    constexpr int kRowHeight = 30;
    constexpr int kHeadingHeight = 38;
    constexpr int kSwitchIndent = 50;
    constexpr int kMaxInputs = 64;
    constexpr float kSwitchWidth = 36.0f;
    constexpr float kSwitchHeight = 20.0f;
    constexpr int kRowGap = 14;
    constexpr int kLabelWidth = 170;
    constexpr int kHintLines = 3;
    constexpr int kHintLineHeight = 16;
    constexpr std::array<int, 4> kQuantizeTicks{0, kPpq, kPpq / 2, kPpq / 4};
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

class SettingsView::SwitchButton final : public juce::ToggleButton
{
public:
    using ToggleButton::ToggleButton;

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool on = getToggleState();
        const juce::Rectangle<float> track = getLocalBounds()
                                                 .toFloat()
                                                 .withTrimmedLeft (4.0f)
                                                 .removeFromLeft (kSwitchWidth)
                                                 .withSizeKeepingCentre (kSwitchWidth, kSwitchHeight);
        g.setColour (findColour (on ? themeAccent : themeControl).brighter (highlighted ? 0.1f : 0.0f));
        g.fillRoundedRectangle (track, kSwitchHeight * 0.5f);
        g.setColour (findColour (on ? themeAccent : themeOutline));
        g.drawRoundedRectangle (track, kSwitchHeight * 0.5f, 1.0f);

        const juce::Rectangle<float> end = on ? track.withLeft (track.getRight() - kSwitchHeight) : track.withWidth (kSwitchHeight);
        g.setColour (findColour (on ? themeAccentText : themeTextDim));
        g.fillEllipse (end.reduced (3.5f));
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (kSwitchIndent), juce::Justification::centredLeft);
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

    juce::ToggleButton& addMainSwitch (const juce::String& label, const juce::String& hint)
    {
        std::unique_ptr<SwitchButton> button = std::make_unique<SwitchButton> (label);
        juce::ToggleButton& reference = *button;
        addRow ({}, hint, std::move (button));
        rows.back().hintX = kSwitchIndent;
        return reference;
    }

    juce::ToggleButton& addSubSwitch (const juce::String& label)
    {
        juce::ToggleButton& button = addSwitch (label, {});
        rows.back().indent = kSwitchIndent - 4;
        rows.back().gap = 0;
        return button;
    }

    void addHeading (const juce::String& title) { nextHeading = title; }

    void addField (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> field)
    {
        addRow (label, hint, std::move (field));
    }

    void paint (juce::Graphics& g) override
    {
        for (const Row& row : rows)
        {
            const juce::Rectangle<int> control = row.control->getBounds();
            if (row.heading.isNotEmpty())
            {
                const juce::Rectangle<int> title (0, control.getY() - kHeadingHeight, getWidth(), kHeadingHeight);
                g.setColour (findColour (themeOutline));
                g.fillRect (title.withHeight (1));
                g.setColour (findColour (themeText));
                g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
                g.drawText (row.heading, title.withTrimmedTop (4), juce::Justification::centredLeft);
            }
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
            const int x = row.label.isEmpty() ? row.indent : kLabelWidth;
            y += row.heading.isEmpty() ? 0 : kHeadingHeight;
            row.control->setBounds (x, y, getWidth() - x, kRowHeight);
            y = getHintArea (row).getBottom() + row.gap;
        }
    }

private:
    struct Row
    {
        juce::String label;
        juce::String hint;
        std::unique_ptr<juce::Component> control;
        juce::String heading;
        int indent = 0;
        int hintX = kRowHeight;
        int gap = kRowGap;
    };

    juce::Rectangle<int> getHintArea (const Row& row) const
    {
        const int x = row.label.isEmpty() ? row.hintX : kLabelWidth;
        const int width = getWidth() - x;
        const int textWidth = juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (12.0f), row.hint) * 11 / 10;
        const int height = juce::jmin (kHintLines, textWidth / juce::jmax (1, width) + 1) * kHintLineHeight;
        return {x, row.control->getBottom() + (row.hint.isEmpty() ? 0 : 4), width, row.hint.isEmpty() ? 0 : height};
    }

    void addRow (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> control)
    {
        addAndMakeVisible (*control);
        rows.push_back ({label, hint, std::move (control), std::exchange (nextHeading, {})});
    }

    std::vector<Row> rows;
    juce::String nextHeading;
};

class SettingsView::FolderField final : public juce::Component
{
public:
    explicit FolderField (const juce::File& initial) : folder (initial), button (TRANS ("Choose..."))
    {
        button.setWantsKeyboardFocus (false);
        button.onClick = [this] { choose(); };
        path.setText (folder.getFullPathName(), juce::dontSendNotification);
        path.setTooltip (folder.getFullPathName());
        path.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (path);
        addAndMakeVisible (button);
    }

    std::function<void (const juce::File&)> onChanged;

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        button.setBounds (area.removeFromRight (kChooseWidth));
        path.setBounds (area.withTrimmedRight (8));
    }

private:
    void choose()
    {
        const juce::File start = folder.isDirectory() ? folder : folder.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose the project folder"), start);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& result)
                              {
                                  const juce::File selected = result.getResult();
                                  if (selected == juce::File())
                                      return;

                                  folder = selected;
                                  path.setText (folder.getFullPathName(), juce::dontSendNotification);
                                  path.setTooltip (folder.getFullPathName());
                                  juce::NullCheckedInvocation::invoke (onChanged, folder);
                              });
    }

    juce::File folder;
    juce::Label path;
    juce::TextButton button;
    std::unique_ptr<juce::FileChooser> chooser;
};

SettingsView::SettingsView (juce::AudioDeviceManager& manager, const Preferences& initial)
    : deviceManager (manager), preferences (initial), resetButton (TRANS ("Reset to default"))
{
    resetButton.setWantsKeyboardFocus (false);
    resetButton.onClick = [this] { resetPage (currentPage); };
    addAndMakeVisible (resetButton);
    addPage (TRANS ("General"), createGeneralPage());
    addPage (TRANS ("Recording"), createRecordingPage());
    addPage (TRANS ("Audio"),
             std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager, 0, kMaxInputs, 0, 2, true, false, true, false));
    addPage (TRANS ("Plugins"), createPluginPage());
    addPage (TRANS ("Graphics"), createGraphicsPage());
    setSize (kNavigationWidth + 560, 730);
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

    bindSwitch (page->addSwitch (TRANS ("Hide the windows of other songs"),
                                 TRANS ("Undocked windows only show up while the tab of their song is selected.")),
                preferences.hidesInactiveWindows);
    bindSwitch (page->addSwitch (TRANS ("Ask before deleting channels and patterns"), TRANS ("Ctrl+Z brings them back either way.")),
                preferences.asksBeforeDeleting);

    juce::ComboBox& space = page->addChoice (TRANS ("Space bar"), TRANS ("Stop jumps back to the start, pause stays where it is."));
    space.addItem (TRANS ("Space stops, Ctrl+Space pauses"), 1);
    space.addItem (TRANS ("Space pauses, Ctrl+Space stops"), 2);
    space.setSelectedId (preferences.spacePauses ? 2 : 1, juce::dontSendNotification);
    space.onChange = [this, &space]
    {
        preferences.spacePauses = space.getSelectedId() == 2;
        changed();
    };

    std::unique_ptr<FolderField> folder = std::make_unique<FolderField> (preferences.projectFolder);
    folder->onChanged = [this] (const juce::File& selected)
    {
        preferences.projectFolder = selected;
        changed();
    };
    page->addField (TRANS ("Project folder"), TRANS ("New projects and exports are saved here. Existing files are not moved."),
                    std::move (folder));

    page->addHeading (TRANS ("Scrolling"));
    juce::ToggleButton& scrolls =
        page->addMainSwitch (TRANS ("Scroll to increase / decrease values"), TRANS ("Hold Shift for small steps or Ctrl to snap."));
    const std::array<juce::ToggleButton*, 3> kinds{&page->addSubSwitch (TRANS ("BPM and other numbers")),
                                                   &page->addSubSwitch (TRANS ("Knobs")), &page->addSubSwitch (TRANS ("Sliders"))};
    bindSwitch (*kinds[0], preferences.scrolling.numbers);
    bindSwitch (*kinds[1], preferences.scrolling.knobs);
    bindSwitch (*kinds[2], preferences.scrolling.sliders);

    const auto enableKinds = [this, kinds]
    {
        for (juce::ToggleButton* kind : kinds)
        {
            kind->setEnabled (preferences.scrolling.enabled);
            kind->setAlpha (preferences.scrolling.enabled ? 1.0f : 0.5f);
        }
    };
    scrolls.setToggleState (preferences.scrolling.enabled, juce::dontSendNotification);
    scrolls.onClick = [this, &scrolls, enableKinds]
    {
        preferences.scrolling.enabled = scrolls.getToggleState();
        enableKinds();
        changed();
    };
    enableKinds();
    return page;
}

void SettingsView::bindSwitch (juce::ToggleButton& button, bool& value)
{
    button.setToggleState (value, juce::dontSendNotification);
    button.onClick = [this, &button, &value]
    {
        value = button.getToggleState();
        changed();
    };
}

std::unique_ptr<juce::Component> SettingsView::createRecordingPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    RecordingOptions& recording = preferences.recording;
    juce::ComboBox& countIn =
        page->addChoice (TRANS ("Count-in"), TRANS ("The metronome counts before recording starts, so you can get ready."));
    countIn.addItemList ({TRANS ("None"), TRANS ("1 bar"), TRANS ("2 bars")}, 1);
    countIn.setSelectedItemIndex (recording.countInBars, juce::dontSendNotification);
    countIn.onChange = [this, &countIn]
    {
        preferences.recording.countInBars = countIn.getSelectedItemIndex();
        changed();
    };

    juce::ComboBox& quantize =
        page->addChoice (TRANS ("Correct the timing"), TRANS ("Moves the start of every recorded note to the nearest grid line."));
    quantize.addItemList ({TRANS ("Off"), TRANS ("Beat"), "1/8", "1/16"}, 1);
    const std::array<int, 4>::const_iterator current = std::find (kQuantizeTicks.begin(), kQuantizeTicks.end(), recording.quantizeTicks);
    quantize.setSelectedItemIndex (current == kQuantizeTicks.end() ? 0 : static_cast<int> (current - kQuantizeTicks.begin()),
                                   juce::dontSendNotification);
    quantize.onChange = [this, &quantize]
    {
        preferences.recording.quantizeTicks = kQuantizeTicks[static_cast<size_t> (quantize.getSelectedItemIndex())];
        changed();
    };

    bindSwitch (page->addSwitch (TRANS ("Metronome while recording"), {}), recording.metronome);
    bindSwitch (page->addSwitch (TRANS ("Play the other channels while recording"),
                                 TRANS ("Turn this off to hear only the channel you are recording.")),
                recording.playsOtherChannels);
    bindSwitch (page->addSwitch (TRANS ("The record button starts right away"), TRANS ("Otherwise recording begins when you press play.")),
                recording.startsPlaying);
    bindSwitch (page->addSwitch (TRANS ("Replace existing notes"), TRANS ("Otherwise new notes are added to the ones already there.")),
                recording.replacesNotes);
    return page;
}

std::unique_ptr<juce::Component> SettingsView::createPluginPage()
{
    std::unique_ptr<PluginSettings> page = std::make_unique<PluginSettings> (preferences.findsPlugins, preferences.pluginFolders);
    page->onChanged = [this] (bool searchesAtStart, const juce::StringArray& folders)
    {
        preferences.findsPlugins = searchesAtStart;
        preferences.pluginFolders = folders;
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
        preferences.hidesInactiveWindows = defaults.hidesInactiveWindows;
        preferences.asksBeforeDeleting = defaults.asksBeforeDeleting;
        preferences.scrolling = defaults.scrolling;
        preferences.spacePauses = defaults.spacePauses;
        preferences.projectFolder = defaults.projectFolder;
        replacePage (page, createGeneralPage());
        break;
    case Page::Recording:
        preferences.recording = defaults.recording;
        replacePage (page, createRecordingPage());
        break;
    case Page::Audio:
        resetAudio();
        return;
    case Page::Plugins:
        preferences.findsPlugins = defaults.findsPlugins;
        preferences.pluginFolders = defaults.pluginFolders;
        replacePage (page, createPluginPage());
        break;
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

    const juce::String error = deviceManager.initialiseWithDefaultDevices (2, 2);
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
