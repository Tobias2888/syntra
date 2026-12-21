#include "ui/PackMaker.h"

#include "io/TransposingInstruments.h"
#include "ui/Icons.h"
#include "ui/PackAssets.h"
#include "ui/PianoKeys.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 960;
    constexpr int kHeight = 700;
    constexpr int kMargin = 16;
    constexpr int kSidebarWidth = 210;
    constexpr int kRowHeight = 26;
    constexpr int kButtonHeight = 30;
    constexpr int kOctaveHeight = 250;
    constexpr int kKeyboardHeight = 64;
    constexpr int kMaximumName = 60;
    constexpr int kAccepted = 1;
    constexpr std::array<int, 7> kWhiteKeys{0, 2, 4, 5, 7, 9, 11};
    constexpr std::array<std::pair<int, int>, 5> kBlackKeys{{{1, 1}, {3, 2}, {6, 4}, {8, 5}, {10, 6}}};

    juce::String getKeyExample (int chromatic)
    {
        switch (chromatic)
        {
        case 0:
            return TRANS ("written as it sounds: piano, flute, violin");
        case -9:
            return TRANS ("alto saxophone");
        case -7:
            return TRANS ("French horn");
        case -5:
            return TRANS ("alto flute");
        case -2:
            return TRANS ("trumpet, clarinet");
        case 12:
            return TRANS ("sounds an octave higher: piccolo");
        case -12:
            return TRANS ("sounds an octave lower: guitar, bass");
        case -14:
            return TRANS ("an octave lower: tenor saxophone");
        case -21:
            return TRANS ("an octave lower: baritone saxophone");
        default:
            return {};
        }
    }

    juce::String getSoundName (const juce::String& path)
    {
        return path.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false);
    }

    void prepareField (juce::TextEditor& field, const juce::String& hint)
    {
        field.setInputRestrictions (kMaximumName);
        field.setTextToShowWhenEmpty (hint, field.findColour (themeTextDim));
        field.setFont (juce::FontOptions (14.0f));
        field.setIndents (8, 5);
        field.onReturnKey = [&field] { field.giveAwayKeyboardFocus(); };
    }
} // namespace

class PackMaker::NameList final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit NameList (const juce::String& emptyText) : hint (emptyText)
    {
        list.setModel (this);
        list.setRowHeight (kRowHeight);
        addAndMakeVisible (list);
        lookAndFeelChanged();
    }

    std::function<void (int)> onSelect;
    std::function<void (int)> onRemove;

    void show (const juce::StringArray& newNames, int selected)
    {
        names = newNames;
        list.updateContent();
        if (selected >= 0)
        {
            list.selectRow (selected, false, true);
        }
        else
        {
            list.deselectAllRows();
        }
        list.repaint();
        repaint();
    }

    void resized() override { list.setBounds (getLocalBounds().reduced (1)); }

    void paintOverChildren (juce::Graphics& g) override
    {
        g.setColour (findColour (themeOutline));
        g.drawRect (getLocalBounds());
        if (names.isEmpty())
        {
            g.setColour (findColour (themeTextDim));
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (hint, getLocalBounds().reduced (12), juce::Justification::centred, 4, 1.0f);
        }
    }

    void lookAndFeelChanged() override { list.setColour (juce::ListBox::backgroundColourId, findColour (themeBackground)); }

private:
    int getNumRows() override { return names.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow (row, names.size()))
            return;
        if (selected)
        {
            g.setColour (findColour (themeAccent).withAlpha (0.25f));
            g.fillRect (0, 0, width, height);
        }

        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (names[row], juce::Rectangle<int> (width, height).withTrimmedLeft (10).withTrimmedRight (onRemove ? kRowHeight : 8),
                    juce::Justification::centredLeft);
        if (onRemove != nullptr)
        {
            const juce::Rectangle<float> cross = juce::Rectangle<int> (width - kRowHeight, 0, kRowHeight, height).toFloat().reduced (9.0f);
            g.setColour (findColour (themeTextDim));
            g.drawLine ({cross.getTopLeft(), cross.getBottomRight()}, 1.5f);
            g.drawLine ({cross.getBottomLeft(), cross.getTopRight()}, 1.5f);
        }
    }

    juce::String getTooltipForRow (int row) override { return names[row]; }

    void listBoxItemClicked (int row, const juce::MouseEvent& event) override
    {
        const bool removes = onRemove != nullptr && event.x >= event.eventComponent->getWidth() - kRowHeight;
        juce::NullCheckedInvocation::invoke (removes ? onRemove : onSelect, row);
    }

    void deleteKeyPressed (int row) override { juce::NullCheckedInvocation::invoke (onRemove, row); }

    juce::StringArray names;
    juce::String hint;
    juce::ListBox list;
};

