#include "ui/BrowserPanel.h"

#include "content/InstrumentDownload.h"
#include "content/PackLibrary.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "instruments/SoundLibrary.h"
#include "ui/ChannelActions.h"
#include "ui/InstrumentSounds.h"
#include "ui/NameText.h"
#include "ui/ObjectActions.h"
#include "ui/PackAssets.h"
#include "ui/PluginLibrary.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kTabHeight = 30;
    constexpr int kTempoHeight = 28;
    constexpr int kItemHeight = 22;
    constexpr int kMaximumMatches = 300;
    const juce::Colour kInstrumentColour (0xffb388eb);
    const juce::Colour kEffectColour (0xffe07a5f);
    const juce::Colour kSoundColour (0xff81b29a);
    const juce::Colour kChannelColour (0xff5fa8d3);

    class BrowserItem : public juce::TreeViewItem
    {
    public:
        BrowserItem (const juce::String& itemText, juce::Colour itemColour) : text (itemText), colour (itemColour) {}

        std::function<void()> onSelect;
        std::function<void()> onOpen;
        std::function<void()> onMenu;
        std::function<void()> onDelete;
        std::optional<Asset> asset;

        void setText (const juce::String& newText)
        {
            text = newText;
            repaintItem();
        }

        bool mightContainSubItems() override { return getNumSubItems() > 0; }
        int getItemHeight() const override { return kItemHeight; }
        juce::String getUniqueName() const override { return asset.has_value() ? text + asset->value : text; }
        juce::var getDragSourceDescription() override { return asset.has_value() ? asset->toDescription() : juce::var(); }

        void paintItem (juce::Graphics& g, int width, int height) override
        {
            const juce::TreeView& view = *getOwnerView();
            const bool isCategory = getParentItem() != nullptr && getParentItem()->getParentItem() == nullptr;
            const juce::Rectangle<float> area = juce::Rectangle<int> (width, height).toFloat();
            g.setColour (colour);
            g.fillRoundedRectangle (area.withWidth (9.0f).withSizeKeepingCentre (9.0f, isCategory ? 9.0f : 5.0f), 2.0f);
            g.setColour (view.findColour (isCategory || isSelected() ? themeText : themeTextDim));
            g.setFont (juce::FontOptions (13.0f, isCategory ? juce::Font::bold : juce::Font::plain));
            g.drawText (text, area.withTrimmedLeft (15.0f), juce::Justification::centredLeft);
        }

        void itemClicked (const juce::MouseEvent& event) override
        {
            juce::NullCheckedInvocation::invoke (event.mods.isPopupMenu() ? onMenu : onSelect);
        }

        void itemDoubleClicked (const juce::MouseEvent&) override
        {
            if (onOpen == nullptr)
            {
                setOpen (!isOpen());
                return;
            }

            onOpen();
        }

    protected:
        juce::String text;
        juce::Colour colour;
    };

    void addToRack (UiContext& context, const Asset& asset)
    {
        addAssetChannel (context, asset, context.beginEdit (TRANS ("Add channel")));
        juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::ChannelRack);
    }

    void addToMixer (UiContext& context, const Asset& asset)
    {
        const int insert = context.getSelectedInsert();
        const int slot = addAssetEffect (context.project.getInsert (insert), -1, asset, context.beginEdit (TRANS ("Add effect")));
        juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::Mixer);
        if (slot >= 0)
        {
            juce::NullCheckedInvocation::invoke (context.openEffect, insert, slot);
        }
    }

    void showSoundMenu (UiContext& context, const juce::File& file)
    {
        juce::PopupMenu menu;
        menu.addItem (TRANS ("Edit sound") + "...",
                      [target = juce::WeakReference<UiContext> (&context), file]
                      {
                          if (target != nullptr)
                          {
                              const SoundTarget sound{SoundTarget::Kind::File, file.getFullPathName()};
                              juce::NullCheckedInvocation::invoke (target->editSound, sound);
                          }
                      });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    class FileItem final : public BrowserItem
    {
    public:
        FileItem (UiContext& c, const juce::File& f, const juce::String& name) : BrowserItem (name, kSoundColour), context (c), file (f)
        {
            isFolder = file.isDirectory();
            if (isFolder)
                return;

            asset = Asset{Asset::Kind::Sound, file.getFullPathName(), file.getFileNameWithoutExtension()};
            onSelect = [this] { context.playSound (file); };
            onOpen = [this] { addToRack (context, *asset); };
            onMenu = [this] { showSoundMenu (context, file); };
        }

        bool mightContainSubItems() override { return isFolder; }
        juce::String getUniqueName() const override { return file.getFullPathName(); }

        void itemOpennessChanged (bool isNowOpen) override
        {
            if (!isNowOpen || getNumSubItems() > 0)
                return;

            const int hidden = juce::File::ignoreHiddenFiles;
            juce::Array<juce::File> children = file.findChildFiles (juce::File::findDirectories | hidden, false);
            juce::Array<juce::File> sounds = file.findChildFiles (juce::File::findFiles | hidden, false, getSoundWildcard());
            children.sort();
            sounds.sort();
            children.addArray (sounds);
            for (const juce::File& child : children)
            {
                addSubItem (new FileItem (context, child, child.isDirectory() ? child.getFileName() : child.getFileNameWithoutExtension()));
            }
        }

    private:
        UiContext& context;
        juce::File file;
        bool isFolder = false;
    };

    BrowserItem* addCategory (juce::TreeViewItem& root, const juce::String& name, juce::Colour colour)
    {
        BrowserItem* category = new BrowserItem (name, colour);
        root.addSubItem (category);
        return category;
    }

    bool matches (const juce::String& name, const juce::String& filter) { return filter.isEmpty() || name.containsIgnoreCase (filter); }
} // namespace

