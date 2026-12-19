#include "model/Model.h"

#include "model/Migrations.h"

namespace syntra
{
juce::String createId() { return juce::Uuid().toDashedString(); }

juce::String colourToString (juce::Colour c) { return c.toString(); }

juce::Colour colourFromString (const juce::String& s, juce::Colour fallback)
{
    if (s.isEmpty())
        return fallback;
    return juce::Colour::fromString (s);
}

namespace
{
    template <typename Wrapper> std::vector<Wrapper> childrenOfType (const juce::ValueTree& parent, const juce::Identifier& type)
    {
        std::vector<Wrapper> result;
        if (!parent.isValid())
            return result;
        result.reserve ((size_t) parent.getNumChildren());
        for (const auto& child : parent)
            if (child.hasType (type))
                result.emplace_back (child);
        return result;
    }

    juce::ValueTree findChildById (const juce::ValueTree& parent, const juce::Identifier& type, const juce::String& id)
    {
        if (!parent.isValid() || id.isEmpty())
            return {};
        for (const auto& child : parent)
            if (child.hasType (type) && child[ids::id].toString() == id)
                return child;
        return {};
    }

    const juce::Colour kChannelColours[] = {
        juce::Colour (0xff5fa8d3), juce::Colour (0xffe07a5f), juce::Colour (0xff81b29a), juce::Colour (0xfff2cc8f),
        juce::Colour (0xffb388eb), juce::Colour (0xff4ecdc4), juce::Colour (0xffff6b9d), juce::Colour (0xffc7d36f),
    };
} // namespace

// ---- Note / NoteList ---------------------------------------------------------------------------
juce::ValueTree Note::create (juce::int64 start, juce::int64 length, int key, float velocity)
{
    juce::ValueTree t (ids::NOTE);
    t.setProperty (ids::start, juce::jmax ((juce::int64) 0, start), nullptr);
    t.setProperty (ids::length, juce::jmax ((juce::int64) 1, length), nullptr);
    t.setProperty (ids::key, juce::jlimit (0, 127, key), nullptr);
    t.setProperty (ids::velocity, juce::jlimit (0.0f, 1.0f, velocity), nullptr);
    return t;
}

std::vector<Note> NoteList::getNotes() const { return childrenOfType<Note> (tree, ids::NOTE); }

Note NoteList::addNote (juce::int64 start, juce::int64 length, int key, float velocity, juce::UndoManager* um)
{
    auto t = Note::create (start, length, key, velocity);
    tree.appendChild (t, um);
    return Note (t);
}

void NoteList::removeNote (const Note& n, juce::UndoManager* um) { tree.removeChild (n.getTree(), um); }

void NoteList::clear (juce::UndoManager* um) { tree.removeAllChildren (um); }

// ---- Pattern -----------------------------------------------------------------------------------
void NoteList::setSolo (bool v, juce::UndoManager* um)
{
    if (v)
    {
        set (ids::solo, true, um);
        return;
    }

    tree.removeProperty (ids::solo, um);
}

bool Pattern::hasSolo() const
{
    const std::vector<NoteList> lists = getNoteLists();
    return std::any_of (lists.begin(), lists.end(), [] (const NoteList& list) { return list.isSolo(); });
}

std::vector<NoteList> Pattern::getNoteLists() const { return childrenOfType<NoteList> (tree, ids::NOTELIST); }

NoteList Pattern::getNoteList (const juce::String& channelId, bool create, juce::UndoManager* um)
{
    for (const auto& child : tree)
        if (child.hasType (ids::NOTELIST) && child[ids::channelId].toString() == channelId)
            return NoteList (child);

    if (!create)
        return {};

    juce::ValueTree t (ids::NOTELIST);
    t.setProperty (ids::channelId, channelId, nullptr);
    tree.appendChild (t, um);
    return NoteList (t);
}

// ---- Automation --------------------------------------------------------------------------------
std::vector<AutomationPoint> Automation::getPoints() const { return childrenOfType<AutomationPoint> (tree, ids::POINT); }

AutomationPoint Automation::addPoint (juce::int64 tick, float value, juce::UndoManager* um)
{
    juce::ValueTree t (ids::POINT);
    t.setProperty (ids::tick, juce::jmax ((juce::int64) 0, tick), nullptr);
    t.setProperty (ids::value, juce::jlimit (0.0f, 1.0f, value), nullptr);

    int insertIndex = tree.getNumChildren();
    for (int i = 0; i < tree.getNumChildren(); ++i)
    {
        if ((juce::int64) tree.getChild (i)[ids::tick] > tick)
        {
            insertIndex = i;
            break;
        }
    }
    tree.addChild (t, insertIndex, um);
    return AutomationPoint (t);
}

void Automation::removePoint (const AutomationPoint& p, juce::UndoManager* um) { tree.removeChild (p.getTree(), um); }

// ---- MixerInsert -------------------------------------------------------------------------------
std::vector<MidiEffect> Channel::getMidiEffects() const { return childrenOfType<MidiEffect> (tree, ids::MIDI_FX); }

MidiEffect Channel::addMidiEffect (const juce::String& processorType, juce::UndoManager* um)
{
    juce::ValueTree effect (ids::MIDI_FX);
    effect.setProperty (ids::type, processorType, nullptr);
    tree.appendChild (effect, um);
    return MidiEffect (effect);
}

void Channel::removeMidiEffect (int index, juce::UndoManager* um)
{
    const std::vector<MidiEffect> effects = getMidiEffects();
    if (juce::isPositiveAndBelow (index, static_cast<int> (effects.size())))
    {
        tree.removeChild (effects[static_cast<size_t> (index)].getTree(), um);
    }
}

std::vector<Slot> MixerInsert::getSlots() const { return childrenOfType<Slot> (tree, ids::SLOT); }

Slot MixerInsert::getSlot (int slotIndex) const
{
    for (const auto& child : tree)
        if (child.hasType (ids::SLOT) && (int) child[ids::index] == slotIndex)
            return Slot (child);
    return {};
}

Slot MixerInsert::setSlotProcessor (int slotIndex, const juce::String& processorType, juce::UndoManager* um)
{
    jassert (slotIndex >= 0 && slotIndex < kNumSlots);
    clearSlot (slotIndex, um);
    juce::ValueTree t (ids::SLOT);
    t.setProperty (ids::index, slotIndex, nullptr);
    t.setProperty (ids::processorType, processorType, nullptr);
    t.setProperty (ids::mix, 1.0f, nullptr);
    tree.appendChild (t, um);
    return Slot (t);
}

void MixerInsert::clearSlot (int slotIndex, juce::UndoManager* um)
{
    auto existing = getSlot (slotIndex);
    if (existing.isValid())
        tree.removeChild (existing.getTree(), um);
}

std::vector<Route> MixerInsert::getRoutes() const { return childrenOfType<Route> (tree, ids::ROUTE); }

Route MixerInsert::addRoute (int targetInsert, float level, bool sidechain, juce::UndoManager* um)
{
    juce::ValueTree t (ids::ROUTE);
    t.setProperty (ids::targetInsert, targetInsert, nullptr);
    t.setProperty (ids::level, juce::jlimit (0.0f, 1.0f, level), nullptr);
    t.setProperty (ids::isSidechain, sidechain, nullptr);
    tree.appendChild (t, um);
    return Route (t);
}

void MixerInsert::removeRoute (const Route& r, juce::UndoManager* um) { tree.removeChild (r.getTree(), um); }

// ---- Project -----------------------------------------------------------------------------------
Project::Project() : state (ids::PROJECT)
{
    state.setProperty (ids::schemaVersion, kSchemaVersion, nullptr);
    state.setProperty (ids::ppq, kPpq, nullptr);
}

Project::Project (juce::ValueTree existingState) : state (std::move (existingState)) { jassert (state.hasType (ids::PROJECT)); }

std::unique_ptr<Project> Project::createDefault()
{
    auto p = std::make_unique<Project>();
    auto& s = p->state;
    s.setProperty (ids::name, "Untitled", nullptr);
    s.setProperty (ids::bpm, 130.0, nullptr);
    s.setProperty (ids::timeSigNum, 4, nullptr);
    s.setProperty (ids::timeSigDen, 4, nullptr);
    s.setProperty (ids::swing, 0.0f, nullptr);
    s.setProperty (ids::masterVolume, 0.8f, nullptr);

    for (auto type : {ids::CHANNELS, ids::PATTERNS, ids::PLAYLIST, ids::AUDIO_FILES, ids::AUTOMATIONS, ids::TEMPO_MAP, ids::TIME_SIGS,
                      ids::MIXER, ids::CONTROLLER_MAPPINGS, ids::UI_STATE})
        p->getChild (type);

    p->addPattern ("Pattern 1", nullptr);

    auto playlist = p->getChild (ids::PLAYLIST);
    playlist.setProperty (ids::numTracks, 16, nullptr);
    for (int i = 0; i < 16; ++i)
    {
        juce::ValueTree t (ids::TRACK);
        t.setProperty (ids::index, i, nullptr);
        t.setProperty (ids::name, "Track " + juce::String (i + 1), nullptr);
        playlist.appendChild (t, nullptr);
    }

    for (int i = 0; i <= 32; ++i)
    {
        auto insert = p->addInsert (nullptr);
        insert.setName (i == 0 ? juce::String ("Master") : "Insert " + juce::String (i), nullptr);
    }

    p->undo.clearUndoHistory();
    return p;
}

juce::ValueTree Project::getChild (const juce::Identifier& type) { return state.getOrCreateChildWithName (type, nullptr); }

double Project::getBpm() const { return state.getProperty (ids::bpm, 130.0); }
void Project::setBpm (double v, juce::UndoManager* um) { state.setProperty (ids::bpm, juce::jlimit (10.0, 999.0, v), um); }
int Project::getTimeSigNumerator() const { return state.getProperty (ids::timeSigNum, 4); }
int Project::getTimeSigDenominator() const { return state.getProperty (ids::timeSigDen, 4); }
void Project::setTimeSig (int num, int den, juce::UndoManager* um)
{
    state.setProperty (ids::timeSigNum, juce::jlimit (1, 32, num), um);
    state.setProperty (ids::timeSigDen, juce::isPowerOfTwo (den) ? juce::jlimit (1, 32, den) : 4, um);
}
std::vector<TimeSigChange> Project::getTimeSigChanges() const
{
    auto list = childrenOfType<TimeSigChange> (getChildConst (ids::TIME_SIGS), ids::TIME_SIG);
    list.erase (std::remove_if (list.begin(), list.end(), [] (const TimeSigChange& c) { return c.getBar() < 1; }), list.end());
    std::sort (list.begin(), list.end(), [] (const TimeSigChange& a, const TimeSigChange& b) { return a.getBar() < b.getBar(); });
    return list;
}

void Project::setTimeSigAt (int bar, int num, int den, juce::UndoManager* um)
{
    if (bar <= 0)
    {
        setTimeSig (num, den, um);
        return;
    }
    removeTimeSigChange (bar, um);
    juce::ValueTree t (ids::TIME_SIG);
    t.setProperty (ids::bar, bar, nullptr);
    t.setProperty (ids::num, juce::jlimit (1, 32, num), nullptr);
    t.setProperty (ids::den, juce::isPowerOfTwo (den) ? juce::jlimit (1, 32, den) : 4, nullptr);
    getChild (ids::TIME_SIGS).appendChild (t, um);
}

void Project::removeTimeSigChange (int bar, juce::UndoManager* um)
{
    auto parent = getChild (ids::TIME_SIGS);
    for (int i = parent.getNumChildren(); --i >= 0;)
        if (parent.getChild (i).hasType (ids::TIME_SIG) && (int) parent.getChild (i)[ids::bar] == bar)
            parent.removeChild (i, um);
}

TimeSignatureMap::TimeSignatureMap (const Project& project)
{
    sections.front().numerator = juce::jmax (1, project.getTimeSigNumerator());
    sections.front().denominator = juce::jmax (1, project.getTimeSigDenominator());
    for (auto& change : project.getTimeSigChanges())
    {
        const auto& last = sections.back();
        if (change.getBar() <= last.bar)
            continue;
        Section s;
        s.bar = change.getBar();
        s.startTick = last.startTick + (juce::int64) (s.bar - last.bar) * last.barTicks();
        s.numerator = juce::jmax (1, change.getNumerator());
        s.denominator = juce::jmax (1, change.getDenominator());
        if (s.numerator == last.numerator && s.denominator == last.denominator)
            continue; // no change
        sections.push_back (s);
    }
}

const TimeSignatureMap::Section& TimeSignatureMap::sectionAt (juce::int64 tick) const noexcept
{
    auto it = std::upper_bound (sections.begin(), sections.end(), tick, [] (juce::int64 t, const Section& s) { return t < s.startTick; });
    return it == sections.begin() ? sections.front() : *std::prev (it);
}

const TimeSignatureMap::Section& TimeSignatureMap::sectionForBar (int bar) const noexcept
{
    auto it = std::upper_bound (sections.begin(), sections.end(), bar, [] (int b, const Section& s) { return b < s.bar; });
    return it == sections.begin() ? sections.front() : *std::prev (it);
}

juce::int64 TimeSignatureMap::tickOfBar (int bar) const noexcept
{
    const auto& s = sectionForBar (bar);
    return s.startTick + (juce::int64) (bar - s.bar) * s.barTicks();
}

int TimeSignatureMap::barAt (juce::int64 tick) const noexcept
{
    const auto& s = sectionAt (tick);
    if (tick < s.startTick)
        return s.bar - (int) ((s.startTick - tick + s.barTicks() - 1) / s.barTicks()); // before tick 0: count backwards
    return s.bar + (int) ((tick - s.startTick) / s.barTicks());
}

juce::int64 TimeSignatureMap::barStartAt (juce::int64 tick) const noexcept { return tickOfBar (barAt (tick)); }

float Project::getMasterVolume() const { return state.getProperty (ids::masterVolume, 0.8f); }
void Project::setMasterVolume (float v, juce::UndoManager* um) { state.setProperty (ids::masterVolume, juce::jlimit (0.0f, 1.0f, v), um); }
float Project::getSwing() const { return state.getProperty (ids::swing, 0.0f); }
void Project::setSwing (float v, juce::UndoManager* um) { state.setProperty (ids::swing, juce::jlimit (0.0f, 1.0f, v), um); }
juce::String Project::getName() const { return state[ids::name].toString(); }
void Project::setName (const juce::String& v, juce::UndoManager* um) { state.setProperty (ids::name, v, um); }

std::vector<Channel> Project::getChannels() const { return childrenOfType<Channel> (getChildConst (ids::CHANNELS), ids::CHANNEL); }

Channel Project::findChannel (const juce::String& id) const
{
    return Channel (findChildById (getChildConst (ids::CHANNELS), ids::CHANNEL, id));
}

Channel Project::addChannel (const juce::String& name, const juce::String& processorType, juce::UndoManager* um)
{
    auto channels = getChild (ids::CHANNELS);
    juce::ValueTree t (ids::CHANNEL);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::name, name, nullptr);
    t.setProperty (ids::colour, colourToString (kChannelColours[channels.getNumChildren() % (int) std::size (kChannelColours)]), nullptr);
    t.setProperty (ids::processorType, processorType, nullptr);
    t.setProperty (ids::mixerInsert, 0, nullptr);
    t.setProperty (ids::volume, 0.8f, nullptr);
    t.setProperty (ids::pan, 0.0f, nullptr);
    channels.appendChild (t, um);
    return Channel (t);
}