class PackMaker::OctaveKeys final : public juce::Component, public juce::SettableTooltipClient
{
public:
    OctaveKeys() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    std::function<void (int)> onClick;
    std::function<void (int)> onMenu;

    void show (const std::array<juce::String, KeySounds::kNumKeys>& newFiles)
    {
        files = newFiles;
        repaint();
    }

    int findKey (juce::Point<int> position) const
    {
        for (const std::pair<int, int>& black : kBlackKeys)
        {
            if (getBlackArea (black.second).contains (position.toFloat()))
                return black.first;
        }
        for (size_t i = 0; i < kWhiteKeys.size(); ++i)
        {
            if (getWhiteArea (static_cast<int> (i)).contains (position.toFloat()))
                return kWhiteKeys[i];
        }
        return -1;
    }

    void highlight (int key)
    {
        if (std::exchange (hovered, key) != key)
        {
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        for (size_t i = 0; i < kWhiteKeys.size(); ++i)
        {
            paintKey (g, kWhiteKeys[i], getWhiteArea (static_cast<int> (i)), juce::Colour (0xffd8dde2), juce::Colour (0xff22272c));
        }
        for (const std::pair<int, int>& black : kBlackKeys)
        {
            paintKey (g, black.first, getBlackArea (black.second), juce::Colour (0xff22272c), juce::Colour (0xffd8dde2));
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const int key = findKey (event.getPosition());
        highlight (key);
        const juce::String file = key >= 0 ? files[static_cast<size_t> (key)] : juce::String();
        setTooltip (file.isNotEmpty() ? getSoundName (file) + "\n" + TRANS ("Click to listen, right-click to change") : juce::String());
    }

    void mouseExit (const juce::MouseEvent&) override { highlight (-1); }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const int key = findKey (event.getPosition());
        if (key < 0)
            return;

        juce::NullCheckedInvocation::invoke (event.mods.isPopupMenu() ? onMenu : onClick, key);
    }

private:
    float getWhiteWidth() const { return static_cast<float> (getWidth()) / static_cast<float> (kWhiteKeys.size()); }

    juce::Rectangle<float> getWhiteArea (int index) const
    {
        const float width = getWhiteWidth();
        return {static_cast<float> (index) * width, 0.0f, width, static_cast<float> (getHeight())};
    }

    juce::Rectangle<float> getBlackArea (int boundary) const
    {
        const float width = getWhiteWidth() * 0.64f;
        return {static_cast<float> (boundary) * getWhiteWidth() - width * 0.5f, 0.0f, width, static_cast<float> (getHeight()) * 0.56f};
    }

    void paintKey (juce::Graphics& g, int key, juce::Rectangle<float> area, juce::Colour colour, juce::Colour textColour) const
    {
        const juce::String& file = files[static_cast<size_t> (key)];
        const juce::Colour accent = findColour (themeAccent);
        const float strength = (file.isNotEmpty() ? 0.45f : 0.0f) + (key == hovered ? 0.2f : 0.0f);
        const juce::Rectangle<float> shape = area.reduced (1.0f, 0.0f).withTrimmedBottom (1.0f);
        g.setColour (colour.interpolatedWith (accent, strength));
        g.fillRoundedRectangle (shape, 3.0f);
        g.setColour (juce::Colour (0xff8b949c));
        g.drawRoundedRectangle (shape, 3.0f, 1.0f);

        const bool isBlack = PianoKeys::isBlack (key);
        juce::Rectangle<float> text = shape.reduced (4.0f, 6.0f);
        text = isBlack ? text : text.removeFromBottom (shape.getHeight() * 0.4f);
        g.setColour (textColour);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (PianoKeys::getName (KeySounds::kLowestKey + key), text.removeFromBottom (16.0f), juce::Justification::centred);
        g.setFont (juce::FontOptions (file.isNotEmpty() ? 11.0f : 18.0f));
        g.drawFittedText (file.isNotEmpty() ? getSoundName (file) : juce::String ("+"), text.toNearestInt(), juce::Justification::centred,
                          3, 0.9f);
    }

    std::array<juce::String, KeySounds::kNumKeys> files;
    int hovered = -1;
};

PackMaker::PackMaker (UiContext& c)
    : context (c)
    , packList (std::make_unique<NameList> (TRANS ("Make your first pack or import one.")))
    , soundList (std::make_unique<NameList> (TRANS ("Drop sound files here. They work right away.")))
    , instrumentList (std::make_unique<NameList> (TRANS ("No instruments yet")))
    , octave (std::make_unique<OctaveKeys>())
    , newPackButton (TRANS ("New pack"))
    , importButton (TRANS ("Import..."))
    , deleteButton (TRANS ("Delete pack"))
    , exportButton (TRANS ("Export..."))
    , addSoundsButton (TRANS ("Add sounds..."))
    , newInstrumentButton (TRANS ("New instrument"))
    , playsToEnd (TRANS ("Always play sounds to the end"))
    , keyboard (keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setOpaque (true);
    prepareField (packName, TRANS ("Name"));
    prepareField (packAuthor, TRANS ("Your name (optional)"));
    prepareField (instrumentName, TRANS ("Name"));
    playsToEnd.setTooltip (TRANS ("Good for drums and effects. When off, a sound stops when its note ends."));
    for (juce::Component* child : std::initializer_list<juce::Component*>{
             packList.get(), soundList.get(), instrumentList.get(), octave.get(), &newPackButton, &importButton, &deleteButton,
             &exportButton, &addSoundsButton, &newInstrumentButton, &packName, &packAuthor, &instrumentName, &playsToEnd, &keyboard})
    {
        addAndMakeVisible (child);
    }

    newPackButton.onClick = [this] { addPack(); };
    importButton.onClick = [this] { chooseImport(); };
    deleteButton.onClick = [this] { askToDeletePack(); };
    exportButton.onClick = [this] { chooseExport(); };
    addSoundsButton.onClick = [this] { chooseSounds(); };
    newInstrumentButton.onClick = [this] { addInstrument(); };
    packList->onSelect = [this] (int row) { showPack (PackLibrary::getInstance().getPacks()[static_cast<size_t> (row)].id); };
    soundList->onSelect = [this] (int row) { context.playSound (getPack()->getFile (getPack()->sounds[row])); };
    soundList->onRemove = [this] (int row)
    { PackLibrary::getInstance().change (packId, [row] (SoundPack& pack) { pack.sounds.remove (row); }); };
    instrumentList->onSelect = [this] (int row) { showInstrument (getPack()->instruments[static_cast<size_t> (row)].id); };
    instrumentList->onRemove = [this] (int row)
    {
        const juce::String name = getPack()->instruments[static_cast<size_t> (row)].name;
        ask (TRANS ("Delete instrument?"), name, TRANS ("Delete"),
             [this, id = getPack()->instruments[static_cast<size_t> (row)].id]
             {
                 PackLibrary::getInstance().change (
                     packId, [&id] (SoundPack& pack)
                     { std::erase_if (pack.instruments, [&id] (const PackInstrument& instrument) { return instrument.id == id; }); });
             });
    };
    octave->onClick = [this] (int key)
    {
        const std::optional<KeySounds> sounds = getKeySounds();
        if (sounds.has_value() && sounds->files[static_cast<size_t> (key)].isNotEmpty())
        {
            playKey (KeySounds::kLowestKey + key);
            return;
        }

        chooseKeySound (key);
    };
    octave->onMenu = [this] (int key) { showKeyMenu (key); };
    packName.onFocusLost = [this]
    {
        const juce::String name = packName.getText().trim();
        if (name.isEmpty())
        {
            refresh();
            return;
        }
        PackLibrary::getInstance().change (packId, [&name] (SoundPack& pack) { pack.name = name; });
    };
    packAuthor.onFocusLost = [this]
    { PackLibrary::getInstance().change (packId, [this] (SoundPack& pack) { pack.author = packAuthor.getText().trim(); }); };
    instrumentName.onFocusLost = [this]
    {
        const juce::String name = instrumentName.getText().trim();
        if (name.isEmpty())
        {
            refresh();
            return;
        }
        changeInstrument ([&name] (PackInstrument& instrument) { instrument.name = name; });
    };
    playsToEnd.onClick = [this]
    {
        const bool isOn = playsToEnd.getToggleState();
        changeInstrument ([isOn] (PackInstrument& instrument) { instrument.playsToEnd = isOn; });
    };
    addInstrumentKeys();

    keyboard.setAvailableRange (24, 108);
    keyboard.setLowestVisibleKey (36);
    keyboard.setOctaveForMiddleC (4);
    keyboard.setScrollButtonsVisible (false);
    keyboardState.addListener (this);
    PackLibrary::getInstance().addChangeListener (this);
    const std::vector<SoundPack>& packs = PackLibrary::getInstance().getPacks();
    setSize (kWidth, kHeight);
    showPack (packs.empty() ? juce::String() : packs.front().id);
}

PackMaker::~PackMaker()
{
    PackLibrary::getInstance().removeChangeListener (this);
    keyboardState.removeListener (this);
}

juce::DialogWindow* PackMaker::launch (UiContext& context, juce::Component& centre, const juce::String& packId)
{
    std::unique_ptr<PackMaker> maker = std::make_unique<PackMaker> (context);
    if (packId.isNotEmpty())
    {
        maker->showPack (packId);
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (maker.release());
    options.dialogTitle = TRANS ("Pack maker");
    options.dialogBackgroundColour = centre.findColour (themePanel);
    options.componentToCentreAround = &centre;
    options.useNativeTitleBar = true;
    options.resizable = false;
    return options.launchAsync();
}

void PackMaker::addInstrumentKeys()
{
    const std::vector<io::InstrumentTransposition>& keys = io::getInstrumentKeys();
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const juce::String name = keys[i].key.isEmpty() ? juce::String ("C") : keys[i].key;
        const juce::String example = getKeyExample (keys[i].chromatic);
        instrumentKey.addItem (example.isEmpty() ? name : name + "  (" + example + ")", static_cast<int> (i) + 1);
    }
    instrumentKey.setTooltip (TRANS ("The key the instrument is built in. In exported sheet music, its notes are written the way players of "
                                     "this instrument read them. The sound does not change."));
    instrumentKey.setWantsKeyboardFocus (false);
    instrumentKey.onChange = [this]
    {
        const size_t index = static_cast<size_t> (juce::jmax (0, instrumentKey.getSelectedItemIndex()));
        const int transposition = io::getInstrumentKeys()[index].chromatic;
        changeInstrument ([transposition] (PackInstrument& instrument) { instrument.transposition = transposition; });
    };
    addChildComponent (instrumentKey);
}

void PackMaker::changeInstrument (const std::function<void (PackInstrument&)>& edit)
{
    PackLibrary::getInstance().change (packId,
                                       [this, &edit] (SoundPack& pack)
                                       {
                                           PackInstrument* instrument = pack.findInstrument (instrumentId);
                                           if (instrument != nullptr)
                                           {
                                               edit (*instrument);
                                           }
                                       });
}

const PackInstrument* PackMaker::getInstrument() const
{
    const SoundPack* pack = getPack();
    return pack != nullptr ? pack->findInstrument (instrumentId) : nullptr;
}

std::optional<KeySounds> PackMaker::getKeySounds() const
{
    const PackInstrument* instrument = getInstrument();
    return instrument != nullptr ? std::optional<KeySounds> (getPack()->getKeySounds (*instrument)) : std::nullopt;
}

void PackMaker::showPack (const juce::String& id)
{
    packId = id;
    const SoundPack* pack = getPack();
    instrumentId = pack != nullptr && !pack->instruments.empty() ? pack->instruments.front().id : juce::String();
    refresh();
}

void PackMaker::showInstrument (const juce::String& id)
{
    instrumentId = id;
    refresh();
}

void PackMaker::refresh()
{
    const std::vector<SoundPack>& packs = PackLibrary::getInstance().getPacks();
    juce::StringArray names;
    int selected = -1;
    for (size_t i = 0; i < packs.size(); ++i)
    {
        names.add (packs[i].name);
        selected = packs[i].id == packId ? static_cast<int> (i) : selected;
    }
    if (selected < 0 && !packs.empty())
    {
        showPack (packs.front().id);
        return;
    }
    packList->show (names, selected);

    const SoundPack* pack = getPack();
    for (juce::Component* child :
         std::initializer_list<juce::Component*>{soundList.get(), instrumentList.get(), &deleteButton, &exportButton, &addSoundsButton,
                                                 &newInstrumentButton, &packName, &packAuthor})
    {
        child->setVisible (pack != nullptr);
    }

    juce::StringArray sounds;
    juce::StringArray instruments;
    int selectedInstrument = -1;
    if (pack != nullptr)
    {
        for (const juce::String& sound : pack->sounds)
        {
            sounds.add (getSoundName (sound));
        }
        if (pack->findInstrument (instrumentId) == nullptr)
        {
            instrumentId = pack->instruments.empty() ? juce::String() : pack->instruments.front().id;
        }
        for (const PackInstrument& instrument : pack->instruments)
        {
            selectedInstrument = instrument.id == instrumentId ? instruments.size() : selectedInstrument;
            instruments.add (instrument.name);
        }
        for (const std::pair<juce::TextEditor*, juce::String>& field :
             {std::pair<juce::TextEditor*, juce::String>{&packName, pack->name}, {&packAuthor, pack->author}})
        {
            if (!field.first->hasKeyboardFocus (true))
            {
                field.first->setText (field.second, false);
            }
        }
        exportButton.setEnabled (!pack->isEmpty());
    }
    soundList->show (sounds, -1);
    instrumentList->show (instruments, selectedInstrument);

    const PackInstrument* instrument = getInstrument();
    for (juce::Component* child : std::initializer_list<juce::Component*>{octave.get(), &instrumentName, &playsToEnd, &instrumentKey, &keyboard})
    {
        child->setVisible (instrument != nullptr);
    }
    if (instrument != nullptr)
    {
        octave->show (instrument->files);
        playsToEnd.setToggleState (instrument->playsToEnd, juce::dontSendNotification);
        const std::vector<io::InstrumentTransposition>& keys = io::getInstrumentKeys();
        const int wanted = io::findInstrumentKey (instrument->transposition).chromatic;
        const std::vector<io::InstrumentTransposition>::const_iterator key =
            std::ranges::find (keys, wanted, &io::InstrumentTransposition::chromatic);
        instrumentKey.setSelectedItemIndex (static_cast<int> (key - keys.begin()), juce::dontSendNotification);
        if (!instrumentName.hasKeyboardFocus (true))
        {
            instrumentName.setText (instrument->name, false);
        }
    }
    repaint();
}

void PackMaker::addPack()
{
    showPack (PackLibrary::getInstance().create (TRANS ("My pack")));
    packName.grabKeyboardFocus();
    packName.selectAll();
}

void PackMaker::addInstrument()
{
    showInstrument (PackLibrary::getInstance().addInstrument (packId, TRANS ("My instrument")));
    instrumentName.grabKeyboardFocus();
    instrumentName.selectAll();
}

void PackMaker::chooseSounds()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Add sounds"), juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   getSoundWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, id = packId] (const juce::FileChooser& result)
                          { PackLibrary::getInstance().addSounds (id, result.getResults()); });
}