class BrowserPanel::TabBar final : public juce::Component
{
public:
    explicit TabBar (BrowserPanel& p) : panel (p) { setRepaintsOnMouseActivity (true); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (themePanelHeader).darker (0.15f));
        paintTab (g, getLocalBounds().withWidth (getWidth() / 2), TRANS ("Assets"), panel.tab == Tab::Assets);
        paintTab (g, getLocalBounds().withTrimmedLeft (getWidth() / 2), TRANS ("Project"), panel.tab == Tab::Project);
    }

    void mouseDown (const juce::MouseEvent& event) override { panel.setTab (event.x < getWidth() / 2 ? Tab::Assets : Tab::Project); }

private:
    void paintTab (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, bool active) const
    {
        if (active)
        {
            g.setColour (findColour (themePanel));
            g.fillRect (area);
            g.setColour (findColour (themeAccent));
            g.fillRect (area.withHeight (2));
        }

        const bool hovered = area.contains (getMouseXYRelative());
        g.setColour (findColour (active || hovered ? themeText : themeTextDim));
        g.setFont (juce::FontOptions (13.0f, active ? juce::Font::bold : juce::Font::plain));
        g.drawText (text, area, juce::Justification::centred);
    }

    BrowserPanel& panel;
};

BrowserPanel::BrowserPanel (UiContext& c)
    : ModelView (c), tabBar (std::make_unique<TabBar> (*this)), addFolderButton (Icon::Plus, TRANS ("Add a folder with your own sounds"))
{
    setOpaque (true);
    search.setTextToShowWhenEmpty (TRANS ("Search"), findColour (themeTextDim));
    search.setFont (juce::FontOptions (13.0f));
    search.setIndents (8, 5);
    search.onTextChange = [this] { rebuild(); };
    search.onEscapeKey = [this]
    {
        search.clear();
        leaveSearch();
    };
    search.onReturnKey = [this] { leaveSearch(); };
    search.addKeyListener (this);
    addFolderButton.onClick = [this] { chooseFolder(); };
    tempoButton.setButtonText (TRANS ("Match BPM"));
    tempoButton.setTooltip (TRANS ("Sounds you drag into the playlist are stretched to the tempo of the song. Their pitch stays the same. "
                                   "Sounds without a clear beat are not changed."));
    tempoButton.setWantsKeyboardFocus (false);
    tempoButton.onClick = [this]
    {
        context.matchesTempo = tempoButton.getToggleState();
        juce::NullCheckedInvocation::invoke (context.optionsChanged);
    };
    showTempoMatching();
    tree.setRootItemVisible (false);
    tree.setIndentSize (14);
    tree.setWantsKeyboardFocus (false);
    tree.getViewport()->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true);
    tree.setDefaultOpenness (false);
    for (juce::Component* child : std::initializer_list<juce::Component*>{tabBar.get(), &search, &addFolderButton, &tempoButton, &tree})
    {
        addAndMakeVisible (child);
    }

    PluginManager::getInstance().getKnownPluginList().addChangeListener (this);
    InstrumentDownload::getInstance().addChangeListener (this);
    PackLibrary::getInstance().addChangeListener (this);
    shownProject = describeProject();
    rebuild();
}

