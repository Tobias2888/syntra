#include "ui/UserPresets.h"

#include "ui/NameText.h"
#include "ui/PluginLibrary.h"

namespace syntra
{
namespace
{
    constexpr int kConfirmed = 1;
    constexpr int kMaxNameLength = 80;
    constexpr int kNameHeight = 26;
    const juce::String kExtension (".xml");
    const juce::String kProcessorTag ("PROCESSOR");
    const juce::String kTrackTag ("TRACK");
    const juce::String kSlotTag ("SLOT");

    juce::File& getChosenFolder()
    {
        static juce::File folder;
        return folder;
    }

    juce::File getKindFolder (const juce::String& kind)
    {
        if (kind == kTrackPresets)
            return getPresetFolder().getChildFile (kind);

        const juce::String name = juce::File::createLegalFileName (kind.fromLastOccurrenceOf ("/", false, false)).getLastCharacters (40);
        return getPresetFolder().getChildFile (name + " " + juce::String::toHexString (kind.hashCode64()));
    }

    juce::String cleanName (const juce::String& name)
    {
        return juce::File::createLegalFileName (name.trim()).substring (0, kMaxNameLength).trim().trimCharactersAtStart (".");
    }

    juce::File getPresetFile (const juce::String& kind, const juce::String& name)
    {
        return getKindFolder (kind).getChildFile (cleanName (name) + kExtension);
    }

    juce::AudioProcessor* findProcessor (UiContext& context, const ProcessorPlace& place)
    {
        return place.insert >= 0 ? context.engine.getSlotProcessor (place.insert, place.slot)
                                 : context.engine.getChannelProcessor (place.channelId);
    }