juce::StringArray Project::getSoloedChannelIds() const
{
    juce::StringArray soloed;
    for (const Pattern& pattern : getPatterns())
    {
        for (const NoteList& list : pattern.getNoteLists())
        {
            if (list.isSolo())
            {
                soloed.addIfNotAlreadyThere (list.getChannelId());
            }
        }
    }
    return soloed;
}

void Project::removeChannel (const juce::String& id, juce::UndoManager* um)
{
    for (auto& pattern : getPatterns())
    {
        auto list = pattern.getNoteList (id, false, um);
        if (list.isValid())
            pattern.getTree().removeChild (list.getTree(), um);
    }

    auto ch = findChannel (id);
    if (ch.isValid())
        getChild (ids::CHANNELS).removeChild (ch.getTree(), um);
}

std::vector<Pattern> Project::getPatterns() const { return childrenOfType<Pattern> (getChildConst (ids::PATTERNS), ids::PATTERN); }

Pattern Project::findPattern (const juce::String& id) const
{
    return Pattern (findChildById (getChildConst (ids::PATTERNS), ids::PATTERN, id));
}

Pattern Project::addPattern (const juce::String& name, juce::UndoManager* um)
{
    juce::ValueTree t (ids::PATTERN);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::name, name, nullptr);
    t.setProperty (ids::lengthTicks, (juce::int64) 4 * 4 * kPpq, nullptr);
    getChild (ids::PATTERNS).appendChild (t, um);
    return Pattern (t);
}

