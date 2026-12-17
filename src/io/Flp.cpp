#include "io/Flp.h"

#include "engine/BuiltinProcessor.h"
#include "engine/ProcessorRegistry.h"

#include <cstring>
#include <map>
#include <set>

namespace syntra::io
{
namespace
{
    // Event ids. Ids below 64 carry 1 byte, below 128 2 bytes, below 192 4 bytes, from 192 on a varint length + data.
    namespace ev
    {
        constexpr int kChannelEnabled = 0, kChannelGroupNum = 145, kDisplayGroupName = 231, kArrangementName = 241,
                      kArrangementCurrent = 100;
        constexpr int kTimeSigNum = 17, kTimeSigBeat = 18, kChannelType = 21, kChannelRoutedTo = 22;
        constexpr int kChannelNew = 64, kPatternNew = 65, kTempoCoarse = 66, kTempoFine = 93, kSlotIndex = 98, kArrangementNew = 99;
        constexpr int kInsertOutput = 147, kTempo = 156;
        constexpr int kChannelName = 192, kPatternName = 193, kTitle = 194, kSamplePath = 196, kFlVersion = 199, kInternalName = 201,
                      kPluginName = 203, kInsertName = 204, kPatternNotes = 224, kMixerParams = 225, kChannelLevels = 219, kPlaylist = 233,
                      kInsertRouting = 235, kInsertFlags = 236, kTrackData = 238, kTrackName = 239;
    } // namespace ev

    constexpr int kChannelTypeSampler = 0, kChannelTypeLayer = 3, kChannelTypeAutomation = 5;

    struct Reader
    {
        const juce::uint8* data;
        size_t size, pos = 0;
        bool ok() const { return pos <= size; }
        bool atEnd() const { return pos >= size; }
        juce::uint32 u8() { return pos < size ? data[pos++] : (pos++, 0u); }
        juce::uint32 u16() { return u8() | (u8() << 8); }
        juce::uint32 u32() { return u16() | (u16() << 16); }
        size_t varint()
        {
            size_t value = 0;
            for (int shift = 0; shift < 35 && !atEnd(); shift += 7)
            {
                const auto b = u8();
                value |= (size_t) (b & 0x7f) << shift;
                if ((b & 0x80) == 0)
                    break;
            }
            return value;
        }
    };

    juce::uint32 le16 (const juce::uint8* p) { return (juce::uint32) p[0] | ((juce::uint32) p[1] << 8); }
    juce::uint32 le32 (const juce::uint8* p) { return le16 (p) | (le16 (p + 2) << 16); }
    float leFloat (const juce::uint8* p)
    {
        const auto bits = le32 (p);
        float f;
        std::memcpy (&f, &bits, sizeof (f));
        return f;
    }

    /** FL stores Windows paths, often with placeholders like %FLStudioFactoryData%. Returns an existing absolute path:
        the path itself, or a file with the same name next to the project (or in a subfolder). Empty if not found. */
    juce::String resolveSamplePath (const juce::String& flPath, const juce::File& searchFolder)
    {
        if (flPath.isEmpty())
            return {};
        if (juce::File::isAbsolutePath (flPath) && !flPath.containsChar ('%') && juce::File (flPath).existsAsFile())
            return flPath;
        const auto fileName = flPath.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        if (fileName.isEmpty() || !searchFolder.isDirectory())
            return {};
        if (auto direct = searchFolder.getChildFile (fileName); direct.existsAsFile())
            return direct.getFullPathName();
        for (const auto& entry : juce::RangedDirectoryIterator (searchFolder, true, fileName, juce::File::findFiles))
            return entry.getFile().getFullPathName();
        return {};
    }

    // FL volumes: 10000 = 0 dB (SYNTRA fader 0.8), 12800 = maximum (fader 1.0)
    float faderFromFl (double raw)
    {
        raw = juce::jlimit (0.0, 12800.0, raw);
        return (float) (raw <= 10000.0 ? raw / 10000.0 * 0.8 : 0.8 + (raw - 10000.0) / 2800.0 * 0.2);
    }