void PackMaker::chooseKeySound (int key)
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a sound for this key"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory), getSoundWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, key] (const juce::FileChooser& result)
                          {
                              if (result.getResult().existsAsFile())
                              {
                                  setKeySound (key, result.getResult());
                              }
                          });
}

void PackMaker::setKeySound (int key, const juce::File& file)
{
    if (!PackLibrary::getInstance().setKeySound (packId, instrumentId, key, file))
    {
        showError (TRANS ("Could not read the sound"), file.getFileName());
        return;
    }
    if (file != juce::File())
    {
        playKey (KeySounds::kLowestKey + key);
    }
}

void PackMaker::showKeyMenu (int key)
{
    const juce::Component::SafePointer<PackMaker> self (this);
    const PackInstrument* instrument = getInstrument();
    const bool hasSound = instrument != nullptr && instrument->files[static_cast<size_t> (key)].isNotEmpty();
    juce::PopupMenu menu;
    menu.addItem (TRANS ("Choose sound..."),
                  [self, key]
                  {
                      if (self != nullptr)
                      {
                          self->chooseKeySound (key);
                      }
                  });
    menu.addItem (TRANS ("Remove sound"), hasSound, false,
                  [self, key]
                  {
                      if (self != nullptr)
                      {
                          self->setKeySound (key, {});
                      }
                  });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*octave).withMousePosition());
}