void Project::removePattern (const juce::String& id, juce::UndoManager* um)
{
    for (auto& clip : getClips())
        if (clip.getKind() == "pattern" && clip.getRefId() == id)
            removeClip (clip.getId(), um);

    auto p = findPattern (id);
    if (p.isValid())
        getChild (ids::PATTERNS).removeChild (p.getTree(), um);
}

Pattern Project::getCurrentPattern() const
{
    auto p = findPattern (state[ids::currentPattern].toString());
    if (p.isValid())
        return p;
    auto all = getPatterns();
    return all.empty() ? Pattern() : all.front();
}

void Project::setCurrentPattern (const juce::String& id, juce::UndoManager* um) { state.setProperty (ids::currentPattern, id, um); }

Channel Project::getSelectedChannel() const
{
    auto ch = findChannel (state[ids::selectedChannel].toString());
    if (ch.isValid())
        return ch;
    auto all = getChannels();
    return all.empty() ? Channel() : all.front();
}

void Project::setSelectedChannel (const juce::String& id, juce::UndoManager* um) { state.setProperty (ids::selectedChannel, id, um); }

juce::int64 Project::getRecordQuantize() const
{
    return juce::jmax ((juce::int64) 0, (juce::int64) state.getProperty (ids::recordQuantize, 0));
}