    juce::uint32 faderToFl (float fader)
    {
        fader = juce::jlimit (0.0f, 1.0f, fader);
        return (juce::uint32) juce::roundToInt (fader <= 0.8f ? fader / 0.8f * 10000.0f : 10000.0f + (fader - 0.8f) / 0.2f * 2800.0f);
    }

    struct FlChannel
    {
        juce::String name, internalName, samplePath;
        int type = -1;
        int insert = -1;
        double volume = -1.0, pan = 6400.0; // raw FL values (volume 0..12800, 10000 = default; pan 0..12800, 6400 = centre)
    };

    struct FlNote
    {
        juce::uint32 position, length;
        int channel, key, finePitch, release, pan, velocity;
        bool slide;
    };

    struct FlPattern
    {
        juce::String name;
        std::vector<FlNote> notes;
        juce::int64 length = 0;
    };

    struct FlClip
    {
        juce::uint32 position, length;
        int pattern = -1, channel = -1, track = 0;
        float startOffset = -1.0f, endOffset = -1.0f;
    };
} // namespace

std::unique_ptr<Project> importFlp (const juce::MemoryBlock& block, const juce::String& name, juce::String& error, FlpImportResult* result,
                                    const juce::File& searchFolder)
{
    FlpImportResult r;
    const auto* bytes = static_cast<const juce::uint8*> (block.getData());
    const size_t total = block.getSize();
    if (total < 22 || std::memcmp (bytes, "FLhd", 4) != 0 || le32 (bytes + 4) != 6 || std::memcmp (bytes + 14, "FLdt", 4) != 0)
    {
        error = "Not an FL Studio project (FLhd/FLdt header missing)";
        return nullptr;
    }
    const int ppq = (int) le16 (bytes + 12);
    if (ppq <= 0)
    {
        error = "Invalid PPQ in the FLP header";
        return nullptr;
    }
    const size_t dataSize = juce::jmin ((size_t) le32 (bytes + 18), total - 22);
    const auto toTicks = [ppq] (double t) { return (juce::int64) std::llround (t * kPpq / ppq); };

    bool utf16 = false;
    auto text = [&utf16] (const juce::uint8* p, size_t n) -> juce::String
    {
        if (utf16)
        {
            std::vector<juce::juce_wchar> chars;
            for (size_t i = 0; i + 1 < n; i += 2)
            {
                const auto c = (juce::juce_wchar) le16 (p + i);
                if (c == 0)
                    break;
                chars.push_back (c);
            }
            chars.push_back (0);
            return juce::String (juce::CharPointer_UTF32 (chars.data()));
        }
        return juce::String::fromUTF8 (reinterpret_cast<const char*> (p), (int) strnlen (reinterpret_cast<const char*> (p), n));
    };

    double bpm = 0.0, tempoCoarse = 0.0, tempoFine = 0.0;
    int timeNum = 0, timeBeat = 0;
    juce::String title;
    std::map<int, FlChannel> channels;
    std::map<int, FlPattern> patterns;
    std::vector<FlClip> clips;
    std::map<int, juce::String> trackNames, insertNames;
    std::set<int> disabledTracks;
    std::map<int, std::pair<int, int>> insertLevels; // insert -> (volume raw, pan raw); -1 = not set
    enum class Context
    {
        None,
        Channel,
        Mixer
    } context = Context::None;
    int channel = -1, pattern = -1, arrangement = -1, track = -1, insert = 0;
    int flMajor = 0;
    std::set<juce::String> skippedPlugins;

    Reader in{bytes + 22, dataSize};
    while (!in.atEnd())
    {
        const int id = (int) in.u8();
        juce::uint32 value = 0;
        const juce::uint8* payload = nullptr;
        size_t size = 0;
        if (id < 64)
            value = in.u8();
        else if (id < 128)
            value = in.u16();
        else if (id < 192)
            value = in.u32();
        else
        {
            size = in.varint();
            if (in.pos + size > in.size)
            {
                r.log.add ("The file ends in the middle of an event; the rest was ignored");
                break;
            }
            payload = in.data + in.pos;
            in.pos += size;
        }

        switch (id)
        {
        case ev::kFlVersion:
            r.flVersion = juce::String::fromUTF8 (reinterpret_cast<const char*> (payload), (int) strnlen ((const char*) payload, size));
            {
                const auto parts = juce::StringArray::fromTokens (r.flVersion, ".", {});
                flMajor = parts[0].getIntValue();
                utf16 = flMajor > 11 || (flMajor == 11 && parts[1].getIntValue() >= 5);
            }
            break;
        case ev::kTempo:
            bpm = value / 1000.0;
            break;
        case ev::kTempoCoarse:
            tempoCoarse = value;
            break;
        case ev::kTempoFine:
            tempoFine = value;
            break;
        case ev::kTimeSigNum:
            timeNum = (int) value;
            break;
        case ev::kTimeSigBeat:
            timeBeat = (int) value;
            break;
        case ev::kTitle:
            title = text (payload, size);
            break;

        case ev::kChannelNew:
            channel = (int) value;
            channels[channel];
            context = Context::Channel;
            break;
        case ev::kChannelType:
            if (context == Context::Channel)
                channels[channel].type = (int) value;
            break;
        case ev::kChannelRoutedTo:
            if (context == Context::Channel)
                channels[channel].insert = (int) (juce::int8) value;
            break;
        case ev::kChannelName:
        case ev::kPluginName:
            if (context == Context::Channel)
                channels[channel].name = text (payload, size);
            break;
        case ev::kInternalName:
            if (context == Context::Channel)
                channels[channel].internalName = text (payload, size);
            break;
        case ev::kSamplePath:
            if (context == Context::Channel)
                channels[channel].samplePath = text (payload, size);
            break;
        case ev::kChannelLevels:
            if (context == Context::Channel && size >= 8)
            {
                channels[channel].pan = (double) (juce::int32) le32 (payload);
                channels[channel].volume = (double) le32 (payload + 4);
            }
            break;

        case ev::kPatternNew:
            pattern = (int) value;
            patterns[pattern];
            break;
        case ev::kPatternName:
            if (pattern >= 0)
                patterns[pattern].name = text (payload, size);
            break;
        case ev::kPatternNotes:
            if (pattern >= 0)
                for (size_t o = 0; o + 24 <= size; o += 24)
                {
                    const auto* n = payload + o;
                    patterns[pattern].notes.push_back ({le32 (n), le32 (n + 8), (int) le16 (n + 6), (int) le16 (n + 12), (int) n[16],
                                                        (int) n[18], (int) n[20], (int) n[21], (le16 (n + 4) & (1u << 3)) != 0});
                }
            break;

        case ev::kArrangementNew:
            arrangement = (int) value;
            track = -1;
            break;
        case ev::kPlaylist:
            if (arrangement <= 0) // the first arrangement (or a file from before arrangements)
            {
                size_t itemSize = flMajor >= 21 ? 60 : 32;
                if (size % itemSize != 0)
                    itemSize = itemSize == 60 ? 32 : 60;
                for (size_t o = 0; o + itemSize <= size; o += itemSize)
                {
                    const auto* p = payload + o;
                    FlClip clip;
                    clip.position = le32 (p);
                    const int base = (int) le16 (p + 4), index = (int) le16 (p + 6);
                    clip.length = le32 (p + 8);
                    clip.track = juce::jmax (0, 499 - (int) le16 (p + 12));
                    clip.startOffset = leFloat (p + 24);
                    clip.endOffset = leFloat (p + 28);
                    if (index > base)
                        clip.pattern = index - base;
                    else
                        clip.channel = index;
                    clips.push_back (clip);
                }
            }
            break;
        case ev::kTrackData:
            // iid (1-based), colour, icon, enabled, ...
            track = size >= 4 ? (int) le32 (payload) - 1 : track + 1;
            if (arrangement <= 0 && size >= 13 && payload[12] == 0)
                disabledTracks.insert (track);
            break;
        case ev::kTrackName:
            if (arrangement <= 0 && track >= 0)
                trackNames[track] = text (payload, size);
            break;

        case ev::kSlotIndex:
        case ev::kInsertRouting:
        case ev::kInsertFlags:
            context = Context::Mixer;
            break;
        case ev::kInsertName:
            context = Context::Mixer;
            insertNames[insert] = text (payload, size);
            break;
        case ev::kInsertOutput:
            context = Context::Mixer;
            ++insert;
            break;
        case ev::kMixerParams:
            for (size_t o = 0; o + 12 <= size; o += 12)
            {
                const auto* p = payload + o;
                const int paramId = p[4];
                const int ins = (int) ((le16 (p + 6) >> 6) & 0x7f);
                const int msg = (int) (juce::int32) le32 (p + 8);
                auto& levels = insertLevels.try_emplace (ins, std::make_pair (-1, 0)).first->second;
                if (paramId == 192)
                    levels.first = msg;
                else if (paramId == 193)
                    levels.second = msg;
            }
            break;
        default:
            break;
        }
    }

    // ---- build the project ------------------------------------------------------------------------------------
    auto project = Project::createDefault();
    project->setName (title.isNotEmpty() ? title : name, nullptr);
    if (bpm <= 0.0 && tempoCoarse > 0.0)
        bpm = tempoCoarse + tempoFine / 1000.0;
    if (bpm > 0.0)
        project->setBpm (bpm, nullptr);
    if (timeNum > 0 && timeBeat > 0)
        project->setTimeSig (timeNum, timeBeat, nullptr);

    auto ensureInsert = [&project] (int index)
    {
        while (!project->getInsert (index).isValid())
        {
            auto added = project->addInsert (nullptr);
            added.setName ("Insert " + juce::String (added.getIndex()), nullptr);
        }
        return project->getInsert (index);
    };

    // channels that the playlist uses as audio clips become audio files, the others channels
    std::set<int> audioClipChannels;
    for (auto& c : clips)
        if (c.channel >= 0)
            audioClipChannels.insert (c.channel);

    const bool hasSampler = findBuiltin ("sampler") != nullptr;
    juce::String fallback;
    for (auto* preferred : {"synth", "testtone"})
        if (fallback.isEmpty() && findBuiltin (preferred) != nullptr)
            fallback = makeBuiltinProcessorType (preferred);
    for (auto& info : getBuiltins())
        if (fallback.isEmpty() && info.kind == ProcessorKind::Instrument)
            fallback = makeBuiltinProcessorType (info.typeId);

    std::map<int, juce::String> channelIds, audioFileIds;
    for (auto& [iid, fl] : channels)
    {
        const auto displayName =
            fl.name.isNotEmpty() ? fl.name : (fl.internalName.isNotEmpty() ? fl.internalName : "Channel " + juce::String (iid + 1));
        if (fl.type == kChannelTypeAutomation)
        {
            r.log.add ("Automation clip \"" + displayName + "\" was skipped");
            continue;
        }
        if (fl.type == kChannelTypeLayer || fl.internalName == "MIDI Out")
        {
            r.log.add ("\"" + displayName + "\" (" + (fl.type == kChannelTypeLayer ? "layer" : "MIDI Out") + ") was skipped");
            continue;
        }
        const auto samplePath = resolveSamplePath (fl.samplePath, searchFolder);
        if (audioClipChannels.count (iid) > 0 && fl.samplePath.isNotEmpty())
        {
            if (samplePath.isNotEmpty())
            {
                audioFileIds[iid] = project->addAudioFile (samplePath, nullptr).getId();
            }
            else
            {
                r.log.add ("Audio file not found, its clips were skipped: " + fl.samplePath);
                r.missingFiles.addIfNotAlreadyThere (fl.samplePath);
            }
            continue;
        }

        juce::String type = fallback, state;
        if ((fl.type == kChannelTypeSampler || fl.samplePath.isNotEmpty()) && hasSampler)
        {
            type = makeBuiltinProcessorType ("sampler");
            if (fl.samplePath.isNotEmpty())
            {
                // the built-in sampler keeps its sample path in the EXTRA part of its state
                juce::ValueTree root ("SYNTRA_PROCESSOR");
                root.setProperty ("typeId", "sampler", nullptr);
                root.setProperty ("version", 1, nullptr);
                juce::ValueTree extra ("EXTRA");
                extra.setProperty ("file", samplePath, nullptr);
                root.appendChild (extra, nullptr);
                juce::MemoryBlock mb;
                if (auto xml = root.createXml())
                    juce::AudioProcessor::copyXmlToBinary (*xml, mb);
                state = mb.toBase64Encoding();
                if (samplePath.isEmpty())
                {
                    r.log.add ("Sample not found for \"" + displayName + "\": " + fl.samplePath);
                    r.missingFiles.addIfNotAlreadyThere (fl.samplePath);
                }
            }
        }
        else if (fl.internalName.isNotEmpty() || fl.type >= 0)
            skippedPlugins.insert (fl.internalName.isNotEmpty() ? fl.internalName : displayName);

        auto ch = project->addChannel (displayName, type, nullptr);
        if (state.isNotEmpty())
            ch.setProcessorState (state, nullptr);
        if (fl.insert >= 0)
        {
            ensureInsert (fl.insert);
            ch.setMixerInsert (fl.insert, nullptr);
        }
        if (fl.volume >= 0.0)
            ch.setVolume (faderFromFl (fl.volume), nullptr);
        ch.setPan ((float) juce::jlimit (-1.0, 1.0, (fl.pan - 6400.0) / 6400.0), nullptr); // channel pan: 0..12800
        channelIds[iid] = ch.getId();
        ++r.numChannels;
    }
    for (auto& plugin : skippedPlugins)
        r.log.add ("\"" + plugin + "\" cannot be loaded; its channels use " + fallback.fromLastOccurrenceOf (":", false, false) +
                   " instead");

    // patterns
    const juce::int64 bar = (juce::int64) kPpq * project->getTimeSigNumerator() * 4 / juce::jmax (1, project->getTimeSigDenominator());
    const auto defaultPatterns = project->getPatterns();
    std::map<int, juce::String> patternIds;
    for (auto& [iid, fl] : patterns)
    {
        if (fl.notes.empty() && std::none_of (clips.begin(), clips.end(), [iid = iid] (const FlClip& c) { return c.pattern == iid; }))
            continue;
        auto p = project->addPattern (fl.name.isNotEmpty() ? fl.name : "Pattern " + juce::String (iid), nullptr);
        juce::int64 end = 0;
        for (auto& n : fl.notes)
        {
            auto it = channelIds.find (n.channel);
            if (it == channelIds.end())
                continue;
            const auto start = toTicks (n.position), length = juce::jmax ((juce::int64) 1, toTicks (n.length));
            auto note = p.getNoteList (it->second, true, nullptr)
                            .addNote (start, length, juce::jlimit (0, 127, n.key), juce::jlimit (0.0f, 1.0f, n.velocity / 128.0f), nullptr);
            note.setPan (juce::jlimit (-1.0f, 1.0f, (n.pan - 64) / 64.0f), nullptr);
            note.setRelease (juce::jlimit (0.0f, 1.0f, n.release / 128.0f), nullptr);
            if (n.finePitch != 120)
                note.setFinePitch ((float) (n.finePitch - 120), nullptr);
            if (n.slide)
                note.setSlide (true, nullptr);
            end = juce::jmax (end, start + length);
            ++r.numNotes;
        }
        p.setLengthTicks (juce::jmax (bar, (end + bar - 1) / bar * bar), nullptr);
        patternIds[iid] = p.getId();
        ++r.numPatterns;
    }
    if (!patternIds.empty())
    {
        for (auto& p : defaultPatterns)
            project->removePattern (p.getId(), nullptr);
        project->setCurrentPattern (patternIds.begin()->second);
    }

    // playlist
    int maxTrack = -1;
    for (auto& c : clips)
    {
        Clip clip;
        if (c.pattern >= 0)
        {
            auto it = patternIds.find (c.pattern);
            if (it == patternIds.end())
                continue;
            clip = project->addClip ("pattern", it->second, c.track, toTicks (c.position), juce::jmax ((juce::int64) 1, toTicks (c.length)),
                                     nullptr);
            if (c.startOffset > 0.0f)
                clip.setOffset (toTicks (c.startOffset), nullptr);
        }
        else
        {
            auto it = audioFileIds.find (c.channel);
            if (it == audioFileIds.end())
                continue;
            clip = project->addClip ("audio", it->second, c.track, toTicks (c.position), juce::jmax ((juce::int64) 1, toTicks (c.length)),
                                     nullptr);
            if (auto ch = channels.find (c.channel); ch != channels.end() && ch->second.insert >= 0)
            {
                ensureInsert (ch->second.insert);
                clip.setMixerInsert (ch->second.insert, nullptr);
            }
            r.log.add ("Audio clip offsets and stretching are not imported");
        }
        maxTrack = juce::jmax (maxTrack, c.track);
        ++r.numClips;
    }

    // tracks: enough for every clip, with FL's names
    auto playlist = project->getChild (ids::PLAYLIST);
    int numTracks = (int) project->getTracks().size();
    for (; numTracks <= juce::jmax (maxTrack, trackNames.empty() ? -1 : trackNames.rbegin()->first); ++numTracks)
    {
        juce::ValueTree t (ids::TRACK);
        t.setProperty (ids::index, numTracks, nullptr);
        t.setProperty (ids::name, "Track " + juce::String (numTracks + 1), nullptr);
        playlist.appendChild (t, nullptr);
    }
    playlist.setProperty (ids::numTracks, numTracks, nullptr);
    for (auto& t : project->getTracks())
    {
        if (auto it = trackNames.find (t.getIndex()); it != trackNames.end() && it->second.isNotEmpty())
            t.setName (it->second, nullptr);
        if (disabledTracks.count (t.getIndex()) > 0)
            t.setMuted (true, nullptr);
    }

    // mixer
    for (auto& [index, levels] : insertLevels)
        if (index >= 0 && index < 128)
        {
            auto ins = ensureInsert (index);
            if (levels.first >= 0)
                ins.setVolume (faderFromFl (levels.first), nullptr);
            ins.setPan ((float) juce::jlimit (-1.0, 1.0, levels.second / 6400.0), nullptr); // insert pan: -6400..6400
        }
    for (auto& [index, insertName] : insertNames)
        if (insertName.isNotEmpty() && index < 128)
            ensureInsert (index).setName (insertName, nullptr);

    std::set<juce::String> unique;
    juce::StringArray log;
    for (auto& line : r.log)
        if (unique.insert (line).second)
            log.add (line);
    r.log = log;
    r.log.add ("Effects, plugin settings and automation clips are not imported");

    project->getUndoManager().clearUndoHistory();
    if (result != nullptr)
        *result = r;
    return project;
}

std::unique_ptr<Project> importFlp (const juce::File& file, juce::String& error, FlpImportResult* result)
{
    juce::MemoryBlock data;
    if (!file.loadFileAsData (data))
    {
        error = "Could not read " + file.getFullPathName();
        return nullptr;
    }
    return importFlp (data, file.getFileNameWithoutExtension(), error, result, file.getParentDirectory());
}
// ---- export (experimental) ------------------------------------------------------------------------------------
namespace
{
    constexpr int kExportPpq = 96;