void PackMaker::playKey (int key)
{
    const std::optional<KeySounds> sounds = getKeySounds();
    if (sounds.has_value() && !sounds->isEmpty())
    {
        playPackKey (context, *sounds, key);
    }
}

void PackMaker::handleNoteOn (juce::MidiKeyboardState*, int, int key, float) { playKey (key); }

void PackMaker::chooseImport()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Import pack"), juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                                   "*" + kPackExtension);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& result)
                          {
                              if (result.getResult().existsAsFile())
                              {
                                  importPack (result.getResult());
                              }
                          });
}

void PackMaker::importPack (const juce::File& file)
{
    juce::String error;
    const std::optional<SoundPack> pack = PackLibrary::readPack (file, error);
    if (!pack.has_value())
    {
        showError (TRANS ("Could not import the pack"), error);
        return;
    }
    if (PackLibrary::getInstance().find (pack->id) != nullptr)
    {
        askToReplace (*pack, file);
        return;
    }

    finishImport (*pack, file);
}

void PackMaker::askToReplace (const SoundPack& pack, const juce::File& file)
{
    ask (TRANS ("Replace the pack?"), TRANS ("You already have this pack. Importing replaces your version:") + "\n" + pack.name,
         TRANS ("Replace"), [this, pack, file] { finishImport (pack, file); });
}