void Project::setRecordQuantize (juce::int64 ticks, juce::UndoManager* um)
{
    state.setProperty (ids::recordQuantize, juce::jlimit ((juce::int64) 0, (juce::int64) kPpq * 4, ticks), um);
}

bool Project::isRecordReplaceMode() const { return state[ids::recordMode].toString() == "replace"; }

void Project::setRecordReplaceMode (bool replace, juce::UndoManager* um)
{
    state.setProperty (ids::recordMode, replace ? "replace" : "overdub", um);
}

std::vector<Track> Project::getTracks() const { return childrenOfType<Track> (getChildConst (ids::PLAYLIST), ids::TRACK); }
std::vector<Clip> Project::getClips() const { return childrenOfType<Clip> (getChildConst (ids::PLAYLIST), ids::CLIP); }

Clip Project::addClip (const juce::String& kind, const juce::String& refId, int track, juce::int64 start, juce::int64 length,
                       juce::UndoManager* um)
{
    juce::ValueTree t (ids::CLIP);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::kind, kind, nullptr);
    t.setProperty (ids::refId, refId, nullptr);
    t.setProperty (ids::track, juce::jmax (0, track), nullptr);
    t.setProperty (ids::start, juce::jmax ((juce::int64) 0, start), nullptr);
    t.setProperty (ids::length, juce::jmax ((juce::int64) 1, length), nullptr);
    getChild (ids::PLAYLIST).appendChild (t, um);
    return Clip (t);
}