    juce::String getProcessorType (UiContext& context, const ProcessorPlace& place)
    {
        if (place.insert < 0)
            return context.project.findChannel (place.channelId).getProcessorType();

        return context.project.getInsert (place.insert).getSlot (place.slot).getProcessorType();
    }
} // namespace

void setPresetFolder (const juce::File& folder) { getChosenFolder() = folder; }

juce::File getPresetFolder()
{
    if (getChosenFolder() != juce::File())
        return getChosenFolder();

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Presets");
}

juce::StringArray getUserPresets (const juce::String& kind)
{
    juce::StringArray names;
    for (const juce::File& file : getKindFolder (kind).findChildFiles (juce::File::findFiles, false, "*" + kExtension))
    {
        names.add (file.getFileNameWithoutExtension());
    }
    names.sortNatural();
    return names;
}

juce::String findFreePresetName (const juce::String& kind, const juce::String& name)
{
    const juce::String cleaned = cleanName (name);
    const juce::String base = cleaned.isNotEmpty() ? cleaned : TRANS ("My preset");
    juce::String result = base;
    for (int number = 2; getPresetFile (kind, result).exists(); ++number)
    {
        result = base.substring (0, kMaxNameLength - 6).trim() + " " + juce::String (number);
    }
    return result;
}

bool saveUserPreset (const juce::String& kind, const juce::String& name, const juce::XmlElement& preset)
{
    if (kind.isEmpty() || cleanName (name).isEmpty())
        return false;

    const juce::File file = getPresetFile (kind, name);
    return file.getParentDirectory().createDirectory().wasOk() && preset.writeTo (file);
}

std::unique_ptr<juce::XmlElement> loadUserPreset (const juce::String& kind, const juce::String& name)
{
    return juce::parseXML (getPresetFile (kind, name));
}

bool deleteUserPreset (const juce::String& kind, const juce::String& name) { return getPresetFile (kind, name).deleteFile(); }

std::unique_ptr<juce::XmlElement> captureProcessor (UiContext& context, const ProcessorPlace& place)
{
    juce::AudioProcessor* processor = findProcessor (context, place);
    if (processor == nullptr)
        return nullptr;

    std::unique_ptr<juce::XmlElement> preset = std::make_unique<juce::XmlElement> (kProcessorTag);
    preset->setAttribute ("type", getProcessorType (context, place));
    preset->setAttribute ("state", encodeProcessorState (*processor));
    return preset;
}

void applyProcessor (UiContext& context, const ProcessorPlace& place, const juce::XmlElement& preset)
{
    juce::AudioProcessor* processor = findProcessor (context, place);
    const juce::String state = preset.getStringAttribute ("state");
    if (processor == nullptr || state.isEmpty() || !preset.hasTagName (kProcessorTag))
        return;
    if (preset.getStringAttribute ("type") != getProcessorType (context, place))
        return;

    changeProcessorState (context, place, encodeProcessorState (*processor), state, context.beginEdit (TRANS ("Load preset")));
}

std::unique_ptr<juce::XmlElement> captureTrack (UiContext& context, int insertIndex)
{
    const MixerInsert insert = context.project.getInsert (insertIndex);
    if (!insert.isValid())
        return nullptr;

    std::unique_ptr<juce::XmlElement> preset = std::make_unique<juce::XmlElement> (kTrackTag);
    preset->setAttribute ("volume", insert.getVolume());
    preset->setAttribute ("pan", insert.getPan());
    preset->setAttribute ("stereo", insert.getStereoSep());
    for (const Slot& slot : insert.getSlots())
    {
        juce::AudioProcessor* processor = context.engine.getSlotProcessor (insertIndex, slot.getIndex());
        juce::XmlElement* stored = preset->createNewChildElement (kSlotTag);
        stored->setAttribute ("index", slot.getIndex());
        stored->setAttribute ("type", slot.getProcessorType());
        stored->setAttribute ("state", processor != nullptr ? encodeProcessorState (*processor) : slot.getProcessorState());
        stored->setAttribute ("bypassed", slot.isBypassed());
        stored->setAttribute ("mix", slot.getMix());
    }
    return preset;
}

void applyTrack (UiContext& context, int insertIndex, const juce::XmlElement& preset)
{
    MixerInsert insert = context.project.getInsert (insertIndex);
    if (!insert.isValid() || !preset.hasTagName (kTrackTag))
        return;

    for (Slot& slot : insert.getSlots())
    {
        juce::AudioProcessor* processor = context.engine.getSlotProcessor (insertIndex, slot.getIndex());
        if (processor != nullptr)
        {
            slot.setProcessorState (encodeProcessorState (*processor), nullptr);
        }
    }

    juce::UndoManager* undo = context.beginEdit (TRANS ("Load preset"));
    insert.setVolume (static_cast<float> (preset.getDoubleAttribute ("volume", insert.getVolume())), undo);
    insert.setPan (static_cast<float> (preset.getDoubleAttribute ("pan", insert.getPan())), undo);
    insert.setStereoSep (static_cast<float> (preset.getDoubleAttribute ("stereo", insert.getStereoSep())), undo);
    for (int i = 0; i < MixerInsert::kNumSlots; ++i)
    {
        insert.clearSlot (i, undo);
    }
    for (const juce::XmlElement* stored : preset.getChildWithTagNameIterator (kSlotTag))
    {
        const int index = stored->getIntAttribute ("index", -1);
        const juce::String type = stored->getStringAttribute ("type");
        if (!juce::isPositiveAndBelow (index, MixerInsert::kNumSlots) || type.isEmpty())
            continue;

        Slot slot = insert.setSlotProcessor (index, type, undo);
        slot.setProcessorState (stored->getStringAttribute ("state"), undo);
        slot.setBypassed (stored->getBoolAttribute ("bypassed"), undo);
        slot.setMix (static_cast<float> (stored->getDoubleAttribute ("mix", 1.0)), undo);
    }
}

PresetMenu::PresetMenu (UiContext& c, juce::Component& o, Source s)
    : context (c), owner (o), source (std::move (s)), button (Icon::Star, TRANS ("Own presets: save and load your own settings"))
{
    button.onClick = [this] { show(); };
    owner.addAndMakeVisible (button);
    nameEditor.setJustification (juce::Justification::centredLeft);
    owner.addChildComponent (nameEditor);
}

void PresetMenu::show()
{
    juce::PopupMenu::Options options = juce::PopupMenu::Options().withTargetComponent (button);
    if (!source.opensOwnWindow)
    {
        options = options.withParentComponent (owner.getTopLevelComponent());
    }
    createMenu().showMenuAsync (options);
}

juce::PopupMenu PresetMenu::createMenu()
{
    const juce::Component::SafePointer<juce::Component> alive (&button);
    const juce::String kind = source.getKind();
    const auto call = [this, alive, kind] (void (PresetMenu::*action) (const juce::String&), const juce::String& name)
    {
        return [this, alive, kind, action, name]
        {
            if (alive != nullptr && source.getKind() == kind)
            {
                (this->*action) (name);
            }
        };
    };
    juce::PopupMenu menu;
    juce::PopupMenu replacing;
    juce::PopupMenu deleting;
    menu.addItem (TRANS ("Save as own preset..."),
                  [this, alive]
                  {
                      if (alive != nullptr)
                      {
                          askForName();
                      }
                  });
    const juce::StringArray names = getUserPresets (kind);
    if (names.isEmpty())
        return menu;

    menu.addSeparator();
    for (const juce::String& name : names)
    {
        menu.addItem (createNameItem (name, call (&PresetMenu::load, name)));
        replacing.addItem (createNameItem (name, call (&PresetMenu::replace, name)));
        deleting.addItem (createNameItem (name, call (&PresetMenu::remove, name)));
    }
    menu.addSeparator();
    menu.addSubMenu (TRANS ("Overwrite"), replacing);
    menu.addSubMenu (TRANS ("Delete"), deleting);
    return menu;
}

void PresetMenu::askForName()
{
    const juce::String kind = source.getKind();
    const std::shared_ptr<juce::XmlElement> preset = source.capture();
    const juce::Rectangle<int> area = source.getNameArea();
    nameEditor.open (area.withSizeKeepingCentre (area.getWidth(), kNameHeight), findFreePresetName (kind, source.getName()),
                     [this, kind, preset] (const juce::String& name) { write (kind, findFreePresetName (kind, name), preset.get()); });
}

void PresetMenu::save (const juce::String& name)
{
    write (source.getKind(), findFreePresetName (source.getKind(), name), source.capture().get());
}

void PresetMenu::load (const juce::String& name)
{
    const std::unique_ptr<juce::XmlElement> preset = loadUserPreset (source.getKind(), name);
    if (preset != nullptr)
    {
        source.apply (*preset);
    }
}

void PresetMenu::replace (const juce::String& name)
{
    const std::shared_ptr<juce::XmlElement> preset = source.capture();
    confirm (TRANS ("Overwrite this preset?"), name, TRANS ("Overwrite"),
             [this, kind = source.getKind(), name, preset] { write (kind, name, preset.get()); });
}

void PresetMenu::remove (const juce::String& name)
{
    confirm (TRANS ("Delete this preset?"), name, TRANS ("Delete"), [kind = source.getKind(), name] { deleteUserPreset (kind, name); });
}

void PresetMenu::write (const juce::String& kind, const juce::String& name, const juce::XmlElement* preset)
{
    if (preset != nullptr && saveUserPreset (kind, name, *preset))
        return;
    if (context.showMessage == nullptr)
        return;

    context.showMessage (juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::WarningIcon)
                             .withTitle (TRANS ("Could not save the preset"))
                             .withMessage (name)
                             .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0)),
                         nullptr);
}

void PresetMenu::confirm (const juce::String& title, const juce::String& message, const juce::String& action,
                          std::function<void()> onConfirmed)
{
    if (context.showMessage == nullptr)
        return;

    const juce::Component::SafePointer<juce::Component> alive (&button);
    context.showMessage (juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::WarningIcon)
                             .withTitle (title)
                             .withMessage (message)
                             .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), 0).withRole (juce::MessageBoxButtonRole::cancel))
                             .withButton (juce::MessageBoxButtonOptions (action, kConfirmed).withPreferredAction()),
                         [alive, onConfirmed = std::move (onConfirmed)] (int result)
                         {
                             if (alive != nullptr && result == kConfirmed)
                             {
                                 onConfirmed();
                             }
                         });
}
} // namespace syntra