void PackMaker::finishImport (const SoundPack& pack, const juce::File& file)
{
    const juce::Result result = PackLibrary::getInstance().importPack (file);
    if (result.failed())
    {
        showError (TRANS ("Could not import the pack"), result.getErrorMessage());
        return;
    }

    showPack (pack.id);
}

void PackMaker::chooseExport()
{
    const SoundPack* pack = getPack();
    if (pack == nullptr)
        return;

    const juce::File suggestion = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                                      .getChildFile (juce::File::createLegalFileName (pack->name) + kPackExtension);
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Export pack"), suggestion, "*" + kPackExtension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, id = packId] (const juce::FileChooser& result)
                          {
                              if (result.getResult() == juce::File())
                                  return;

                              const juce::File target = result.getResult().withFileExtension (kPackExtension);
                              const juce::Result written = PackLibrary::getInstance().exportPack (id, target);
                              if (written.failed())
                              {
                                  showError (TRANS ("Could not export the pack"), written.getErrorMessage());
                              }
                          });
}

void PackMaker::askToDeletePack()
{
    const SoundPack* pack = getPack();
    if (pack == nullptr)
        return;

    ask (TRANS ("Delete pack?"),
         pack->name + "\n\n" + TRANS ("Its sounds are deleted too. Songs keep the sounds that were saved inside them."), TRANS ("Delete"),
         [id = packId] { PackLibrary::getInstance().remove (id); });
}