void Project::removeClip (const juce::String& id, juce::UndoManager* um)
{
    auto playlist = getChild (ids::PLAYLIST);
    auto t = findChildById (playlist, ids::CLIP, id);
    if (t.isValid())
        playlist.removeChild (t, um);
}

std::vector<AudioFile> Project::getAudioFiles() const
{
    return childrenOfType<AudioFile> (getChildConst (ids::AUDIO_FILES), ids::AUDIO_FILE);
}

AudioFile Project::findAudioFile (const juce::String& id) const
{
    return AudioFile (findChildById (getChildConst (ids::AUDIO_FILES), ids::AUDIO_FILE, id));
}

AudioFile Project::addAudioFile (const juce::String& path, juce::UndoManager* um)
{
    for (const AudioFile& file : getAudioFiles())
    {
        if (file.getPath() == path)
            return file;
    }

    juce::ValueTree t (ids::AUDIO_FILE);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::path, path, nullptr);
    getChild (ids::AUDIO_FILES).appendChild (t, um);
    return AudioFile (t);
}

std::vector<Automation> Project::getAutomations() const
{
    return childrenOfType<Automation> (getChildConst (ids::AUTOMATIONS), ids::AUTOMATION);
}

Automation Project::findAutomation (const juce::String& id) const
{
    return Automation (findChildById (getChildConst (ids::AUTOMATIONS), ids::AUTOMATION, id));
}