BrowserPanel::~BrowserPanel()
{
    PackLibrary::getInstance().removeChangeListener (this);
    InstrumentDownload::getInstance().removeChangeListener (this);
    PluginManager::getInstance().getKnownPluginList().removeChangeListener (this);
    search.removeKeyListener (this);
    tree.setRootItem (nullptr);
}

bool BrowserPanel::selectFirstItem()
{
    if (tree.getSelectedItem (0) != nullptr || tree.getNumRowsInTree() == 0)
        return false;

    int row = 0;
    for (int i = tree.getNumRowsInTree(); --i >= 0 && shownFiltered;)
    {
        const BrowserItem* item = dynamic_cast<BrowserItem*> (tree.getItemOnRow (i));
        row = item != nullptr && item->onOpen != nullptr ? i : row;
    }
    tree.getItemOnRow (row)->setSelected (true, true);
    tree.scrollToKeepItemVisible (tree.getItemOnRow (row));
    return true;
}

void BrowserPanel::leaveSearch()
{
    selectFirstItem();
    if (isShowing())
    {
        grabKeyboardFocus();
    }
}

bool BrowserPanel::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (key != juce::KeyPress::downKey)
        return false;

    leaveSearch();
    return true;
}

bool BrowserPanel::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    if (mods.isCommandDown() && direction.x != 0)
    {
        setTab (direction.x < 0 ? Tab::Assets : Tab::Project);
        selectFirstItem();
        return true;
    }
    if (selectFirstItem())
        return true;

    juce::TreeViewItem* const before = tree.getSelectedItem (0);
    if (before == nullptr)
        return false;
    if (direction.y < 0 && before == tree.getItemOnRow (0))
    {
        before->setSelected (false, true);
        search.grabKeyboardFocus();
        return true;
    }

    const int sideways = direction.x < 0 ? juce::KeyPress::leftKey : juce::KeyPress::rightKey;
    const int upright = direction.y < 0 ? juce::KeyPress::upKey : juce::KeyPress::downKey;
    tree.keyPressed (juce::KeyPress (direction.x != 0 ? sideways : upright));

    const BrowserItem* item = dynamic_cast<BrowserItem*> (tree.getSelectedItem (0));
    if (item != nullptr && item != before && item->onSelect != nullptr)
    {
        const std::function<void()> select = item->onSelect;
        select();
    }
    return true;
}

bool BrowserPanel::runCommand (EditCommand command)
{
    const BrowserItem* item = dynamic_cast<BrowserItem*> (tree.getSelectedItem (0));
    if (command != EditCommand::Delete || item == nullptr || item->onDelete == nullptr)
        return false;

    const std::function<void()> action = item->onDelete;
    action();
    return true;
}

void BrowserPanel::showDeleteMenu (const juce::String& text, const std::function<void()>& action)
{
    juce::PopupMenu menu;
    menu.addItem (createMenuItem (text, TRANS ("Del")).setAction (action));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

bool BrowserPanel::enterPressed()
{
    if (selectFirstItem())
        return true;

    BrowserItem* item = dynamic_cast<BrowserItem*> (tree.getSelectedItem (0));
    if (item == nullptr)
        return false;
    if (item->onOpen == nullptr)
    {
        item->setOpen (!item->isOpen());
        return true;
    }

    const std::function<void()> open = item->onOpen;
    open();
    return true;
}

void BrowserPanel::setTab (Tab newTab)
{
    if (tab == newTab)
        return;
    if (!shownFiltered)
    {
        openness[static_cast<size_t> (tab)] = tree.getOpennessState (true);
    }

    tab = newTab;
    tree.setRootItem (nullptr);
    addFolderButton.setVisible (tab == Tab::Assets);
    tempoButton.setVisible (tab == Tab::Assets);
    resized();
    rebuild();
    tabBar->repaint();
}

void BrowserPanel::showTempoMatching() { tempoButton.setToggleState (context.matchesTempo, juce::dontSendNotification); }

void BrowserPanel::paint (juce::Graphics& g) { g.fillAll (findColour (themePanel)); }

void BrowserPanel::lookAndFeelChanged() { search.applyColourToAllText (findColour (juce::TextEditor::textColourId)); }

void BrowserPanel::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    tabBar->setBounds (area.removeFromTop (kTabHeight));
    area.removeFromTop (6);
    juce::Rectangle<int> header = area.removeFromTop (28).reduced (8, 0);
    if (addFolderButton.isVisible())
    {
        addFolderButton.setBounds (header.removeFromRight (28));
        header.removeFromRight (4);
    }
    search.setBounds (header);
    area.removeFromTop (6);
    if (tempoButton.isVisible())
    {
        tempoButton.changeWidthToFitText();
        tempoButton.setBounds (area.removeFromBottom (kTempoHeight).reduced (6, 2).removeFromRight (tempoButton.getWidth()));
    }
    tree.setBounds (area.withTrimmedLeft (2));
}