void PackMaker::ask (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()> onAccept)
{
    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (title)
            .withMessage (message)
            .withButton (juce::MessageBoxButtonOptions (action, kAccepted))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), 0).withRole (juce::MessageBoxButtonRole::cancel))
            .withParentComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (options,
                                                     [onAccept = std::move (onAccept)] (int result)
                                                     {
                                                         if (result == kAccepted)
                                                         {
                                                             onAccept();
                                                         }
                                                     });
}

void PackMaker::showError (const juce::String& title, const juce::String& message)
{
    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::WarningIcon)
            .withTitle (title)
            .withMessage (message)
            .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0).withRole (juce::MessageBoxButtonRole::cancel))
            .withParentComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (options, nullptr);
}

bool PackMaker::isInterestedInFileDrag (const juce::StringArray& files)
{
    const bool hasPack = files.size() == 1 && files[0].endsWithIgnoreCase (kPackExtension);
    return hasPack || (getPack() != nullptr && !findSoundFiles (files).empty());
}

void PackMaker::fileDragMove (const juce::StringArray&, int x, int y)
{
    const bool isOverKeys = octave->isVisible() && octave->getBounds().contains (x, y);
    octave->highlight (isOverKeys ? octave->findKey (juce::Point<int> (x, y) - octave->getPosition()) : -1);
}

void PackMaker::fileDragExit (const juce::StringArray&) { octave->highlight (-1); }