    struct FlpWriter
    {
        juce::MemoryOutputStream events;

        void byteEvent (int id, int v) { events.writeByte ((char) id), events.writeByte ((char) v); }
        void wordEvent (int id, int v) { events.writeByte ((char) id), events.writeShort ((short) v); }
        void dwordEvent (int id, juce::uint32 v) { events.writeByte ((char) id), events.writeInt ((int) v); }
        void dataEvent (int id, const void* data, size_t size)
        {
            events.writeByte ((char) id);
            auto n = size;
            do
            {
                auto b = (juce::uint8) (n & 0x7f);
                n >>= 7;
                events.writeByte ((char) (b | (n > 0 ? 0x80 : 0)));
            } while (n > 0);
            events.write (data, size);
        }
        void dataEvent (int id, const juce::MemoryBlock& block) { dataEvent (id, block.getData(), block.getSize()); }
        void textEvent (int id, const juce::String& text) // UTF-16LE with a terminating zero
        {
            juce::MemoryOutputStream m;
            for (auto c : text)
                m.writeShort ((short) (c <= 0xffff ? c : '?'));
            m.writeShort (0);
            dataEvent (id, m.getMemoryBlock());
        }
        void asciiEvent (int id, const juce::String& text)
        {
            const auto* utf8 = text.toRawUTF8();
            dataEvent (id, utf8, text.getNumBytesAsUTF8() + 1);
        }