juce::String BrowserPanel::describeProject() const
{
    juce::String description;
    for (const Pattern& pattern : getListedPatterns (context.project))
    {
        description << pattern.getId() << pattern.getName() << pattern.getColourValue().toString();
    }
    for (const Channel& channel : context.project.getChannels())
    {
        description << channel.getId() << channel.getName() << channel.getColourValue().toString();
    }

    return description;
}

void BrowserPanel::modelChanged()
{
    const juce::String description = describeProject();
    if (description == shownProject)
        return;

    shownProject = description;
    if (tab == Tab::Project)
    {
        rebuild();
    }
}

void BrowserPanel::rebuild()
{
    const juce::String filter = search.getText().trim();
    std::unique_ptr<juce::XmlElement>& saved = openness[static_cast<size_t> (tab)];
    if (tree.getRootItem() != nullptr && !shownFiltered)
    {
        saved = tree.getOpennessState (true);
    }

    tree.setRootItem (nullptr);
    downloadItem = nullptr;
    root = std::make_unique<BrowserItem> ("root", juce::Colours::transparentBlack);
    if (tab == Tab::Assets)
    {
        buildAssets (filter);
    }
    else
    {
        buildProject (filter);
    }

    tree.setRootItem (root.get());
    shownFiltered = filter.isNotEmpty();
    for (int i = 0; i < root->getNumSubItems(); ++i)
    {
        root->getSubItem (i)->setOpen (true);
    }
    if (!shownFiltered && saved != nullptr)
    {
        tree.restoreOpennessState (*saved, true);
    }
}

void BrowserPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    BrowserItem* status = dynamic_cast<BrowserItem*> (downloadItem);
    if (source == &InstrumentDownload::getInstance() && status != nullptr && !SoundLibrary::getInstance().isInstalled())
    {
        status->setText (getSoundsStatus());
        return;
    }
    if (tab == Tab::Assets)
    {
        rebuild();
    }
}

void BrowserPanel::buildInstruments (juce::TreeViewItem& category, const juce::String& filter)
{
    if (!SoundLibrary::getInstance().isInstalled())
    {
        BrowserItem* item = new BrowserItem (getSoundsStatus(), findColour (themeAccent));
        item->onSelect = [] { downloadSounds(); };
        item->onOpen = item->onSelect;
        category.addSubItem (item);
        downloadItem = item;
    }

    juce::TreeViewItem* parent = &category;
    juce::String shownGroup;
    for (const InstrumentAsset& instrument : getInstrumentAssets())
    {
        if (!matches (instrument.searchText, filter))
            continue;
        if (filter.isEmpty() && instrument.group != shownGroup)
        {
            shownGroup = instrument.group;
            parent = new BrowserItem (shownGroup, kInstrumentColour);
            category.addSubItem (parent);
        }

        BrowserItem* item = new BrowserItem (instrument.asset.name, kInstrumentColour);
        item->asset = instrument.asset;
        item->onSelect = [this, asset = instrument.asset] { playInstrument (context, asset); };
        item->onOpen = [this, asset = instrument.asset] { addToRack (context, asset); };
        parent->addSubItem (item);
    }
}