Automation Project::addAutomation (const juce::String& target, const juce::String& name, juce::UndoManager* um)
{
    juce::ValueTree t (ids::AUTOMATION);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::target, target, nullptr);
    t.setProperty (ids::name, name, nullptr);
    getChild (ids::AUTOMATIONS).appendChild (t, um);
    return Automation (t);
}

std::vector<ControllerMapping> Project::getControllerMappings() const
{
    return childrenOfType<ControllerMapping> (getChildConst (ids::CONTROLLER_MAPPINGS), ids::MAPPING);
}

ControllerMapping Project::addControllerMapping (const juce::String& deviceName, int midiChannel, int cc, const juce::String& target,
                                                 juce::UndoManager* um)
{
    auto parent = getChild (ids::CONTROLLER_MAPPINGS);
    for (int i = parent.getNumChildren(); --i >= 0;)
    {
        ControllerMapping m (parent.getChild (i));
        if (m.getDeviceName() == deviceName && m.getMidiChannel() == midiChannel && m.getCc() == cc)
            parent.removeChild (i, um);
    }
    juce::ValueTree t (ids::MAPPING);
    t.setProperty (ids::id, createId(), nullptr);
    t.setProperty (ids::deviceName, deviceName, nullptr);
    t.setProperty (ids::midiChannel, juce::jlimit (0, 16, midiChannel), nullptr);
    t.setProperty (ids::cc, juce::jlimit (0, 127, cc), nullptr);
    t.setProperty (ids::target, target, nullptr);
    t.setProperty (ids::min, 0.0f, nullptr);
    t.setProperty (ids::max, 1.0f, nullptr);
    parent.appendChild (t, um);
    return ControllerMapping (t);
}

void Project::removeControllerMapping (const juce::String& id, juce::UndoManager* um)
{
    auto parent = getChild (ids::CONTROLLER_MAPPINGS);
    auto child = findChildById (parent, ids::MAPPING, id);
    if (child.isValid())
        parent.removeChild (child, um);
}

std::vector<MixerInsert> Project::getInserts() const { return childrenOfType<MixerInsert> (getChildConst (ids::MIXER), ids::INSERT); }

MixerInsert Project::getInsert (int index) const
{
    auto mixer = getChildConst (ids::MIXER);
    for (const auto& child : mixer)
        if (child.hasType (ids::INSERT) && (int) child[ids::index] == index)
            return MixerInsert (child);
    return {};
}

MixerInsert Project::addInsert (juce::UndoManager* um)
{
    auto mixer = getChild (ids::MIXER);
    int nextIndex = 0;
    for (const auto& child : mixer)
        if (child.hasType (ids::INSERT))
            nextIndex = juce::jmax (nextIndex, (int) child[ids::index] + 1);

    juce::ValueTree t (ids::INSERT);
    t.setProperty (ids::index, nextIndex, nullptr);
    t.setProperty (ids::name, nextIndex == 0 ? juce::String ("Master") : "Insert " + juce::String (nextIndex), nullptr);
    t.setProperty (ids::volume, 0.8f, nullptr);
    t.setProperty (ids::pan, 0.0f, nullptr);
    mixer.appendChild (t, um);
    return MixerInsert (t);
}

juce::String Project::toXmlString() const
{
    if (auto xml = state.createXml())
    {
        getProjectFormat().stamp (*xml);
        return xml->toString();
    }
    return {};
}

std::unique_ptr<Project> Project::fromXmlString (const juce::String& xml, juce::String& error)
{
    auto parsed = juce::parseXML (xml);
    if (parsed == nullptr)
    {
        error = "The project file is not valid XML";
        return nullptr;
    }

    auto tree = juce::ValueTree::fromXml (*parsed);
    if (!tree.isValid())
    {
        error = "The project file could not be read";
        return nullptr;
    }

    auto result = migrateProject (tree);
    if (result.failed())
    {
        error = result.getErrorMessage();
        return nullptr;
    }

    return std::make_unique<Project> (tree);
}

} // namespace syntra