        juce::MemoryBlock build (int numChannels) const
        {
            juce::MemoryOutputStream out;
            out.write ("FLhd", 4);
            out.writeInt (6);
            out.writeShort (0); // project
            out.writeShort ((short) numChannels);
            out.writeShort ((short) kExportPpq);
            out.write ("FLdt", 4);
            out.writeInt ((int) events.getDataSize());
            out.write (events.getData(), events.getDataSize());
            return out.getMemoryBlock();
        }
    };

    juce::String samplePathOf (const Channel& channel)
    {
        juce::MemoryBlock state;
        if (channel.getProcessorType() != "builtin:sampler" || !state.fromBase64Encoding (channel.getProcessorState()))
            return {};
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
            if (auto* extra = xml->getChildByName ("EXTRA"))
                return extra->getStringAttribute ("file");
        return {};
    }
} // namespace

juce::Result exportFlp (const Project& project, const juce::File& file, FlpExportResult* result)
{
    FlpExportResult r;
    const auto toFl = [] (juce::int64 ticks)
    { return (juce::uint32) juce::jmax ((juce::int64) 0, (ticks * kExportPpq + kPpq / 2) / kPpq); };

    FlpWriter w;
    w.asciiEvent (ev::kFlVersion, "20.8.4.2576");
    w.dwordEvent (ev::kTempo, (juce::uint32) juce::roundToInt (project.getBpm() * 1000.0));
    w.byteEvent (ev::kTimeSigNum, project.getTimeSigNumerator());
    w.byteEvent (ev::kTimeSigBeat, project.getTimeSigDenominator());
    w.textEvent (ev::kTitle, project.getName());

    // channel rack groups: FL writes them before the channels, and every channel names its group
    w.textEvent (ev::kDisplayGroupName, "Unsorted");

    const auto channels = project.getChannels();
    std::map<juce::String, int> channelIid;
    for (auto& ch : channels)
    {
        const int iid = (int) channelIid.size();
        channelIid[ch.getId()] = iid;
        w.wordEvent (ev::kChannelNew, iid);
        w.byteEvent (ev::kChannelType, kChannelTypeSampler);
        w.textEvent (ev::kInternalName, {}); // empty = FL's own Sampler
        w.textEvent (ev::kPluginName, ch.getName());
        w.byteEvent (ev::kChannelEnabled, ch.isMuted() ? 0 : 1);
        w.dwordEvent (ev::kChannelGroupNum, 0);
        const auto sample = samplePathOf (ch);
        if (sample.isNotEmpty())
            w.textEvent (ev::kSamplePath, sample);
        else if (!ch.getProcessorType().startsWith ("builtin:sampler"))
            r.log.add ("\"" + ch.getName() + "\" (" + ch.getProcessorType() + ") is written as an empty FL Sampler channel");
        w.byteEvent (ev::kChannelRoutedTo, juce::jlimit (0, 125, ch.getMixerInsert()));
        juce::MemoryOutputStream levels;
        levels.writeInt (6400 + juce::roundToInt (ch.getPan() * 6400.0f)); // channel pan: 0..12800, 6400 = centre
        levels.writeInt ((int) faderToFl (ch.getVolume()));
        levels.writeInt (0), levels.writeInt (0), levels.writeInt (0), levels.writeInt (0);
        w.dataEvent (ev::kChannelLevels, levels.getMemoryBlock());
    }

    std::map<juce::String, int> patternIid;
    for (auto& pattern : project.getPatterns())
    {
        const int iid = (int) patternIid.size() + 1;
        patternIid[pattern.getId()] = iid;
        w.wordEvent (ev::kPatternNew, iid);
        w.textEvent (ev::kPatternName, pattern.getName());
        juce::MemoryOutputStream notes;
        for (auto& list : pattern.getNoteLists())
        {
            auto it = channelIid.find (list.getChannelId());
            if (it == channelIid.end())
                continue;
            for (auto& n : list.getNotes())
            {
                if (n.isMuted()) // FL has no muted notes in the file; leave them out
                    continue;
                notes.writeInt ((int) toFl (n.getStart()));
                notes.writeShort ((short) (n.isSlide() ? 8 : 0));
                notes.writeShort ((short) it->second);
                notes.writeInt ((int) juce::jmax ((juce::uint32) 1, toFl (n.getLength())));
                notes.writeShort ((short) n.getKey());
                notes.writeShort (0); // group
                notes.writeByte ((char) juce::jlimit (0, 240, 120 + juce::roundToInt (n.getFinePitch())));
                notes.writeByte (0);
                notes.writeByte ((char) juce::roundToInt (n.getRelease() * 128.0f));
                notes.writeByte (0); // MIDI channel
                notes.writeByte ((char) juce::jlimit (0, 128, 64 + juce::roundToInt (n.getPan() * 64.0f)));
                notes.writeByte ((char) juce::roundToInt (n.getVelocity() * 128.0f));
                notes.writeByte ((char) 128), notes.writeByte ((char) 128); // mod X/Y centred
            }
        }
        if (notes.getDataSize() > 0)
            w.dataEvent (ev::kPatternNotes, notes.getMemoryBlock());
    }

    w.wordEvent (ev::kArrangementNew, 0);
    juce::MemoryOutputStream items;
    int skippedAudio = 0;
    for (auto& clip : project.getClips())
    {
        if (clip.getKind() != "pattern")
        {
            skippedAudio += clip.getKind() == "audio" ? 1 : 0;
            continue;
        }
        auto it = patternIid.find (clip.getRefId());
        if (it == patternIid.end())
            continue;
        items.writeInt ((int) toFl (clip.getStart()));
        items.writeShort ((short) 20480);
        items.writeShort ((short) (20480 + it->second));
        items.writeInt ((int) juce::jmax ((juce::uint32) 1, toFl (clip.getLength())));
        items.writeShort ((short) (499 - juce::jlimit (0, 499, clip.getTrack())));
        items.writeShort (0);
        items.writeByte (120), items.writeByte (0);
        items.writeShort (64); // item flags as FL writes them (muted clips are not marked)
        items.writeByte (64), items.writeByte (100), items.writeByte ((char) 128), items.writeByte ((char) 128);
        const bool cut = clip.getOffset() > 0;
        items.writeFloat (cut ? (float) toFl (clip.getOffset()) : -1.0f);
        items.writeFloat (cut ? (float) toFl (clip.getOffset() + clip.getLength()) : -1.0f);
    }
    w.textEvent (ev::kArrangementName, "Arrangement");
    if (items.getDataSize() > 0)
        w.dataEvent (ev::kPlaylist, items.getMemoryBlock());

    // FL keeps 500 playlist tracks per arrangement; every one has a record (FL's defaults) and optionally a name
    std::map<int, Track> tracks;
    for (auto& t : project.getTracks())
        tracks[t.getIndex()] = t;
    for (int index = 0; index < 500; ++index)
    {
        static const juce::uint8 defaults[66] = {0x01, 0x00, 0x00, 0x00, 0x48, 0x51, 0x56, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
                                                 0x00, 0x80, 0x3f, 0xf0, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
                                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff,
                                                 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x00, 0x00, 0x00, 0x00};
        juce::uint8 record[66];
        std::memcpy (record, defaults, sizeof (record));
        const auto iid = (juce::uint32) index + 1;
        std::memcpy (record, &iid, 4); // little endian on every platform we build for
        auto it = tracks.find (index);
        if (it != tracks.end() && it->second.isMuted())
            record[12] = 0; // enabled flag
        w.dataEvent (ev::kTrackData, record, sizeof (record));
        if (it != tracks.end() && it->second.getName().isNotEmpty() && it->second.getName() != "Track " + juce::String (index + 1))
            w.textEvent (ev::kTrackName, it->second.getName());
    }
    w.wordEvent (ev::kArrangementCurrent, 0); // ends the list of arrangements
    if (skippedAudio > 0)
        r.log.add (juce::String (skippedAudio) + " audio clips were not written");
    r.log.add ("Effects, mixer settings, automation and instrument settings are not written");

    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + file.getParentDirectory().getFullPathName());
    const auto data = w.build ((int) channels.size());
    if (!file.replaceWithData (data.getData(), data.getSize()))
        return juce::Result::fail ("Could not write " + file.getFullPathName());
    if (result != nullptr)
        *result = r;
    return juce::Result::ok();
}

} // namespace syntra::io