void BrowserPanel::addMatchingSounds (juce::TreeViewItem& category, const juce::Array<juce::File>& folders, const juce::String& filter)
{
    for (const juce::File& folder : folders)
    {
        for (const juce::DirectoryEntry& entry :
             juce::RangedDirectoryIterator (folder, true, getSoundWildcard(), juce::File::findFiles | juce::File::ignoreHiddenFiles))
        {
            const juce::File file = entry.getFile();
            if (category.getNumSubItems() >= kMaximumMatches)
                return;
            if (matches (file.getFileNameWithoutExtension(), filter))
            {
                category.addSubItem (new FileItem (context, file, file.getFileNameWithoutExtension()));
            }
        }
    }
}

void BrowserPanel::buildPacks (juce::TreeViewItem& category, bool showsInstruments, const juce::String& filter)
{
    const juce::Colour colour = showsInstruments ? kInstrumentColour : kSoundColour;
    BrowserItem* packs = nullptr;
    if (filter.isEmpty())
    {
        packs = new BrowserItem (TRANS ("Packs"), colour);
        category.addSubItem (packs);
    }

    for (const SoundPack& pack : PackLibrary::getInstance().getPacks())
    {
        const std::vector<Asset> assets = showsInstruments ? getPackInstruments (pack) : getPackSounds (pack);
        if (assets.empty())
            continue;

        juce::TreeViewItem* parent = &category;
        if (packs != nullptr)
        {
            BrowserItem* item = new BrowserItem (pack.name, colour);
            item->onMenu = [this, id = pack.id]
            {
                juce::PopupMenu menu;
                menu.addItem (TRANS ("Edit pack") + "...", [this, id] { juce::NullCheckedInvocation::invoke (context.showPackMaker, id); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            };
            packs->addSubItem (item);
            parent = item;
        }
        for (const Asset& asset : assets)
        {
            if (!matches (asset.name + "\n" + pack.name, filter))
                continue;

            BrowserItem* item = new BrowserItem (asset.name, colour);
            item->asset = asset;
            item->onSelect = [this, asset]
            {
                if (asset.kind == Asset::Kind::Sound)
                {
                    context.playSound (juce::File (asset.value));
                }
                else
                {
                    playInstrument (context, asset);
                }
            };
            item->onOpen = [this, asset] { addToRack (context, asset); };
            parent->addSubItem (item);
        }
    }
    if (packs != nullptr && packs->getNumSubItems() == 0)
    {
        BrowserItem* item = new BrowserItem (TRANS ("Make or import a pack") + "...", colour.withAlpha (0.5f));
        item->onOpen = [this] { juce::NullCheckedInvocation::invoke (context.showPackMaker, juce::String()); };
        item->onSelect = item->onOpen;
        packs->addSubItem (item);
    }
}

void BrowserPanel::buildPlugins (juce::TreeViewItem& category, Asset::Kind kind, const juce::String& filter)
{
    const bool isInstrument = kind == Asset::Kind::Instrument;
    const juce::Colour colour = isInstrument ? kInstrumentColour : kEffectColour;
    const std::vector<Asset> assets = getPluginAssets (kind);
    if (assets.empty())
    {
        if (filter.isEmpty())
        {
            BrowserItem* item = new BrowserItem (TRANS ("Add plugins") + "...", colour.withAlpha (0.5f));
            item->onOpen = [this] { juce::NullCheckedInvocation::invoke (context.showPluginSettings); };
            item->onSelect = item->onOpen;
            category.addSubItem (item);
        }
        return;
    }

    juce::TreeViewItem* parent = &category;
    if (filter.isEmpty())
    {
        parent = new BrowserItem (TRANS ("Plugins"), colour);
        category.addSubItem (parent);
    }
    for (const Asset& asset : assets)
    {
        if (!matches (asset.name, filter))
            continue;

        BrowserItem* item = new BrowserItem (asset.name, colour);
        item->asset = asset;
        item->onOpen = [this, asset, isInstrument]
        {
            if (isInstrument)
            {
                addToRack (context, asset);
            }
            else
            {
                addToMixer (context, asset);
            }
        };
        parent->addSubItem (item);
    }
}

void BrowserPanel::buildAssets (const juce::String& filter)
{
    BrowserItem* instruments = addCategory (*root, TRANS ("Instruments"), kInstrumentColour);
    BrowserItem* effects = addCategory (*root, TRANS ("Effects"), kEffectColour);
    buildInstruments (*instruments, filter);
    for (const BuiltinInfo& info : getBuiltins())
    {
        if (info.kind == ProcessorKind::MidiFx || isHiddenInstrument (info) || !matches (info.displayName, filter))
            continue;

        const bool isInstrument = info.kind == ProcessorKind::Instrument;
        BrowserItem* item = new BrowserItem (info.displayName, isInstrument ? kInstrumentColour : kEffectColour);
        item->asset =
            Asset{isInstrument ? Asset::Kind::Instrument : Asset::Kind::Effect, makeBuiltinProcessorType (info.typeId), info.displayName};
        if (isInstrument)
        {
            item->onOpen = [this, asset = *item->asset] { addToRack (context, asset); };
        }
        else
        {
            item->onOpen = [this, asset = *item->asset] { addToMixer (context, asset); };
        }
        (isInstrument ? instruments : effects)->addSubItem (item);
    }
    buildPacks (*instruments, true, filter);
    buildPlugins (*instruments, Asset::Kind::Instrument, filter);
    buildPlugins (*effects, Asset::Kind::Effect, filter);

    BrowserItem* sounds = addCategory (*root, TRANS ("Sounds"), kSoundColour);
    juce::Array<juce::File> folders = getSoundsFolder().findChildFiles (juce::File::findDirectories, false);
    folders.sort();
    const juce::Array<juce::File> userFolders = loadUserFolders();
    if (filter.isNotEmpty())
    {
        addMatchingSounds (*sounds, folders, filter);
        buildPacks (*sounds, false, filter);
        addMatchingSounds (*sounds, userFolders, filter);
        return;
    }

    for (const juce::File& folder : folders)
    {
        sounds->addSubItem (new FileItem (context, folder, folder.getFileName()));
    }
    buildPacks (*sounds, false, filter);

    BrowserItem* own = addCategory (*root, TRANS ("My folders"), kSoundColour);
    const juce::File music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    own->addSubItem (new FileItem (context, music, TRANS ("Music")));
    for (const juce::File& folder : userFolders)
    {
        FileItem* item = new FileItem (context, folder, folder.getFileName());
        item->onMenu = [this, folder]
        {
            const juce::Component::SafePointer<BrowserPanel> self (this);
            juce::PopupMenu menu;
            menu.addItem (TRANS ("Remove folder from the browser"),
                          [self, folder]
                          {
                              if (self != nullptr)
                              {
                                  removeUserFolder (folder);
                                  self->rebuild();
                              }
                          });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        };
        own->addSubItem (item);
    }
}

void BrowserPanel::buildProject (const juce::String& filter)
{
    BrowserItem* patterns = addCategory (*root, TRANS ("Patterns"), findColour (themeAccent));
    for (const Pattern& pattern : getListedPatterns (context.project))
    {
        if (!matches (pattern.getName(), filter))
            continue;

        BrowserItem* item = new BrowserItem (pattern.getName(), pattern.getColourValue());
        item->asset = Asset{Asset::Kind::Pattern, pattern.getId(), pattern.getName()};
        item->onSelect = [this, id = pattern.getId()] { context.selectPattern (id); };
        item->onOpen = [this] { juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::ChannelRack); };
        item->onDelete = [this, id = pattern.getId()] { askToDeletePattern (context, id); };
        item->onMenu = [this, action = item->onDelete] { showDeleteMenu (TRANS ("Delete pattern"), action); };
        patterns->addSubItem (item);
    }

    BrowserItem* channels = addCategory (*root, TRANS ("Channels"), kChannelColour);
    for (const Channel& channel : context.project.getChannels())
    {
        if (!matches (channel.getName(), filter))
            continue;

        BrowserItem* item = new BrowserItem (channel.getName(), channel.getColourValue());
        item->asset = Asset{Asset::Kind::Channel, channel.getId(), channel.getName()};
        item->onSelect = [this, id = channel.getId()] { context.selectChannel (id); };
        item->onOpen = [this] { juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll); };
        item->onDelete = [this, id = channel.getId()] { askToDeleteChannel (context, id); };
        item->onMenu = [this, action = item->onDelete] { showDeleteMenu (TRANS ("Delete channel"), action); };
        channels->addSubItem (item);
    }
}

void BrowserPanel::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Add a folder with your own sounds"),
                                                   juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& result)
                          {
                              if (result.getResult().isDirectory())
                              {
                                  addUserFolder (result.getResult());
                                  rebuild();
                              }
                          });
}
} // namespace syntra