void PackMaker::filesDropped (const juce::StringArray& files, int x, int y)
{
    octave->highlight (-1);
    if (files[0].endsWithIgnoreCase (kPackExtension))
    {
        importPack (juce::File (files[0]));
        return;
    }

    juce::Array<juce::File> sounds;
    for (const Asset& asset : findSoundFiles (files))
    {
        sounds.add (juce::File (asset.value));
    }
    const juce::Point<int> position (x, y);
    const int first =
        octave->isVisible() && octave->getBounds().contains (position) ? octave->findKey (position - octave->getPosition()) : -1;
    if (first < 0)
    {
        PackLibrary::getInstance().addSounds (packId, sounds);
        return;
    }
    for (int i = 0; i < sounds.size() && first + i < KeySounds::kNumKeys; ++i)
    {
        setKeySound (first + i, sounds[i]);
    }
}

void PackMaker::lookAndFeelChanged()
{
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd8dde2));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff22272c));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, findColour (themeAccent).withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, findColour (themeAccent).withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
}

void PackMaker::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    if (getPack() == nullptr)
    {
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText (
            TRANS ("A pack is a collection of your own sounds and instruments. You can use it in every song and share it with "
                   "others as one file."),
            emptyArea.withSizeKeepingCentre (420, 90), juce::Justification::centred, 4, 1.0f);
        return;
    }

    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (TRANS ("Sounds"), soundsLabel, juce::Justification::centredLeft);
    g.drawText (TRANS ("Instruments"), instrumentsLabel, juce::Justification::centredLeft);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (TRANS ("Pack name"), nameLabel, juce::Justification::centredLeft);
    g.drawText (TRANS ("Made by"), authorLabel, juce::Justification::centredLeft);
    if (getInstrument() != nullptr)
    {
        g.drawText (TRANS ("Key:"), keyLabel, juce::Justification::centredLeft);
    }
    const juce::String hint =
        getInstrument() != nullptr
            ? TRANS ("Give the keys of one octave a sound: click a key or drop files on it. All other keys play these "
                     "sounds higher or lower. Try it on the keyboard below.")
            : TRANS ("An instrument plays your sounds on the keys of a piano.");
    g.drawFittedText (hint, keysHint, juce::Justification::centredLeft, 2, 1.0f);
}

void PackMaker::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    juce::Rectangle<int> sidebar = area.removeFromLeft (kSidebarWidth);
    area.removeFromLeft (kMargin);
    emptyArea = area;
    importButton.setBounds (sidebar.removeFromBottom (kButtonHeight));
    sidebar.removeFromBottom (6);
    newPackButton.setBounds (sidebar.removeFromBottom (kButtonHeight));
    sidebar.removeFromBottom (10);
    packList->setBounds (sidebar);

    juce::Rectangle<int> labels = area.removeFromTop (18);
    juce::Rectangle<int> header = area.removeFromTop (kButtonHeight);
    exportButton.setBounds (header.removeFromRight (110));
    header.removeFromRight (8);
    deleteButton.setBounds (header.removeFromRight (120));
    header.removeFromRight (16);
    packName.setBounds (header.removeFromLeft (header.getWidth() / 2 - 4));
    header.removeFromLeft (8);
    packAuthor.setBounds (header);
    nameLabel = labels.withX (packName.getX()).withWidth (packName.getWidth());
    authorLabel = labels.withX (packAuthor.getX()).withWidth (packAuthor.getWidth());

    area.removeFromTop (14);
    juce::Rectangle<int> row = area.removeFromTop (kButtonHeight);
    addSoundsButton.setBounds (row.removeFromRight (150));
    soundsLabel = row;
    area.removeFromTop (6);
    soundList->setBounds (area.removeFromTop (114));

    area.removeFromTop (14);
    row = area.removeFromTop (kButtonHeight);
    newInstrumentButton.setBounds (row.removeFromRight (150));
    instrumentsLabel = row;
    area.removeFromTop (6);
    instrumentList->setBounds (area.removeFromLeft (170));
    area.removeFromLeft (12);
    row = area.removeFromTop (kButtonHeight);
    instrumentName.setBounds (row.removeFromLeft (row.getWidth() / 2 - 6));
    row.removeFromLeft (12);
    playsToEnd.setBounds (row);
    area.removeFromTop (6);
    row = area.removeFromTop (kButtonHeight);
    keyLabel = row.removeFromLeft (90);
    instrumentKey.setBounds (row);
    keysHint = area.removeFromTop (44);
    octave->setBounds (area.removeFromTop (kOctaveHeight));
    area.removeFromTop (8);
    keyboard.setBounds (area.removeFromTop (kKeyboardHeight));
    keyboard.setKeyWidth (static_cast<float> (keyboard.getWidth()) / 35.0f);
}
} // namespace syntra
