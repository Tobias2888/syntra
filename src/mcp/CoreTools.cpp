// Session A's MCP tools: project, composition, transport, history and render (docs/PLAN.md §5.4).

#include "engine/BuiltinProcessor.h"
#include "engine/EngineFacade.h"
#include "engine/PresetInstrument.h"
#include "engine/ProcessorRegistry.h"
#include "engine/Sequence.h"
#include "hosting/PluginManager.h"
#include "io/Export.h"
#include "io/MidiFile.h"
#include "io/MusicXml.h"
#include "io/ProjectFile.h"
#include "io/Render.h"
#include "mcp/McpServer.h"
#include "model/Model.h"
#include "model/SheetGrid.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <limits>
#include <set>

namespace syntra::mcp
{
namespace
{
    // ---- small helpers ------------------------------------------------------------------------
    juce::var obj() { return juce::var (new juce::DynamicObject()); }

    struct O // fluent JSON object builder
    {
        juce::var v = obj();
        O& set (const juce::String& k, const juce::var& value)
        {
            v.getDynamicObject()->setProperty (k, value);
            return *this;
        }
        operator juce::var() const { return v; }
    };

    struct ToolError
    {
        juce::String message;
    };

    [[noreturn]] void fail (const juce::String& message) { throw ToolError{message}; }

    Host& host()
    {
        auto* h = getHost();
        if (h == nullptr)
            fail ("SYNTRA has no project open");
        return *h;
    }
    Project& project() { return host().getProject(); }
    juce::UndoManager* um() { return &project().getUndoManager(); }

    double round3 (double x) { return std::round (x * 1000.0) / 1000.0; }
    double ticksToBeats (juce::int64 t) { return round3 ((double) t / kPpq); }

    juce::int64 beatsToTicks (const juce::var& v, const juce::String& what)
    {
        if (!(v.isDouble() || v.isInt() || v.isInt64()))
            fail (what + " must be a number of beats");
        const double beats = (double) v;
        if (!std::isfinite (beats) || std::abs (beats) > 100000.0)
            fail (what + " is out of range");
        return (juce::int64) std::llround (beats * kPpq);
    }

    bool has (const juce::var& args, const char* name)
    {
        return args.getDynamicObject() != nullptr && args.getDynamicObject()->hasProperty (name);
    }

    double number (const juce::var& args, const char* name, double fallback)
    {
        if (!has (args, name))
            return fallback;
        const auto v = args[name];
        if (!(v.isDouble() || v.isInt() || v.isInt64() || v.isBool()))
            fail (juce::String (name) + " must be a number");
        return (double) v;
    }

    juce::String text (const juce::var& args, const char* name, const juce::String& fallback = {})
    {
        return has (args, name) ? args[name].toString() : fallback;
    }

    const char* const kNoteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    juce::String keyName (int key) { return juce::String (kNoteNames[key % 12]) + juce::String (key / 12 - 1); }

    /** 60, "60", "C4", "c#3", "Eb5" -> MIDI note (C4 = 60). */
    int parseKey (const juce::var& v)
    {
        if (v.isInt() || v.isInt64() || v.isDouble())
        {
            const int k = juce::roundToInt ((double) v);
            if (k < 0 || k > 127)
                fail ("key must be 0..127");
            return k;
        }
        auto s = v.toString().trim();
        if (s.containsOnly ("0123456789") && s.isNotEmpty())
            return parseKey (s.getIntValue());

        static const int pcs[] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
        if (s.isEmpty() || !juce::String ("ABCDEFGabcdefg").containsChar (s[0]))
            fail ("Invalid key '" + s + "' (use a MIDI number or a name like C4, F#3, Bb2)");
        int pc = pcs[juce::CharacterFunctions::toUpperCase (s[0]) - 'A'];
        int i = 1;
        if (i < s.length() && (s[i] == '#' || s[i] == 's'))
            ++pc, ++i;
        else if (i < s.length() && s[i] == 'b')
            --pc, ++i;
        const auto octaveText = s.substring (i);
        if (octaveText.isEmpty() || !octaveText.trimCharactersAtStart ("-").containsOnly ("0123456789"))
            fail ("Invalid key '" + s + "' (octave missing, e.g. C4)");
        return parseKey ((octaveText.getIntValue() + 1) * 12 + pc);
    }

    Channel findChannel (const juce::var& ref)
    {
        const auto s = ref.toString();
        if (s.isEmpty())
            fail ("channel is required (id or name; see list_channels)");
        for (auto& ch : project().getChannels())
            if (ch.getId() == s)
                return ch;
        for (auto& ch : project().getChannels())
            if (ch.getName().equalsIgnoreCase (s))
                return ch;
        fail ("No channel '" + s + "' (see list_channels)");
    }

    Pattern findPattern (const juce::var& args)
    {
        if (!has (args, "pattern"))
        {
            auto p = project().getCurrentPattern();
            if (!p.isValid())
                fail ("The project has no pattern; use create_pattern");
            return p;
        }
        const auto s = args["pattern"].toString();
        for (auto& p : project().getPatterns())
            if (p.getId() == s)
                return p;
        for (auto& p : project().getPatterns())
            if (p.getName().equalsIgnoreCase (s))
                return p;
        fail ("No pattern '" + s + "' (see list_patterns)");
    }

    Clip findClip (const juce::var& ref)
    {
        for (auto& c : project().getClips())
            if (c.getId() == ref.toString())
                return c;
        fail ("No clip '" + ref.toString() + "' (see list_playlist)");
    }

    /** The playlist track of a call (1-based there) as an index. Adds the tracks up to it: the playlist only shows tracks
        that exist, so a clip below the last one would play but stay invisible. */
    int trackIndex (const juce::var& args, int fallback)
    {
        const int track = (int) number (args, "track", fallback);
        if (track < 1 || track > 500)
            fail ("track must be 1..500");
        auto playlist = project().getChild (ids::PLAYLIST);
        int count = (int) project().getTracks().size();
        if (count >= track)
            return track - 1;
        for (; count < track; ++count)
        {
            juce::ValueTree t (ids::TRACK);
            t.setProperty (ids::index, count, nullptr);
            t.setProperty (ids::name, "Track " + juce::String (count + 1), nullptr);
            playlist.appendChild (t, um());
        }
        playlist.setProperty (ids::numTracks, count, um());
        return track - 1;
    }

    /** A playlist clip for the AI: where it is, what it plays and every sound setting that is not the default. */
    juce::var clipToVar (const Clip& c)
    {
        O o;
        o.set ("id", c.getId()).set ("kind", c.getKind()).set ("refId", c.getRefId());
        const bool isAudio = c.getKind() == "audio";
        juce::String name;
        if (isAudio)
        {
            if (auto file = project().findAudioFile (c.getRefId()); file.isValid())
            {
                name = file.getName();
                o.set ("file", file.getPath());
            }
        }
        else if (c.getKind() == "automation")
        {
            if (auto automation = project().findAutomation (c.getRefId()); automation.isValid())
                name = automation.getName();
        }
        else if (auto pattern = project().findPattern (c.getRefId()); pattern.isValid())
            name = pattern.getName();

        o.set ("name", name)
            .set ("track", c.getTrack() + 1)
            .set ("start", ticksToBeats (c.getStart()))
            .set ("length", ticksToBeats (c.getLength()))
            .set ("muted", c.isMuted());
        if (c.getOffset() != 0)
            o.set ("offset", ticksToBeats (c.getOffset()));
        if (c.getKind() == "automation")
            return o;
        if (isAudio)
            o.set ("insert", c.getMixerInsert());
        if (c.getGainDb() != 0.0f)
            o.set ("gainDb", round3 (c.getGainDb()));
        if (c.getFadeIn() != 0)
            o.set ("fadeInBeats", ticksToBeats (c.getFadeIn()));
        if (c.getFadeOut() != 0)
            o.set ("fadeOutBeats", ticksToBeats (c.getFadeOut()));
        if (c.getStretchMode() != "none")
            o.set ("stretchMode", c.getStretchMode());
        if (c.getSpeed() != 1.0 && !(isAudio && c.getStretchMode() == "none"))
            o.set ("speed", round3 (c.getSpeed()));
        if (c.getPitchSemis() != 0.0f)
            o.set ("pitch", round3 (c.getPitchSemis()));
        return o;
    }

    juce::var channelToVar (const Channel& ch)
    {
        return O()
            .set ("id", ch.getId())
            .set ("name", ch.getName())
            .set ("processorType", ch.getProcessorType())
            .set ("insert", ch.getMixerInsert())
            .set ("volume", round3 (ch.getVolume()))
            .set ("volumeDb", round3 (juce::Decibels::gainToDecibels (faderToGain (ch.getVolume()), -100.0f)))
            .set ("pan", round3 (ch.getPan()))
            .set ("pitch", round3 (ch.getPitch()))
            .set ("mute", ch.isMuted())
            .set ("solo", ch.isSolo())
            .set ("colour", ch.getColourValue().toDisplayString (false));
    }

    juce::var patternToVar (const Pattern& p, bool withNotes, const juce::String& channelFilter = {})
    {
        O o;
        o.set ("id", p.getId()).set ("name", p.getName()).set ("lengthBeats", ticksToBeats (p.getLengthTicks()));
        int count = 0;
        juce::Array<juce::var> lists;
        for (auto& list : p.getNoteLists())
        {
            if (channelFilter.isNotEmpty() && list.getChannelId() != channelFilter)
                continue;
            auto notes = list.getNotes();
            count += (int) notes.size();
            if (!withNotes)
                continue;
            std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
                       { return a.getStart() != b.getStart() ? a.getStart() < b.getStart() : a.getKey() < b.getKey(); });
            juce::Array<juce::var> noteVars;
            for (auto& n : notes)
            {
                O nv;
                nv.set ("start", ticksToBeats (n.getStart()))
                    .set ("length", ticksToBeats (n.getLength()))
                    .set ("key", n.getKey())
                    .set ("keyName", keyName (n.getKey()))
                    .set ("velocity", round3 (n.getVelocity()));
                if (n.getPan() != 0.0f)
                    nv.set ("pan", round3 (n.getPan()));
                if (n.getFinePitch() != 0.0f)
                    nv.set ("finePitch", round3 (n.getFinePitch()));
                if (n.getRelease() != 0.5f)
                    nv.set ("release", round3 (n.getRelease()));
                if (n.isSlide())
                    nv.set ("slide", true);
                if (n.isMuted())
                    nv.set ("muted", true);
                noteVars.add (nv);
            }
            auto ch = project().findChannel (list.getChannelId());
            lists.add (O().set ("channelId", list.getChannelId())
                           .set ("channel", ch.isValid() ? ch.getName() : juce::String())
                           .set ("notes", noteVars));
        }
        o.set ("noteCount", count);
        if (withNotes)
            o.set ("channels", lists);
        return o;
    }

    juce::var transportToVar()
    {
        const auto t = host().getEngine().getTransportState();
        return O()
            .set ("playing", t.playing)
            .set ("mode", t.mode == PlayMode::Pattern ? "pattern" : "song")
            .set ("positionBeats", ticksToBeats (t.tick))
            .set ("bpm", t.bpm)
            .set ("loopStartBeats", ticksToBeats (t.loopStart))
            .set ("loopEndBeats", ticksToBeats (t.loopEnd));
    }

    // ---- registration helper --------------------------------------------------------------------
    void add (const char* name, const char* description, juce::var schema, bool mutating, std::function<ToolResult (const juce::var&)> fn)
    {
        registerTool ({name, description, std::move (schema),
                       [fn = std::move (fn)] (const juce::var& args)
                       {
                           try
                           {
                               return fn (args);
                           }
                           catch (const ToolError& e)
                           {
                               return ToolResult::error (e.message);
                           }
                       },
                       mutating});
    }

    juce::var patternArg() { return schemaString ("Pattern id or name (default: the current pattern)"); }
    juce::var channelArg() { return schemaString ("Channel id or name"); }

    // ---- project tools ----------------------------------------------------------------------------
    void registerProjectTools()
    {
        add ("get_project_summary", "Overview of the open project: tempo, channels, patterns, playlist size, transport. Call this first.",
             schemaObject ({}), false,
             [] (const juce::var&)
             {
                 auto& p = project();
                 juce::Array<juce::var> channels, patterns;
                 for (auto& ch : p.getChannels())
                     channels.add (channelToVar (ch));
                 for (auto& pat : p.getPatterns())
                     patterns.add (patternToVar (pat, false));
                 const auto file = host().getProjectFile();
                 return ToolResult::json (
                     O().set ("name", p.getName())
                         .set ("file", file == juce::File() ? juce::var() : juce::var (file.getFullPathName()))
                         .set ("bpm", p.getBpm())
                         .set ("timeSignature", juce::String (p.getTimeSigNumerator()) + "/" + juce::String (p.getTimeSigDenominator()))
                         .set ("swing", round3 (p.getSwing()))
                         .set ("currentPatternId", p.getCurrentPattern().getId())
                         .set ("channels", channels)
                         .set ("patterns", patterns)
                         .set ("clipCount", (int) p.getClips().size())
                         .set ("songLengthBeats", ticksToBeats (compileSong (p, {}, 0.0f).length))
                         .set ("transport", transportToVar()));
             });

        add ("list_channels", "All channels in the channel rack with their settings.", schemaObject ({}), false,
             [] (const juce::var&)
             {
                 juce::Array<juce::var> list;
                 for (auto& ch : project().getChannels())
                     list.add (channelToVar (ch));
                 return ToolResult::json (O().set ("channels", list));
             });

        add ("list_patterns", "All patterns with their length and number of notes.", schemaObject ({}), false,
             [] (const juce::var&)
             {
                 juce::Array<juce::var> list;
                 for (auto& p : project().getPatterns())
                     list.add (patternToVar (p, false));
                 return ToolResult::json (O().set ("patterns", list).set ("currentPatternId", project().getCurrentPattern().getId()));
             });

        add ("get_pattern", "Notes of a pattern (start/length in beats, key, velocity), grouped by channel.",
             schemaObject ({{"pattern", patternArg()}, {"channel", schemaString ("Only this channel (id or name)")}}), false,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 const auto filter = has (args, "channel") ? findChannel (args["channel"]).getId() : juce::String();
                 return ToolResult::json (patternToVar (p, true, filter));
             });

        add ("list_playlist", "Playlist tracks and clips (song arrangement). Track numbers start at 1; positions in beats.",
             schemaObject ({}), false,
             [] (const juce::var&)
             {
                 juce::Array<juce::var> clips, tracks;
                 for (auto& c : project().getClips())
                     clips.add (clipToVar (c));
                 for (auto& t : project().getTracks())
                     if (t.isMuted() || t.getName() != "Track " + juce::String (t.getIndex() + 1))
                         tracks.add (O().set ("track", t.getIndex() + 1).set ("name", t.getName()).set ("muted", t.isMuted()));
                 return ToolResult::json (
                     O().set ("clips", clips).set ("customTracks", tracks).set ("numTracks", (int) project().getTracks().size()));
             });

        add ("list_mixer", "Mixer inserts that are in use or changed: volume, pan, mute, routing and effect slots. Insert 0 is the master.",
             schemaObject ({{"all", schemaBoolean ("List every insert, also unused ones")}}), false,
             [] (const juce::var& args)
             {
                 std::set<int> used{0};
                 for (auto& ch : project().getChannels())
                     used.insert (ch.getMixerInsert());
                 juce::Array<juce::var> list;
                 for (auto& ins : project().getInserts())
                 {
                     const bool changed = ins.getVolume() != 0.8f || ins.getPan() != 0.0f || ins.isMuted() || !ins.getSlots().empty() ||
                                          !ins.getRoutes().empty();
                     if (!(bool) args["all"] && used.count (ins.getIndex()) == 0 && !changed)
                         continue;
                     juce::Array<juce::var> routes, slots;
                     for (auto& r : ins.getRoutes())
                         routes.add (
                             O().set ("to", r.getTargetInsert()).set ("level", round3 (r.getLevel())).set ("sidechain", r.isSidechain()));
                     for (auto& s : ins.getSlots())
                     {
                         auto slot =
                             O().set ("slot", s.getIndex()).set ("processorType", s.getProcessorType()).set ("bypass", s.isBypassed());
                         if (auto* proc = host().getEngine().getSlotProcessor (ins.getIndex(), s.getIndex()))
                             slot.set ("latencySamples", proc->getLatencySamples()); // compensated by the engine
                         slots.add (slot);
                     }
                     list.add (O().set ("index", ins.getIndex())
                                   .set ("name", ins.getName())
                                   .set ("volume", round3 (ins.getVolume()))
                                   .set ("pan", round3 (ins.getPan()))
                                   .set ("mute", ins.isMuted())
                                   .set ("armed", ins.isArmed())
                                   .set ("input", ins.getInputDevice())
                                   .set ("routes", routes)
                                   .set ("slots", slots));
                 }
                 return ToolResult::json (O().set ("inserts", list));
             });

        add ("arm_insert",
             "Arm a mixer insert (1..) for audio recording and choose its input. While recording is armed (set_recording) and the "
             "song plays, each armed insert records its input into a WAV file; when the transport stops it becomes an audio "
             "clip on the playlist. Armed inserts also let you hear the input.",
             schemaObject ({{"insert", schemaInteger ("Insert index (not 0, the master)")},
                            {"armed", schemaBoolean ("Armed for recording")},
                            {"input", schemaString ("Device inputs: \"1-2\" stereo (default), \"3\" mono input 3, \"3-4\"")}},
                           {"insert", "armed"}),
             true,
             [] (const juce::var& args)
             {
                 const int index = (int) number (args, "insert", -1);
                 if (index < 1)
                     fail ("insert must be 1 or higher (the master cannot record)");
                 auto ins = project().getInsert (index);
                 if (!ins.isValid())
                     fail ("No mixer insert " + juce::String (index));
                 ins.setArmed ((bool) args["armed"], um());
                 if (args.hasProperty ("input"))
                 {
                     const auto input = text (args, "input").trim();
                     ins.setInputDevice (input == "1-2" ? juce::String() : input, um());
                 }
                 return ToolResult::json (O().set ("insert", index).set ("armed", ins.isArmed()).set ("input", ins.getInputDevice()));
             });

        add ("get_performance",
             "CPU use: the audio device's total load and the share of real time each instrument and effect needed since the "
             "previous call (1.0 = all of it). Call it twice a second apart while the song plays to find expensive plugins.",
             schemaObject ({}), false,
             [] (const juce::var&)
             {
                 auto& engine = host().getEngine();
                 auto loads = engine.getProcessorLoads();
                 std::sort (loads.begin(), loads.end(), [] (const ProcessorLoad& a, const ProcessorLoad& b) { return a.load > b.load; });
                 juce::Array<juce::var> list;
                 for (auto& l : loads)
                     list.add (O().set ("target", l.target).set ("load", round3 (l.load)));
                 return ToolResult::json (O().set ("cpu", round3 (engine.getCpuLoad())).set ("processors", list));
             });

        add ("list_processors", "Instruments and effects that can be used as processorType (add_channel) or in mixer slots.",
             schemaObject ({}), false,
             [] (const juce::var&)
             {
                 juce::Array<juce::var> list;
                 for (auto& info : getBuiltins())
                     list.add (O().set ("processorType", makeBuiltinProcessorType (info.typeId))
                                   .set ("name", info.displayName)
                                   .set ("category", info.category)
                                   .set ("kind", info.kind == ProcessorKind::Instrument ? "instrument"
                                                 : info.kind == ProcessorKind::Effect   ? "effect"
                                                                                        : "midi_fx"));
                 for (auto& d : PluginManager::getInstance().getKnownPluginList().getTypes())
                     list.add (O().set ("processorType", PluginManager::processorTypeFor (d))
                                   .set ("name", d.name)
                                   .set ("category", d.category)
                                   .set ("vendor", d.manufacturerName)
                                   .set ("format", d.pluginFormatName)
                                   .set ("kind", d.isInstrument ? "instrument" : "effect"));
                 return ToolResult::json (
                     O().set ("processors", list).set ("note", "Plugins appear after scan_plugins (VST3, LV2; CLAP soon)."));
             });

        add ("scan_plugins",
             "Scan the standard plugin folders (VST3, LV2) for new or changed plugins. Each plugin is checked in a separate "
             "process, so a broken plugin cannot crash SYNTRA. Can take a while the first time.",
             schemaObject ({{"folders", schemaArray (schemaString ("Folder"), "Extra folders to search (absolute paths)")}}), false,
             [] (const juce::var& args)
             {
                 juce::StringArray extra;
                 if (auto* folders = args["folders"].getArray())
                     for (auto& f : *folders)
                     {
                         if (!juce::File::isAbsolutePath (f.toString()))
                             fail ("folders must be absolute paths");
                         extra.add (f.toString());
                     }
                 auto& pm = PluginManager::getInstance();
                 const int added = pm.scanAll (extra);
                 return ToolResult::json (O().set ("newPlugins", added)
                                              .set ("knownPlugins", pm.getKnownPluginList().getNumTypes())
                                              .set ("failedFiles", pm.getKnownPluginList().getBlacklistedFiles().size()));
             });

        add ("new_project",
             "Start a new empty project. In the SYNTRA app it opens in a new tab; in syntra-cli serve-mcp it replaces the open project "
             "(save first if needed).",
             schemaObject ({{"name", schemaString ("Project name")}, {"bpm", schemaNumber ("Tempo, default 130")}}), false,
             [] (const juce::var& args)
             {
                 auto p = Project::createDefault();
                 if (has (args, "name"))
                     p->setName (args["name"].toString(), nullptr);
                 if (has (args, "bpm"))
                     p->setBpm (number (args, "bpm", 130.0), nullptr);
                 p->getUndoManager().clearUndoHistory();
                 const auto error = host().replaceProject (std::move (p), {});
                 if (error.isNotEmpty())
                     fail (error);
                 return ToolResult::text ("Created a new project.");
             });

        add ("open_project",
             "Open a .snt project file, or import an FL Studio .flp (best effort: notes, patterns, playlist, mixer levels; no "
             "plugins or effects). The file must be inside the allowed folders. In the app it opens in a new tab.",
             schemaObject ({{"path", schemaString ("Absolute path of the .snt file")}}, {"path"}), false,
             [] (const juce::var& args)
             {
                 const juce::File file (text (args, "path"));
                 if (!juce::File::isAbsolutePath (text (args, "path")))
                     fail ("path must be absolute");
                 if (!isPathAllowed (file))
                     fail ("Access to " + file.getFullPathName() + " is not allowed");
                 juce::String error;
                 auto p = io::loadProject (file, error);
                 if (p == nullptr)
                     fail (error);
                 // an imported FL project is saved as .snt next to it, never over the .flp
                 error = host().replaceProject (std::move (p), file.hasFileExtension ("flp") ? file.withFileExtension ("snt") : file);
                 if (error.isNotEmpty())
                     fail (error);
                 return ToolResult::text ("Opened " + file.getFullPathName());
             });

        add ("save_project",
             "Save the project. Without path it saves to the current file; with path (ending in .snt) it saves there. "
             "collectSamples=true copies every sample the project uses into the file (\"collect & save\"), so it opens "
             "complete on another computer.",
             schemaObject ({{"path", schemaString ("Absolute path ending in .snt (optional)")},
                            {"collectSamples", schemaBoolean ("Copy the samples into the project file")}}),
             false,
             [] (const juce::var& args)
             {
                 auto file = host().getProjectFile();
                 if (has (args, "path"))
                 {
                     if (!juce::File::isAbsolutePath (text (args, "path")))
                         fail ("path must be absolute");
                     file = juce::File (text (args, "path"));
                     if (!file.hasFileExtension (io::kProjectExtension))
                         fail ("path must end in .snt");
                 }
                 if (file == juce::File())
                     fail ("The project has never been saved; pass a path");
                 if (!isPathAllowed (file))
                     fail ("Access to " + file.getFullPathName() + " is not allowed");
                 io::SaveOptions options;
                 options.collectSamples = (bool) args["collectSamples"];
                 io::SaveReport report;
                 const auto result = io::saveProject (project(), file, &host().getEngine(), options, &report);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 host().setProjectFile (file);
                 if (!options.collectSamples)
                     return ToolResult::text ("Saved " + file.getFullPathName());
                 juce::Array<juce::var> missing;
                 for (auto& m : report.missing)
                     missing.add (m);
                 return ToolResult::json (
                     O().set ("file", file.getFullPathName()).set ("collectedSamples", report.collected.size()).set ("missing", missing));
             });
    }

    // ---- composition tools ------------------------------------------------------------------------
    void registerCompositionTools()
    {
        add ("create_pattern", "Create a new pattern and make it the current one.",
             schemaObject (
                 {{"name", schemaString ("Pattern name")}, {"lengthBeats", schemaNumber ("Length in beats, default 16 (4 bars)")}}),
             true,
             [] (const juce::var& args)
             {
                 auto p = project().addPattern (text (args, "name", "Pattern " + juce::String (project().getPatterns().size() + 1)), um());
                 p.setLengthTicks (beatsToTicks (has (args, "lengthBeats") ? args["lengthBeats"] : juce::var (16.0), "lengthBeats"), um());
                 project().setCurrentPattern (p.getId());
                 return ToolResult::json (O().set ("id", p.getId()).set ("name", p.getName()));
             });

        add ("set_pattern", "Rename a pattern or change its length.",
             schemaObject (
                 {{"pattern", patternArg()}, {"name", schemaString ("New name")}, {"lengthBeats", schemaNumber ("New length in beats")}}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 if (has (args, "name"))
                     p.setName (text (args, "name"), um());
                 if (has (args, "lengthBeats"))
                     p.setLengthTicks (beatsToTicks (args["lengthBeats"], "lengthBeats"), um());
                 return ToolResult::json (patternToVar (p, false));
             });

        add ("set_current_pattern", "Select the pattern that plays in pattern mode (and is shown in the editors).",
             schemaObject ({{"pattern", patternArg()}}, {"pattern"}), false,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 project().setCurrentPattern (p.getId());
                 if (auto* ui = getUiBridge())
                     ui->selectPattern (p.getId());
                 return ToolResult::text ("Current pattern: " + p.getName());
             });

        add ("add_channel",
             "Add a channel (instrument) to the channel rack of a pattern (default: the current one; the rack shows the "
             "channels of the open pattern). See list_processors for processorType values.",
             schemaObject ({{"name", schemaString ("Channel name, e.g. Kick")},
                            {"processorType", schemaString ("e.g. builtin:testtone (see list_processors)")},
                            {"insert", schemaInteger ("Mixer insert to route to (default 0 = master)")},
                            {"pattern", schemaString ("Pattern name or id whose rack gets the channel (default: current)")}},
                           {"name", "processorType"}),
             true,
             [] (const juce::var& args)
             {
                 const auto type = text (args, "processorType");
                 if (createProcessorForType (type) == nullptr)
                     fail ("Unknown processorType '" + type + "' (see list_processors)");
                 auto ch = project().addChannel (text (args, "name"), type, um());
                 if (has (args, "insert"))
                     ch.setMixerInsert ((int) number (args, "insert", 0), um());
                 // an (empty) note list puts the channel into that pattern's rack (issue #68)
                 if (has (args, "pattern") || project().getCurrentPattern().isValid())
                     findPattern (args).getNoteList (ch.getId(), true, um());
                 return ToolResult::json (channelToVar (ch));
             });

        add ("set_channel",
             "Change channel settings. volume is a fader value 0..1 (0.8 = 0 dB) or use volumeDb; pan -1..1; pitch in semitones.",
             schemaObject ({{"channel", channelArg()},
                            {"name", schemaString ("New name")},
                            {"volume", schemaNumber ("Fader 0..1")},
                            {"volumeDb", schemaNumber ("Volume in dB (-60..+3.9)")},
                            {"pan", schemaNumber ("-1 (left) .. 1 (right)")},
                            {"pitch", schemaNumber ("Semitones -48..48")},
                            {"mute", schemaBoolean ("Mute")},
                            {"solo", schemaBoolean ("Solo")},
                            {"insert", schemaInteger ("Mixer insert (0 = master)")},
                            {"colour", schemaString ("Colour like #ff8800")}},
                           {"channel"}),
             true,
             [] (const juce::var& args)
             {
                 auto ch = findChannel (args["channel"]);
                 if (has (args, "name"))
                     ch.setName (text (args, "name"), um());
                 if (has (args, "volume"))
                     ch.setVolume ((float) number (args, "volume", 0.8), um());
                 if (has (args, "volumeDb"))
                     ch.setVolume (gainToFader (juce::Decibels::decibelsToGain ((float) number (args, "volumeDb", 0.0), -100.0f)), um());
                 if (has (args, "pan"))
                     ch.setPan ((float) number (args, "pan", 0.0), um());
                 if (has (args, "pitch"))
                     ch.setPitch ((float) number (args, "pitch", 0.0), um());
                 if (has (args, "mute"))
                     ch.setMuted ((bool) args["mute"], um());
                 if (has (args, "solo"))
                     ch.setSolo ((bool) args["solo"], um());
                 if (has (args, "insert"))
                     ch.setMixerInsert ((int) number (args, "insert", 0), um());
                 if (has (args, "colour"))
                     ch.setColour (juce::Colour::fromString (text (args, "colour").removeCharacters ("#").paddedLeft ('f', 8)), um());
                 return ToolResult::json (channelToVar (ch));
             });

        add ("remove_channel", "Delete a channel and all its notes.", schemaObject ({{"channel", channelArg()}}, {"channel"}), true,
             [] (const juce::var& args)
             {
                 auto ch = findChannel (args["channel"]);
                 const auto name = ch.getName();
                 project().removeChannel (ch.getId(), um());
                 return ToolResult::text ("Removed channel " + name);
             });

        auto noteSchema =
            schemaObject ({{"start", schemaNumber ("Start in beats from the pattern start")},
                           {"length", schemaNumber ("Length in beats (default 0.25)")},
                           {"key", schemaString ("MIDI number or name, e.g. 60 or C4")},
                           {"velocity", schemaNumber ("0..1, default 0.8")},
                           {"pan", schemaNumber ("Per-note pan -1..1 (default 0)")},
                           {"finePitch", schemaNumber ("Per-note detune in cents -100..100 (default 0)")},
                           {"release", schemaNumber ("Release velocity 0..1 (default 0.5)")},
                           {"slide", schemaBoolean ("Slide note: glides the notes sounding at its start to its key instead of playing")},
                           {"muted", schemaBoolean ("Muted note: stays in the pattern but does not play")}},
                          {"start", "key"});

        add ("add_notes", "Add notes to a channel in a pattern. Positions/lengths in beats. Extends the pattern if notes go past its end.",
             schemaObject ({{"pattern", patternArg()}, {"channel", channelArg()}, {"notes", schemaArray (noteSchema, "Notes to add")}},
                           {"channel", "notes"}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 auto ch = findChannel (args["channel"]);
                 const auto* notes = args["notes"].getArray();
                 if (notes == nullptr || notes->isEmpty())
                     fail ("notes must be a non-empty array");
                 if (notes->size() > 5000)
                     fail ("At most 5000 notes per call");
                 auto list = p.getNoteList (ch.getId(), true, um());
                 juce::int64 maxEnd = 0;
                 for (auto& n : *notes)
                 {
                     const auto start = beatsToTicks (n["start"], "start");
                     const auto length = has (n, "length") ? beatsToTicks (n["length"], "length") : kPpq / 4;
                     if (start < 0 || length <= 0)
                         fail ("start must be >= 0 and length > 0");
                     const float velocity = has (n, "velocity") ? (float) (double) n["velocity"] : 0.8f;
                     auto note = list.addNote (start, length, parseKey (n["key"]), velocity, um());
                     if (has (n, "pan"))
                         note.setPan ((float) (double) n["pan"], um());
                     if (has (n, "finePitch"))
                         note.setFinePitch ((float) (double) n["finePitch"], um());
                     if (has (n, "release"))
                         note.setRelease ((float) (double) n["release"], um());
                     if (has (n, "slide"))
                         note.setSlide ((bool) n["slide"], um());
                     if (has (n, "muted"))
                         note.setMuted ((bool) n["muted"], um());
                     maxEnd = juce::jmax (maxEnd, start + length);
                 }
                 keepOnSheet (p, list, um());
                 if (maxEnd > p.getLengthTicks())
                 {
                     const juce::int64 bar = (juce::int64) kPpq * 4;
                     p.setLengthTicks (((maxEnd + bar - 1) / bar) * bar, um());
                 }
                 return ToolResult::json (
                     O().set ("added", notes->size()).set ("pattern", p.getName()).set ("lengthBeats", ticksToBeats (p.getLengthTicks())));
             });

        add ("remove_notes", "Remove notes from a pattern. Filters combine (AND). With only the pattern given, pass all=true to clear it.",
             schemaObject ({{"pattern", patternArg()},
                            {"channel", schemaString ("Only this channel")},
                            {"key", schemaString ("Only this key")},
                            {"fromBeat", schemaNumber ("Only notes starting at or after this beat")},
                            {"toBeat", schemaNumber ("Only notes starting before this beat")},
                            {"all", schemaBoolean ("Confirm removing everything matched by the pattern alone")}}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 const bool filtered = has (args, "channel") || has (args, "key") || has (args, "fromBeat") || has (args, "toBeat");
                 if (!filtered && !(bool) args["all"])
                     fail ("No filter given; pass all=true to remove every note of the pattern");
                 const auto channelId = has (args, "channel") ? findChannel (args["channel"]).getId() : juce::String();
                 const int key = has (args, "key") ? parseKey (args["key"]) : -1;
                 const auto from =
                     has (args, "fromBeat") ? beatsToTicks (args["fromBeat"], "fromBeat") : std::numeric_limits<juce::int64>::min();
                 const auto to = has (args, "toBeat") ? beatsToTicks (args["toBeat"], "toBeat") : std::numeric_limits<juce::int64>::max();
                 int removed = 0;
                 for (auto& list : p.getNoteLists())
                 {
                     if (channelId.isNotEmpty() && list.getChannelId() != channelId)
                         continue;
                     for (auto& n : list.getNotes())
                         if ((key < 0 || n.getKey() == key) && n.getStart() >= from && n.getStart() < to)
                         {
                             list.removeNote (n, um());
                             ++removed;
                         }
                 }
                 return ToolResult::json (O().set ("removed", removed));
             });

        add ("transpose_notes", "Shift notes up or down by semitones (whole pattern or one channel).",
             schemaObject ({{"pattern", patternArg()},
                            {"channel", schemaString ("Only this channel")},
                            {"semitones", schemaInteger ("e.g. 12 = one octave up")}},
                           {"semitones"}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 const int semis = (int) number (args, "semitones", 0);
                 const auto channelId = has (args, "channel") ? findChannel (args["channel"]).getId() : juce::String();
                 int count = 0;
                 for (auto& list : p.getNoteLists())
                     if (channelId.isEmpty() || list.getChannelId() == channelId)
                         for (auto& n : list.getNotes())
                         {
                             n.setKey (n.getKey() + semis, um());
                             ++count;
                         }
                 return ToolResult::json (O().set ("transposed", count));
             });

        add ("quantize", "Snap note starts (and optionally lengths) to a grid. strength 1 = fully on the grid.",
             schemaObject ({{"pattern", patternArg()},
                            {"channel", schemaString ("Only this channel")},
                            {"gridBeats", schemaNumber ("Grid in beats, default 0.25 (16th notes)")},
                            {"strength", schemaNumber ("0..1, default 1")},
                            {"lengths", schemaBoolean ("Also quantize lengths")}}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 const auto grid = beatsToTicks (has (args, "gridBeats") ? args["gridBeats"] : juce::var (0.25), "gridBeats");
                 if (grid <= 0)
                     fail ("gridBeats must be > 0");
                 const double strength = juce::jlimit (0.0, 1.0, number (args, "strength", 1.0));
                 const auto channelId = has (args, "channel") ? findChannel (args["channel"]).getId() : juce::String();
                 int count = 0;
                 for (auto& list : p.getNoteLists())
                     if (channelId.isEmpty() || list.getChannelId() == channelId)
                         for (auto& n : list.getNotes())
                         {
                             const auto snapped = ((n.getStart() + grid / 2) / grid) * grid;
                             n.setStart (n.getStart() + (juce::int64) std::llround ((double) (snapped - n.getStart()) * strength), um());
                             if ((bool) args["lengths"])
                                 n.setLength (juce::jmax (grid, ((n.getLength() + grid / 2) / grid) * grid), um());
                             ++count;
                         }
                 return ToolResult::json (O().set ("quantized", count));
             });

        add ("set_steps",
             "Program a channel like a step sequencer: 'x' = hit (velocity), 'X' = accent (velocity 1.0), '-' or '.' = rest. "
             "Replaces this channel's notes inside the covered range. Example: steps \"x---x---x---x---\" with stepBeats 0.25 is "
             "a four-on-the-floor bar. Spaces and '|' are ignored.",
             schemaObject ({{"pattern", patternArg()},
                            {"channel", channelArg()},
                            {"steps", schemaString ("Step string, e.g. x---x---x---x---")},
                            {"stepBeats", schemaNumber ("Beats per step, default 0.25 (16th notes)")},
                            {"startBeat", schemaNumber ("Where the first step goes, default 0")},
                            {"key", schemaString ("Key for the hits, default C5 (72) like FL Studio's step sequencer")},
                            {"velocity", schemaNumber ("Velocity of 'x', default 0.78")}},
                           {"channel", "steps"}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 auto ch = findChannel (args["channel"]);
                 const auto steps = text (args, "steps").removeCharacters (" |\n\t");
                 if (steps.isEmpty() || !steps.containsOnly ("xX-.0123456789"))
                     fail ("steps may only contain x, X, -, . (spaces and | are ignored)");
                 const auto stepTicks = beatsToTicks (has (args, "stepBeats") ? args["stepBeats"] : juce::var (0.25), "stepBeats");
                 if (stepTicks <= 0)
                     fail ("stepBeats must be > 0");
                 const auto startTick = has (args, "startBeat") ? beatsToTicks (args["startBeat"], "startBeat") : 0;
                 const int key = has (args, "key") ? parseKey (args["key"]) : 72;
                 const float velocity = (float) juce::jlimit (0.0, 1.0, number (args, "velocity", 0.78));
                 const auto endTick = startTick + stepTicks * steps.length();

                 auto list = p.getNoteList (ch.getId(), true, um());
                 for (auto& n : list.getNotes())
                     if (n.getStart() >= startTick && n.getStart() < endTick)
                         list.removeNote (n, um());

                 int hits = 0;
                 for (int i = 0; i < steps.length(); ++i)
                 {
                     const auto c = steps[i];
                     if (c == 'x' || c == 'X')
                     {
                         list.addNote (startTick + i * stepTicks, stepTicks, key, c == 'X' ? 1.0f : velocity, um());
                         ++hits;
                     }
                 }
                 keepOnSheet (p, list, um());
                 if (endTick > p.getLengthTicks())
                     p.setLengthTicks (endTick, um());
                 return ToolResult::json (O().set ("hits", hits).set ("steps", steps.length()).set ("pattern", p.getName()));
             });

        add ("place_clip",
             "Place a pattern in the playlist (song mode). track starts at 1; startBeat in beats (bar n starts at (n-1)*4 in 4/4).",
             schemaObject ({{"pattern", patternArg()},
                            {"track", schemaInteger ("Playlist track, 1-based")},
                            {"startBeat", schemaNumber ("Start position in beats")},
                            {"lengthBeats", schemaNumber ("Clip length, default = pattern length")}},
                           {"track", "startBeat"}),
             true,
             [] (const juce::var& args)
             {
                 auto p = findPattern (args);
                 const int track = trackIndex (args, 1);
                 const auto start = beatsToTicks (args["startBeat"], "startBeat");
                 const auto length = has (args, "lengthBeats") ? beatsToTicks (args["lengthBeats"], "lengthBeats") : p.getLengthTicks();
                 if (start < 0 || length <= 0)
                     fail ("startBeat must be >= 0 and lengthBeats > 0");
                 auto clip = project().addClip ("pattern", p.getId(), track, start, length, um());
                 return ToolResult::json (O().set ("id", clip.getId()).set ("pattern", p.getName()).set ("track", track + 1));
             });

        add ("move_clip", "Move or resize a playlist clip.",
             schemaObject ({{"clip", schemaString ("Clip id (see list_playlist)")},
                            {"track", schemaInteger ("New track, 1-based")},
                            {"startBeat", schemaNumber ("New start in beats")},
                            {"lengthBeats", schemaNumber ("New length in beats")},
                            {"muted", schemaBoolean ("Mute or unmute the clip")}},
                           {"clip"}),
             true,
             [] (const juce::var& args)
             {
                 auto c = findClip (args["clip"]);
                 if (has (args, "track"))
                     c.setTrack (trackIndex (args, 1), um());
                 if (has (args, "startBeat"))
                     c.setStart (beatsToTicks (args["startBeat"], "startBeat"), um());
                 if (has (args, "lengthBeats"))
                     c.setLength (beatsToTicks (args["lengthBeats"], "lengthBeats"), um());
                 if (has (args, "muted"))
                     c.setMuted ((bool) args["muted"], um());
                 return ToolResult::json (
                     O().set ("id", c.getId()).set ("track", c.getTrack() + 1).set ("start", ticksToBeats (c.getStart())));
             });

        add ("delete_clip", "Remove a clip from the playlist.", schemaObject ({{"clip", schemaString ("Clip id")}}, {"clip"}), true,
             [] (const juce::var& args)
             {
                 auto c = findClip (args["clip"]);
                 project().removeClip (c.getId(), um());
                 return ToolResult::text ("Deleted clip");
             });

        add ("set_track", "Name or mute a playlist track. Tracks that do not exist yet are added (a new project has 16).",
             schemaObject ({{"track", schemaInteger ("Playlist track, 1-based")},
                            {"name", schemaString ("New name, e.g. Vocals")},
                            {"muted", schemaBoolean ("Mute or unmute everything on the track")}},
                           {"track"}),
             true,
             [] (const juce::var& args)
             {
                 if (!has (args, "track"))
                     fail ("track is required (1-based)");
                 const int index = trackIndex (args, 1);
                 for (auto& t : project().getTracks())
                 {
                     if (t.getIndex() != index)
                         continue;
                     if (has (args, "name"))
                         t.setName (text (args, "name"), um());
                     if (has (args, "muted"))
                         t.setMuted ((bool) args["muted"], um());
                     return ToolResult::json (O().set ("track", index + 1).set ("name", t.getName()).set ("muted", t.isMuted()));
                 }
                 fail ("No playlist track " + juce::String (index + 1));
             });

        add ("set_tempo", "Set the project tempo in BPM (10..999).", schemaObject ({{"bpm", schemaNumber ("Beats per minute")}}, {"bpm"}),
             true,
             [] (const juce::var& args)
             {
                 project().setBpm (number (args, "bpm", 130.0), um());
                 return ToolResult::json (O().set ("bpm", project().getBpm()));
             });

        add ("set_time_signature",
             "Set the time signature, e.g. 3/4. Without bar it is the song's own (from bar 1); with bar it changes from that "
             "bar on (bars counted from 1). remove=true deletes the change at that bar.",
             schemaObject ({{"numerator", schemaInteger ("Beats per bar")},
                            {"denominator", schemaInteger ("Note value: 2, 4, 8 or 16")},
                            {"bar", schemaInteger ("First bar with this signature (1 = start of the song)")},
                            {"remove", schemaBoolean ("Remove the change at bar")}},
                           {}),
             true,
             [] (const juce::var& args)
             {
                 const int bar = (int) number (args, "bar", 1) - 1;
                 if (bar < 0)
                     fail ("bar starts at 1");
                 if ((bool) args["remove"])
                 {
                     if (bar == 0)
                         fail ("The time signature at bar 1 can be changed but not removed");
                     project().removeTimeSigChange (bar, um());
                 }
                 else
                 {
                     if (!has (args, "numerator") || !has (args, "denominator"))
                         fail ("numerator and denominator are required");
                     project().setTimeSigAt (bar, (int) number (args, "numerator", 4), (int) number (args, "denominator", 4), um());
                 }
                 juce::Array<juce::var> sections;
                 const TimeSignatureMap meter (project());
                 for (auto& s : meter.getSections())
                     sections.add (O().set ("bar", s.bar + 1)
                                       .set ("signature", juce::String (s.numerator) + "/" + juce::String (s.denominator))
                                       .set ("startBeat", ticksToBeats (s.startTick)));
                 return ToolResult::json (O().set ("timeSignatures", sections));
             });

        add ("set_swing", "Global swing 0..1 (delays every second 16th note).",
             schemaObject ({{"swing", schemaNumber ("0..1")}}, {"swing"}), true,
             [] (const juce::var& args)
             {
                 project().setSwing ((float) number (args, "swing", 0.0), um());
                 return ToolResult::json (O().set ("swing", round3 (project().getSwing())));
             });
    }

    // ---- transport, history, render ---------------------------------------------------------------
    void registerTransportTools()
    {
        add ("play", "Start playback. mode: 'pattern' (loops the current pattern) or 'song' (plays the playlist).",
             schemaObject ({{"mode", schemaString ("pattern or song (default: keep current mode)")}}), false,
             [] (const juce::var& args)
             {
                 auto& e = host().getEngine();
                 if (has (args, "mode"))
                 {
                     const auto m = text (args, "mode");
                     if (m != "pattern" && m != "song")
                         fail ("mode must be 'pattern' or 'song'");
                     e.setPlayMode (m == "pattern" ? PlayMode::Pattern : PlayMode::Song);
                 }
                 e.play();
                 return ToolResult::text ("Playing");
             });

        add ("stop", "Stop playback (returns to the start).", schemaObject ({}), false,
             [] (const juce::var&)
             {
                 host().getEngine().stop();
                 return ToolResult::text ("Stopped");
             });

        add ("set_position", "Move the playhead to a position in beats.",
             schemaObject ({{"beat", schemaNumber ("Position in beats")}}, {"beat"}), false,
             [] (const juce::var& args)
             {
                 host().getEngine().setPositionTicks (juce::jmax ((juce::int64) 0, beatsToTicks (args["beat"], "beat")));
                 return ToolResult::text ("Moved");
             });

        add ("set_loop", "Loop a range (in beats) during playback; call with off=true to remove the loop.",
             schemaObject ({{"startBeat", schemaNumber ("Loop start")},
                            {"endBeat", schemaNumber ("Loop end")},
                            {"off", schemaBoolean ("Remove the loop")}}),
             false,
             [] (const juce::var& args)
             {
                 if ((bool) args["off"])
                 {
                     host().getEngine().setLoop (0, 0);
                     return ToolResult::text ("Loop off");
                 }
                 const auto s = beatsToTicks (args["startBeat"], "startBeat"), e = beatsToTicks (args["endBeat"], "endBeat");
                 if (s < 0 || e <= s)
                     fail ("endBeat must be after startBeat");
                 host().getEngine().setLoop (s, e);
                 return ToolResult::text ("Looping");
             });

        add ("get_transport_state", "Playing or not, mode, playhead position (beats), tempo and loop.", schemaObject ({}), false,
             [] (const juce::var&) { return ToolResult::json (transportToVar()); });

        add ("preview_note", "Play a single note on a channel right now (like pressing a key), for auditioning.",
             schemaObject ({{"channel", channelArg()},
                            {"key", schemaString ("MIDI number or name, default C5")},
                            {"velocity", schemaNumber ("0..1, default 0.8")},
                            {"durationMs", schemaInteger ("Note length in ms, default 500, max 10000")}},
                           {"channel"}),
             false,
             [] (const juce::var& args)
             {
                 const auto id = findChannel (args["channel"]).getId();
                 const int key = has (args, "key") ? parseKey (args["key"]) : 72;
                 const int ms = juce::jlimit (10, 10000, (int) number (args, "durationMs", 500));
                 host().getEngine().previewNote (id, key, (float) number (args, "velocity", 0.8), true);
                 juce::Timer::callAfterDelay (ms,
                                              [id, key]
                                              {
                                                  if (auto* h = getHost())
                                                      h->getEngine().previewNote (id, key, 0.0f, false);
                                              });
                 return ToolResult::text ("Playing " + keyName (key));
             });
    }

    // ---- sound: effects, parameters, mixer -------------------------------------------------------
    MixerInsert findInsert (const juce::var& v)
    {
        const auto textValue = v.toString().trim();
        if (v.isVoid() || textValue.isEmpty() || !textValue.containsOnly ("0123456789"))
            fail ("insert must be a number (0 = master)");
        auto ins = project().getInsert (textValue.getIntValue());
        if (!ins.isValid())
            fail ("No mixer insert " + v.toString() + " (0 = master; see list_mixer)");
        return ins;
    }

    struct Target
    {
        enum class Kind
        {
            ChannelVolume,
            ChannelPan,
            ChannelPitch,
            InsertVolume,
            InsertPan,
            MasterVolume,
            Tempo,
            Param
        } kind;
        Channel channel;
        MixerInsert insert;
        Slot slot;
        juce::AudioProcessor* processor = nullptr;
        juce::String paramId;
    };

    /** Parses the target grammar of docs/PLAN.md §5.1 (channel may be given by id or name). */
    Target parseTarget (const juce::String& t)
    {
        Target r{Target::Kind::Tempo};
        if (t == "tempo")
            return r;
        if (t == "master/volume")
        {
            r.kind = Target::Kind::MasterVolume;
            return r;
        }
        if (t.startsWith ("channel:"))
        {
            const auto rest = t.fromFirstOccurrenceOf ("channel:", false, false);
            const auto ref = rest.upToLastOccurrenceOf ("/", false, false);
            const auto what = rest.fromLastOccurrenceOf ("/", false, false);
            if (rest.contains ("/param:"))
            {
                r.channel = findChannel (rest.upToFirstOccurrenceOf ("/param:", false, false));
                r.kind = Target::Kind::Param;
                r.paramId = rest.fromFirstOccurrenceOf ("/param:", false, false);
                r.processor = host().getEngine().getChannelProcessor (r.channel.getId());
                return r;
            }
            r.channel = findChannel (ref);
            if (what == "volume")
                r.kind = Target::Kind::ChannelVolume;
            else if (what == "pan")
                r.kind = Target::Kind::ChannelPan;
            else if (what == "pitch")
                r.kind = Target::Kind::ChannelPitch;
            else
                fail ("Unknown channel property '" + what + "' (volume, pan, pitch or param:<id>)");
            return r;
        }
        if (t.startsWith ("insert:"))
        {
            const auto rest = t.fromFirstOccurrenceOf ("insert:", false, false);
            r.insert = findInsert (rest.upToFirstOccurrenceOf ("/", false, false).getIntValue());
            const auto what = rest.fromFirstOccurrenceOf ("/", false, false);
            if (what == "volume")
                r.kind = Target::Kind::InsertVolume;
            else if (what == "pan")
                r.kind = Target::Kind::InsertPan;
            else if (what.startsWith ("slot:") && what.contains ("/param:"))
            {
                const int k = what.fromFirstOccurrenceOf ("slot:", false, false).getIntValue();
                r.slot = r.insert.getSlot (k);
                if (!r.slot.isValid())
                    fail ("Insert " + juce::String (r.insert.getIndex()) + " has no effect in slot " + juce::String (k));
                r.kind = Target::Kind::Param;
                r.paramId = what.fromFirstOccurrenceOf ("/param:", false, false);
                r.processor = host().getEngine().getSlotProcessor (r.insert.getIndex(), k);
            }
            else
                fail ("Unknown insert target '" + what + "' (volume, pan or slot:<k>/param:<id>)");
            return r;
        }
        fail ("Unknown target '" + t +
              "'. Examples: channel:Kick/volume, channel:Bass/param:cutoff, insert:1/pan, "
              "insert:1/slot:0/param:threshold, master/volume, tempo");
    }

    juce::var paramToVar (juce::AudioProcessorParameter* p)
    {
        O o;
        o.set ("id", parameterIdOf (*p));
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto& range = ranged->getNormalisableRange();
            o.set ("value", round3 (range.convertFrom0to1 (p->getValue())));
            o.set ("min", round3 (range.start)).set ("max", round3 (range.end));
        }
        o.set ("name", p->getName (64)).set ("text", p->getCurrentValueAsText()).set ("label", p->getLabel());
        o.set ("normalized", round3 (p->getValue()));
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            juce::Array<juce::var> choices;
            for (auto& c : choice->choices)
                choices.add (c);
            o.set ("choices", choices);
        }
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
            o.set ("bool", true);
        return o;
    }

    juce::AudioProcessorParameter* findParam (juce::AudioProcessor& proc, const juce::String& id)
    {
        if (auto* p = findParameter (proc, id))
            return p;
        fail ("No parameter '" + id + "' (see get_params)");
    }

    /** Writes a live processor's state into the model as an undoable edit (engine sees it as already applied). */
    void storeState (const Target& t)
    {
        const auto encoded = encodeProcessorState (*t.processor);
        if (t.channel.isValid())
            Channel (t.channel).setProcessorState (encoded, um());
        else
            Slot (t.slot).setProcessorState (encoded, um());
    }

    // ---- sound of clips and presets ---------------------------------------------------------------
    double numberBetween (const juce::var& args, const char* name, double fallback, double low, double high)
    {
        const double v = number (args, name, fallback);
        if (!(v >= low && v <= high))
            fail (juce::String (name) + " must be between " + juce::String (low) + " and " + juce::String (high));
        return v;
    }

    juce::int64 positiveTicks (const juce::var& args, const char* name)
    {
        const auto ticks = beatsToTicks (args[name], name);
        if (ticks < 0)
            fail (juce::String (name) + " must be >= 0");
        return ticks;
    }

    /** How fast a clip really plays: audio clips ignore their speed while they are not stretched. */
    double playedSpeed (const Clip& c) { return c.getKind() == "audio" && c.getStretchMode() == "none" ? 1.0 : c.getSpeed(); }

    /** Sets the sound settings a call names. A new speed keeps the same part of the recording, like in the playlist: length,
        offset and fades are scaled, and then replaced by the ones in the call. */
    void applyClipSound (Clip clip, const juce::var& args)
    {
        const bool isAudio = clip.getKind() == "audio";
        if (!isAudio && clip.getKind() != "pattern")
            fail ("Automation clips have no sound settings (use move_clip for position and length)");

        juce::StringArray modes{"none", "resample", "stretch", "transient", "speech"};
        if (!isAudio)
            modes.add ("notes");
        const double oldSpeed = playedSpeed (clip);
        const double speed = numberBetween (args, "speed", oldSpeed, kMinClipSpeed, kMaxClipSpeed);
        const double semitones = numberBetween (args, "pitch", clip.getPitchSemis(), -24.0, 24.0);
        const bool changesSound = (has (args, "speed") && speed != 1.0) || (has (args, "pitch") && semitones != 0.0);
        auto mode = text (args, "stretchMode", clip.getStretchMode());
        if (!modes.contains (mode))
            fail ("stretchMode must be one of: " + modes.joinIntoString (", "));
        if (isAudio && mode == "none" && changesSound)
        {
            if (has (args, "stretchMode"))
                fail ("stretchMode 'none' plays the file as it is; use stretch, transient, speech or resample with speed and pitch");
            mode = "stretch";
        }
        if (mode == "resample" && has (args, "pitch") && semitones != 0.0)
            fail ("With stretchMode 'resample' the pitch follows the speed; use stretch, transient or speech to set it");

        if (mode != clip.getStretchMode())
            clip.setStretchMode (mode, um());
        const double newSpeed = isAudio && mode == "none" ? 1.0 : speed;
        if (newSpeed != clip.getSpeed())
            clip.setSpeed (newSpeed, um());
        const float pitch = mode == "resample" ? 0.0f : (float) (isAudio ? semitones : std::round (semitones));
        if (pitch != clip.getPitchSemis())
            clip.setPitchSemis (pitch, um());
        if (const double factor = oldSpeed / newSpeed; factor != 1.0)
        {
            const auto scaled = [factor] (juce::int64 ticks) { return (juce::int64) std::llround ((double) ticks * factor); };
            clip.setLength (scaled (clip.getLength()), um());
            clip.setOffset (scaled (clip.getOffset()), um());
            clip.setFadeIn (scaled (clip.getFadeIn()), um());
            clip.setFadeOut (scaled (clip.getFadeOut()), um());
        }

        if (has (args, "offsetBeats"))
            clip.setOffset (positiveTicks (args, "offsetBeats"), um());
        if (has (args, "fadeInBeats"))
            clip.setFadeIn (positiveTicks (args, "fadeInBeats"), um());
        if (has (args, "fadeOutBeats"))
            clip.setFadeOut (positiveTicks (args, "fadeOutBeats"), um());
        if (has (args, "gainDb"))
            clip.setGainDb ((float) numberBetween (args, "gainDb", 0.0, -100.0, 24.0), um());
        if (has (args, "insert"))
        {
            if (!isAudio)
                fail ("A pattern plays through the inserts of its channels; use set_channel");
            clip.setMixerInsert (findInsert (args["insert"]).getIndex(), um());
        }
    }

    /** A sound file named in a call: one the song already uses, an absolute path, or a file in the export folder. */
    juce::File findSoundFile (const juce::String& ref)
    {
        if (ref.isEmpty())
            fail ("file is required");
        for (auto& f : project().getAudioFiles())
            if (f.getPath() == ref)
                return juce::File (ref);
        const auto file = juce::File::isAbsolutePath (ref) ? juce::File (ref) : host().getExportFolder().getChildFile (ref);
        if (!isPathAllowed (file))
            fail ("Access to " + file.getFullPathName() + " is not allowed. Copy it into the folder of the saved project or into " +
                  host().getExportFolder().getFullPathName());
        if (!file.existsAsFile())
            fail ("There is no file " + file.getFullPathName());
        return file;
    }

    double soundFileSeconds (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            fail (file.getFullPathName() + " is not a sound file SYNTRA can read (WAV, AIFF, FLAC, OGG or MP3)");
        return (double) reader->lengthInSamples / reader->sampleRate;
    }

    PresetInstrument& findPresets (const Channel& channel, juce::AudioProcessor*& processor)
    {
        processor = host().getEngine().getChannelProcessor (channel.getId());
        auto* presets = dynamic_cast<PresetInstrument*> (processor);
        if (presets == nullptr)
            fail ("'" + channel.getName() + "' has no presets (the built-in synth, drum synth and instrument have)");
        return *presets;
    }

    /** "3", "Kick: Punchy" or a part of a name that fits only one preset. */
    int findPreset (const juce::StringArray& names, const juce::String& ref)
    {
        if (ref.isNotEmpty() && ref.containsOnly ("0123456789"))
        {
            // a long number would overflow an int and come out negative
            if (const juce::int64 index = ref.getLargeIntValue(); ref.length() <= 9 && index < names.size())
                return (int) index;
            fail ("There are only " + juce::String (names.size()) + " presets (0.." + juce::String (names.size() - 1) + ")");
        }
        if (const int index = names.indexOf (ref, true); index >= 0)
            return index;
        juce::StringArray fitting;
        int last = -1;
        for (int i = 0; i < names.size(); ++i)
            if (ref.isNotEmpty() && names[i].containsIgnoreCase (ref))
            {
                fitting.add (names[i]);
                last = i;
            }
        if (fitting.size() == 1)
            return last;
        fail (fitting.isEmpty() ? "No preset '" + ref + "' (see list_presets)"
                                : "'" + ref + "' fits several presets: " + fitting.joinIntoString (", "));
    }

    void registerSoundTools()
    {
        const char* const speedText = "0.1..10, 1 = original; keeps the pitch unless stretchMode is resample";
        const char* const modeText = "none (file as it is), stretch (music), transient (drums), speech (voices) or resample (pitch "
                                     "follows the speed). Default: stretch when speed or pitch is given";
        add ("place_audio_clip",
             "Put a recording (vocals, loop, sample ...) into the playlist as an audio clip. The same file can be placed many times, "
             "each clip with its own part of it (offsetBeats + lengthBeats), e.g. to rearrange or chop vocals. The file must be in an "
             "allowed folder (the saved project's folder or the export folder) or already be used in the song.",
             schemaObject ({{"file", schemaString ("Absolute path, or a file name in the export folder (WAV, AIFF, FLAC, OGG or MP3)")},
                            {"track", schemaInteger ("Playlist track, 1-based")},
                            {"startBeat", schemaNumber ("Start position in beats")},
                            {"lengthBeats", schemaNumber ("Clip length (default: the rest of the file)")},
                            {"offsetBeats", schemaNumber ("Where in the recording to start, in beats at the song's tempo (default 0)")},
                            {"insert", schemaInteger ("Mixer insert the clip plays through (default 0 = master)")},
                            {"gainDb", schemaNumber ("Clip volume in dB (default 0)")},
                            {"fadeInBeats", schemaNumber ("Fade in (default 0)")},
                            {"fadeOutBeats", schemaNumber ("Fade out (default 0)")},
                            {"speed", schemaNumber (speedText)},
                            {"pitch", schemaNumber ("Semitones, -24..24")},
                            {"stretchMode", schemaString (modeText)}},
                           {"file", "track", "startBeat"}),
             true,
             [] (const juce::var& args)
             {
                 const auto file = findSoundFile (text (args, "file"));
                 const double seconds = soundFileSeconds (file);
                 const auto start = positiveTicks (args, "startBeat");
                 const int track = trackIndex (args, 1);
                 const auto audioFile = project().addAudioFile (file.getFullPathName(), um());
                 auto clip = project().addClip ("audio", audioFile.getId(), track, start, kPpq, um());
                 applyClipSound (clip, args);
                 const auto whole = (juce::int64) std::llround (seconds / playedSpeed (clip) * project().getBpm() / 60.0 * kPpq);
                 if (clip.getOffset() >= whole)
                     fail ("offsetBeats is past the end of the file (it is " + juce::String (ticksToBeats (whole)) + " beats long)");
                 const auto length = has (args, "lengthBeats") ? positiveTicks (args, "lengthBeats") : whole - clip.getOffset();
                 if (length <= 0)
                     fail ("lengthBeats must be > 0");
                 clip.setLength (length, um());
                 auto v = clipToVar (clip);
                 v.getDynamicObject()->setProperty ("fileLengthBeats", ticksToBeats (whole));
                 return ToolResult::json (v);
             });

        add ("set_clip",
             "Change how an audio or pattern clip sounds: volume, fades, speed, pitch and which part it plays. Only the given values "
             "change. A new speed also changes the clip's length, so that it still plays the same part.",
             schemaObject ({{"clip", schemaString ("Clip id (see list_playlist)")},
                            {"gainDb", schemaNumber ("Clip volume in dB")},
                            {"fadeInBeats", schemaNumber ("Fade in")},
                            {"fadeOutBeats", schemaNumber ("Fade out")},
                            {"offsetBeats", schemaNumber ("Where in the recording or pattern the clip starts")},
                            {"lengthBeats", schemaNumber ("Clip length")},
                            {"speed", schemaNumber (speedText)},
                            {"pitch", schemaNumber ("Semitones, -24..24 (whole ones for patterns)")},
                            {"stretchMode", schemaString (juce::String (modeText) + ". Patterns also have notes (only the notes move)")},
                            {"insert", schemaInteger ("Mixer insert (audio clips only)")}},
                           {"clip"}),
             true,
             [] (const juce::var& args)
             {
                 auto clip = findClip (args["clip"]);
                 applyClipSound (clip, args);
                 if (has (args, "lengthBeats"))
                 {
                     const auto length = positiveTicks (args, "lengthBeats");
                     if (length <= 0)
                         fail ("lengthBeats must be > 0");
                     clip.setLength (length, um());
                 }
                 return ToolResult::json (clipToVar (clip));
             });

        add ("list_presets", "Ready-made sounds of a channel's built-in instrument (e.g. Super saw, Acid line, Kick: Punchy).",
             schemaObject ({{"channel", channelArg()}}, {"channel"}), false,
             [] (const juce::var& args)
             {
                 juce::AudioProcessor* processor = nullptr;
                 const auto channel = findChannel (args["channel"]);
                 const auto& presets = findPresets (channel, processor);
                 const auto names = presets.listPresets();
                 juce::Array<juce::var> list;
                 for (int i = 0; i < names.size(); ++i)
                 {
                     O o;
                     o.set ("index", i).set ("name", names[i]);
                     if (const auto group = presets.getPresetGroup (i); group.isNotEmpty())
                         o.set ("group", group);
                     list.add (o);
                 }
                 return ToolResult::json (O().set ("current", presets.getPresetName()).set ("presets", list));
             });

        add (
            "load_preset",
            "Load a ready-made sound into a channel's built-in instrument. It replaces all of the instrument's settings; fine-tune it "
            "afterwards with set_param.",
            schemaObject ({{"channel", channelArg()}, {"preset", schemaString ("Name (or a clear part of it) or index, see list_presets")}},
                          {"channel", "preset"}),
            true,
            [] (const juce::var& args)
            {
                auto channel = findChannel (args["channel"]);
                juce::AudioProcessor* processor = nullptr;
                auto& presets = findPresets (channel, processor);
                const auto names = presets.listPresets();
                const int index = findPreset (names, text (args, "preset").trim());
                presets.applyPreset (index);
                channel.setProcessorState (encodeProcessorState (*processor), um());
                O result;
                result.set ("channel", channel.getName()).set ("index", index).set ("preset", names[index]);
                if (!presets.isLoaded())
                    result.set ("note", "Silent for now: the recorded sounds of this instrument are not downloaded yet. The user can "
                                        "download them in SYNTRA, in the channel's instrument panel");
                return ToolResult::json (result);
            });

        add ("get_params",
             "Parameters of a channel's instrument or of an effect: id, name, value in real units (with min/max), text and "
             "normalized 0..1 value. target: channel:<id or name> or insert:<n>/slot:<k>.",
             schemaObject ({{"target", schemaString ("channel:<id or name> | insert:<n>/slot:<k>")}}, {"target"}), false,
             [] (const juce::var& args)
             {
                 const auto t = text (args, "target");
                 juce::AudioProcessor* proc = nullptr;
                 if (t.startsWith ("channel:"))
                     proc =
                         host().getEngine().getChannelProcessor (findChannel (t.fromFirstOccurrenceOf ("channel:", false, false)).getId());
                 else if (t.startsWith ("insert:") && t.contains ("/slot:"))
                     proc = host().getEngine().getSlotProcessor (t.fromFirstOccurrenceOf ("insert:", false, false).getIntValue(),
                                                                 t.fromFirstOccurrenceOf ("/slot:", false, false).getIntValue());
                 else
                     fail ("target must be channel:<id or name> or insert:<n>/slot:<k>");
                 if (proc == nullptr)
                     fail ("Nothing loaded at " + t);
                 juce::Array<juce::var> list;
                 for (auto* p : proc->getParameters())
                     list.add (paramToVar (p));
                 return ToolResult::json (O().set ("processor", proc->getName()).set ("parameters", list));
             });

        add ("set_param",
             "Set a value. Targets: channel:<ch>/volume (fader 0..1, 0.8 = 0 dB), channel:<ch>/pan (-1..1), channel:<ch>/pitch "
             "(semitones), channel:<ch>/param:<id>, insert:<n>/volume, insert:<n>/pan, insert:<n>/slot:<k>/param:<id>, "
             "master/volume, tempo (BPM). Processor parameters take real units (e.g. Hz, dB) unless normalized=true; "
             "choice parameters also accept the choice name. Parameters of VST3/LV2 plugins take 0..1 or the plugin's own text "
             "(e.g. \"-6 dB\"). Each call is one undo step.",
             schemaObject ({{"target", schemaString ("See description")},
                            {"value", schemaString ("Number (or choice name / true/false)")},
                            {"normalized", schemaBoolean ("value is 0..1 instead of real units")}},
                           {"target", "value"}),
             true,
             [] (const juce::var& args)
             {
                 auto t = parseTarget (text (args, "target"));
                 const auto v = args["value"];
                 auto num = [&v]
                 {
                     if (v.isString() && !v.toString().trim().containsOnly ("-+.0123456789eE"))
                         fail ("value must be a number for this target");
                     return (double) v;
                 };
                 switch (t.kind)
                 {
                 case Target::Kind::Tempo:
                     project().setBpm (num(), um());
                     break;
                 case Target::Kind::MasterVolume:
                     project().setMasterVolume ((float) num(), um());
                     break;
                 case Target::Kind::ChannelVolume:
                     t.channel.setVolume ((float) num(), um());
                     break;
                 case Target::Kind::ChannelPan:
                     t.channel.setPan ((float) num(), um());
                     break;
                 case Target::Kind::ChannelPitch:
                     t.channel.setPitch ((float) num(), um());
                     break;
                 case Target::Kind::InsertVolume:
                     t.insert.setVolume ((float) num(), um());
                     break;
                 case Target::Kind::InsertPan:
                     t.insert.setPan ((float) num(), um());
                     break;
                 case Target::Kind::Param:
                 {
                     if (t.processor == nullptr)
                         fail ("The processor is not loaded");
                     auto* p = findParam (*t.processor, t.paramId);
                     float normalized;
                     if ((bool) args["normalized"])
                         normalized = (float) num();
                     else if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p);
                              choice != nullptr && choice->choices.contains (v.toString(), true))
                         normalized = choice->convertTo0to1 ((float) choice->choices.indexOf (v.toString(), true));
                     else if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr &&
                              (v.isBool() || v.toString() == "true" || v.toString() == "false"))
                         normalized = (bool) v || v.toString() == "true" ? 1.0f : 0.0f;
                     else if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                         normalized = ranged->convertTo0to1 ((float) num());
                     else // a hosted plugin's parameter: its own text format (e.g. "-6 dB"), or 0..1 for a bare number
                         normalized =
                             v.toString().trim().containsOnly ("-+.0123456789eE") ? (float) num() : p->getValueForText (v.toString());
                     p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, normalized));
                     storeState (t);
                     return ToolResult::json (paramToVar (p));
                 }
                 }
                 return ToolResult::text ("Set " + text (args, "target"));
             });

        add ("list_controller_mappings", "MIDI controllers (CC) mapped to targets, by MIDI learn or map_controller.", schemaObject ({}),
             false,
             [] (const juce::var&)
             {
                 juce::Array<juce::var> list;
                 for (auto& m : project().getControllerMappings())
                     list.add (O().set ("id", m.getId())
                                   .set ("device", m.getDeviceName())
                                   .set ("midiChannel", m.getMidiChannel())
                                   .set ("cc", m.getCc())
                                   .set ("target", m.getTarget())
                                   .set ("min", round3 (m.getMin()))
                                   .set ("max", round3 (m.getMax())));
                 return ToolResult::json (O().set ("mappings", list));
             });

        add ("map_controller",
             "Map a MIDI controller (CC 0..119) to a target (same targets as set_param). The controller's range moves the target "
             "between min and max (normalized 0..1: volume = fader, pan 0 = left, tempo 0..1 = 20..300 BPM, pitch = -12..12 "
             "semitones). Replaces a mapping of the same device, channel and CC.",
             schemaObject ({{"cc", schemaInteger ("Controller number 0..119")},
                            {"target", schemaString ("Target, e.g. insert:1/slot:0/param:cutoff")},
                            {"midiChannel", schemaInteger ("1..16, 0 or omitted = any channel")},
                            {"device", schemaString ("MIDI input name; omitted = any device")},
                            {"min", schemaNumber ("Normalized value at controller 0 (default 0)")},
                            {"max", schemaNumber ("Normalized value at controller 127 (default 1)")}},
                           {"cc", "target"}),
             true,
             [] (const juce::var& args)
             {
                 const auto target = text (args, "target");
                 parseTarget (target); // fails with a helpful message for unknown targets
                 const int cc = (int) number (args, "cc", -1);
                 if (cc < 0 || cc > 119)
                     fail ("cc must be 0..119");
                 auto m = project().addControllerMapping (text (args, "device"),
                                                          juce::jlimit (0, 16, (int) number (args, "midiChannel", 0)), cc, target, um());
                 m.setRange ((float) number (args, "min", 0.0), (float) number (args, "max", 1.0), um());
                 return ToolResult::json (O().set ("id", m.getId()));
             });

        add ("remove_controller_mapping", "Remove a MIDI controller mapping by id (see list_controller_mappings).",
             schemaObject ({{"id", schemaString ("Mapping id")}}, {"id"}), true,
             [] (const juce::var& args)
             {
                 const auto id = text (args, "id");
                 const auto before = project().getControllerMappings().size();
                 project().removeControllerMapping (id, um());
                 if (project().getControllerMappings().size() == before)
                     fail ("No controller mapping with id " + id);
                 return ToolResult::text ("Removed");
             });

        add ("midi_learn",
             "Map the next MIDI controller that is moved on a connected MIDI device to a target (same targets as set_param). "
             "Ask the user to move the knob; list_controller_mappings shows the result. An empty target cancels.",
             schemaObject ({{"target", schemaString ("Target, or empty to cancel")}}, {"target"}), false,
             [] (const juce::var& args)
             {
                 const auto target = text (args, "target");
                 if (target.isNotEmpty())
                     parseTarget (target);
                 host().getEngine().startMidiLearn (target);
                 return ToolResult::text (target.isEmpty() ? "MIDI learn cancelled" : "Waiting for a MIDI controller for " + target);
             });

        add (
            "add_effect",
            "Put an effect into a mixer insert's slot (0..9, default: first free). Route channels to the insert with set_channel insert=n.",
            schemaObject ({{"insert", schemaInteger ("Mixer insert (0 = master)")},
                           {"processorType", schemaString ("e.g. builtin:eq, builtin:compressor, builtin:reverb (see list_processors)")},
                           {"slot", schemaInteger ("Slot 0..9 (optional)")}},
                          {"insert", "processorType"}),
            true,
            [] (const juce::var& args)
            {
                auto ins = findInsert (args["insert"]);
                const auto type = text (args, "processorType");
                const auto* info = findBuiltin (builtinTypeIdFrom (type));
                if (createProcessorForType (type) == nullptr || (info != nullptr && info->kind != ProcessorKind::Effect))
                    fail ("'" + type + "' is not an effect (see list_processors)");
                int slot = has (args, "slot") ? (int) number (args, "slot", 0) : -1;
                if (slot < 0)
                    for (int k = 0; k < MixerInsert::kNumSlots && slot < 0; ++k)
                        if (!ins.getSlot (k).isValid())
                            slot = k;
                if (slot < 0 || slot >= MixerInsert::kNumSlots)
                    fail ("No free slot (0..9) on insert " + juce::String (ins.getIndex()));
                ins.setSlotProcessor (slot, type, um());
                return ToolResult::json (O().set ("insert", ins.getIndex()).set ("slot", slot).set ("processorType", type));
            });

        add ("remove_effect", "Remove the effect from a mixer slot.",
             schemaObject ({{"insert", schemaInteger ("Mixer insert")}, {"slot", schemaInteger ("Slot 0..9")}}, {"insert", "slot"}), true,
             [] (const juce::var& args)
             {
                 auto ins = findInsert (args["insert"]);
                 const int slot = (int) number (args, "slot", 0);
                 if (!ins.getSlot (slot).isValid())
                     fail ("Slot " + juce::String (slot) + " is empty");
                 ins.clearSlot (slot, um());
                 return ToolResult::text ("Removed");
             });

        add ("set_effect", "Bypass an effect or set its dry/wet mix (0 = dry, 1 = wet).",
             schemaObject ({{"insert", schemaInteger ("Mixer insert")},
                            {"slot", schemaInteger ("Slot 0..9")},
                            {"bypass", schemaBoolean ("Bypass")},
                            {"mix", schemaNumber ("Dry/wet 0..1")}},
                           {"insert", "slot"}),
             true,
             [] (const juce::var& args)
             {
                 auto slot = findInsert (args["insert"]).getSlot ((int) number (args, "slot", 0));
                 if (!slot.isValid())
                     fail ("That slot is empty");
                 if (has (args, "bypass"))
                     slot.setBypassed ((bool) args["bypass"], um());
                 if (has (args, "mix"))
                     slot.setMix ((float) number (args, "mix", 1.0), um());
                 return ToolResult::json (O().set ("bypass", slot.isBypassed()).set ("mix", round3 (slot.getMix())));
             });

        add ("set_insert", "Change a mixer insert: name, volume (fader 0..1 or volumeDb), pan, mute, solo.",
             schemaObject ({{"insert", schemaInteger ("Mixer insert (0 = master)")},
                            {"name", schemaString ("Name")},
                            {"volume", schemaNumber ("Fader 0..1 (0.8 = 0 dB)")},
                            {"volumeDb", schemaNumber ("Volume in dB")},
                            {"pan", schemaNumber ("-1..1")},
                            {"mute", schemaBoolean ("Mute")},
                            {"solo", schemaBoolean ("Solo")}},
                           {"insert"}),
             true,
             [] (const juce::var& args)
             {
                 auto ins = findInsert (args["insert"]);
                 if (has (args, "name"))
                     ins.setName (text (args, "name"), um());
                 if (has (args, "volume"))
                     ins.setVolume ((float) number (args, "volume", 0.8), um());
                 if (has (args, "volumeDb"))
                     ins.setVolume (gainToFader (juce::Decibels::decibelsToGain ((float) number (args, "volumeDb", 0.0), -100.0f)), um());
                 if (has (args, "pan"))
                     ins.setPan ((float) number (args, "pan", 0.0), um());
                 if (has (args, "mute"))
                     ins.setMuted ((bool) args["mute"], um());
                 if (has (args, "solo"))
                     ins.setSolo ((bool) args["solo"], um());
                 return ToolResult::json (
                     O().set ("insert", ins.getIndex()).set ("volume", round3 (ins.getVolume())).set ("pan", round3 (ins.getPan())));
             });

        add (
            "set_route",
            "Route one mixer insert into another (or as sidechain). Without any route an insert feeds the master. Use remove=true to "
            "delete a route. Routes that would create a loop are ignored by the engine.",
            schemaObject ({{"from", schemaInteger ("Source insert (not 0)")},
                           {"to", schemaInteger ("Target insert")},
                           {"level", schemaNumber ("Send level, fader 0..1 (0.8 = 0 dB)")},
                           {"sidechain", schemaBoolean ("Feed the target's sidechain input instead of its audio")},
                           {"remove", schemaBoolean ("Remove this route")}},
                          {"from", "to"}),
            true,
            [] (const juce::var& args)
            {
                auto from = findInsert (args["from"]);
                auto to = findInsert (args["to"]);
                if (from.getIndex() == 0 || from.getIndex() == to.getIndex())
                    fail ("from must not be the master or the same insert as to");
                const bool sidechain = (bool) args["sidechain"];
                Route existing;
                for (auto& r : from.getRoutes())
                    if (r.getTargetInsert() == to.getIndex() && r.isSidechain() == sidechain)
                        existing = r;
                if ((bool) args["remove"])
                {
                    if (!existing.isValid())
                        fail ("No such route");
                    from.removeRoute (existing, um());
                    return ToolResult::text ("Route removed");
                }
                const float level = (float) number (args, "level", 0.8);
                if (existing.isValid())
                    existing.setLevel (level, um());
                else
                    from.addRoute (to.getIndex(), level, sidechain, um());
                return ToolResult::json (
                    O().set ("from", from.getIndex()).set ("to", to.getIndex()).set ("level", round3 (level)).set ("sidechain", sidechain));
            });

        add ("create_automation",
             "Automate a value over time in song mode: creates an automation curve and places it as a clip in the playlist. "
             "Values are normalized 0..1: volume = fader (0.8 = 0 dB), pan 0 = left / 0.5 = centre / 1 = right, tempo maps "
             "0..1 to 20..300 BPM, processor parameters use their normalized value (see get_params). Point positions are in "
             "beats from the clip start. Targets as in set_param (channel:<ch>/volume|pan|param:<id>, insert:<n>/volume|pan, "
             "insert:<n>/slot:<k>/param:<id>, master/volume, tempo). Channel pitch cannot be automated yet.",
             schemaObject ({{"target", schemaString ("What to automate")},
                            {"points", schemaArray (schemaObject ({{"beat", schemaNumber ("Position in beats")},
                                                                   {"value", schemaNumber ("Normalized 0..1")},
                                                                   {"tension", schemaNumber ("-1..1 curve bend to the next point")},
                                                                   {"shape", schemaString ("linear (default), hold or smooth")}},
                                                                  {"beat", "value"}),
                                                    "Curve points")},
                            {"name", schemaString ("Name shown in the playlist")},
                            {"track", schemaInteger ("Playlist track for the clip (1-based, default: the last track)")},
                            {"startBeat", schemaNumber ("Clip start in the song (default 0)")},
                            {"lengthBeats", schemaNumber ("Clip length (default: up to the last point, at least one bar)")}},
                           {"target", "points"}),
             true,
             [] (const juce::var& args)
             {
                 auto target = parseTarget (text (args, "target"));
                 if (target.kind == Target::Kind::ChannelPitch)
                     fail ("Channel pitch cannot be automated yet");
                 // store the canonical target (channel by id, not name)
                 auto targetText = text (args, "target");
                 if (target.channel.isValid())
                 {
                     const auto rest = targetText.fromFirstOccurrenceOf ("channel:", false, false);
                     const auto suffix = rest.contains ("/param:") ? rest.fromFirstOccurrenceOf ("/param:", true, false)
                                                                   : rest.fromLastOccurrenceOf ("/", true, false);
                     targetText = "channel:" + target.channel.getId() + suffix;
                 }
                 const auto* points = args["points"].getArray();
                 if (points == nullptr || points->isEmpty())
                     fail ("points must be a non-empty array");

                 auto automation = project().addAutomation (targetText, text (args, "name", targetText), um());
                 juce::int64 last = 0;
                 for (auto& p : *points)
                 {
                     const auto tick = beatsToTicks (p["beat"], "beat");
                     if (tick < 0)
                         fail ("beat must be >= 0");
                     auto point = automation.addPoint (tick, (float) (double) p["value"], um());
                     if (has (p, "tension"))
                         point.setTension ((float) (double) p["tension"], um());
                     if (has (p, "shape"))
                     {
                         const auto shape = p["shape"].toString();
                         if (shape != "linear" && shape != "hold" && shape != "smooth")
                             fail ("shape must be linear, hold or smooth");
                         point.setShape (shape, um());
                     }
                     last = juce::jmax (last, tick);
                 }

                 const int numTracks = juce::jmax (1, (int) project().getTracks().size());
                 const int track = trackIndex (args, numTracks);
                 const auto start = has (args, "startBeat") ? beatsToTicks (args["startBeat"], "startBeat") : 0;
                 const juce::int64 bar = (juce::int64) kPpq * 4;
                 const auto length = has (args, "lengthBeats") ? beatsToTicks (args["lengthBeats"], "lengthBeats") : juce::jmax (bar, last);
                 auto clip = project().addClip ("automation", automation.getId(), track, juce::jmax ((juce::int64) 0, start),
                                                juce::jmax ((juce::int64) 1, length), um());
                 return ToolResult::json (O().set ("automationId", automation.getId())
                                              .set ("clipId", clip.getId())
                                              .set ("target", targetText)
                                              .set ("track", track + 1));
             });

        add ("analyze_audio",
             "Measure an audio file (e.g. one written by render): duration, peak, RMS, loudness (LUFS), clipping, silence and the "
             "level per octave band (31.5 Hz .. 16 kHz). Use it to judge balance, e.g. too much low end or harsh highs.",
             schemaObject ({{"file", schemaString ("Absolute path, or a file name in the export folder")}}, {"file"}), false,
             [] (const juce::var& args)
             {
                 const auto name = text (args, "file");
                 const auto file = juce::File::isAbsolutePath (name) ? juce::File (name) : host().getExportFolder().getChildFile (name);
                 if (!isPathAllowed (file))
                     fail ("Access to " + file.getFullPathName() + " is not allowed");
                 juce::AudioBuffer<float> buffer;
                 double rate = 0.0;
                 const auto result = io::readAudioFile (file, buffer, rate);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 auto v = io::analyse (buffer, rate).toVar();
                 juce::Array<juce::var> bands;
                 for (auto& [f, db] : io::octaveSpectrum (buffer, rate))
                     bands.add (O().set ("hz", f).set ("db", std::round (db * 10.0) / 10.0));
                 v.getDynamicObject()->setProperty ("octaveBands", bands);
                 v.getDynamicObject()->setProperty ("file", file.getFullPathName());
                 return ToolResult::json (v);
             });
    }

    void registerMidiTools()
    {
        add ("select_channel", "Select the channel that MIDI keyboards play and record into (like clicking it in the channel rack).",
             schemaObject ({{"channel", channelArg()}}, {"channel"}), false,
             [] (const juce::var& args)
             {
                 auto ch = findChannel (args["channel"]);
                 project().setSelectedChannel (ch.getId());
                 return ToolResult::text ("Selected " + ch.getName());
             });

        add ("set_recording",
             "Recording options for MIDI keyboard input: arm/disarm recording, quantize grid for recorded notes and overdub/replace mode. "
             "Recording happens while the transport plays and recording is armed; notes go into the current pattern on the selected "
             "channel.",
             schemaObject (
                 {{"armed", schemaBoolean ("Arm recording")},
                  {"quantizeBeats", schemaNumber ("Grid for recorded note starts in beats (0 = off, 0.25 = 16ths)")},
                  {"mode", schemaString ("overdub (keep existing notes) or replace (clear the channel's notes when recording starts)")}}),
             false,
             [] (const juce::var& args)
             {
                 if (has (args, "armed"))
                     host().getEngine().setRecordArmed ((bool) args["armed"]);
                 if (has (args, "quantizeBeats"))
                     project().setRecordQuantize (juce::jmax ((juce::int64) 0, beatsToTicks (args["quantizeBeats"], "quantizeBeats")));
                 if (has (args, "mode"))
                 {
                     const auto m = text (args, "mode");
                     if (m != "overdub" && m != "replace")
                         fail ("mode must be overdub or replace");
                     project().setRecordReplaceMode (m == "replace");
                 }
                 O out;
                 if (has (args, "armed"))
                     out.set ("armed", (bool) args["armed"]);
                 return ToolResult::json (out.set ("quantizeBeats", ticksToBeats (project().getRecordQuantize()))
                                              .set ("mode", project().isRecordReplaceMode() ? "replace" : "overdub"));
             });

        add ("set_metronome", "Turn the metronome click on or off.", schemaObject ({{"on", schemaBoolean ("Metronome on")}}, {"on"}), false,
             [] (const juce::var& args)
             {
                 host().getEngine().setMetronome ((bool) args["on"]);
                 return ToolResult::text ((bool) args["on"] ? "Metronome on" : "Metronome off");
             });

        add ("import_midi",
             "Import a standard MIDI file (.mid): one new channel per track and a new pattern with all notes (also sets tempo and "
             "time signature). The file must be inside the allowed folders.",
             schemaObject ({{"path", schemaString ("Absolute path of the .mid file")},
                            {"processorType", schemaString ("Instrument for the new channels (see list_processors)")},
                            {"applyTempo", schemaBoolean ("Use the file's tempo and time signature (default true)")}},
                           {"path"}),
             true,
             [] (const juce::var& args)
             {
                 const auto path = text (args, "path");
                 if (!juce::File::isAbsolutePath (path))
                     fail ("path must be absolute");
                 const juce::File file (path);
                 if (!isPathAllowed (file))
                     fail ("Access to " + file.getFullPathName() + " is not allowed");
                 io::MidiImportOptions options;
                 options.processorType = text (args, "processorType");
                 options.applyTempo = has (args, "applyTempo") ? (bool) args["applyTempo"] : true;
                 io::MidiImportResult r;
                 const auto result = io::importMidiFile (project(), file, options, um(), &r);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 juce::Array<juce::var> ids;
                 for (auto& id : r.channelIds)
                     ids.add (id);
                 return ToolResult::json (
                     O().set ("patternId", r.patternId).set ("channelIds", ids).set ("notes", r.numNotes).set ("bpm", r.bpm));
             });

        add ("import_musicxml",
             "Import sheet music (MusicXML .musicxml/.xml or compressed .mxl): one new channel per part and a new pattern "
             "(also sets tempo and time signature). The file must be inside the allowed folders.",
             schemaObject ({{"path", schemaString ("Absolute path of the MusicXML file")},
                            {"processorType", schemaString ("Instrument for the new channels (see list_processors)")},
                            {"applyTempo", schemaBoolean ("Use the score's tempo and time signature (default true)")}},
                           {"path"}),
             true,
             [] (const juce::var& args)
             {
                 const auto path = text (args, "path");
                 if (!juce::File::isAbsolutePath (path))
                     fail ("path must be absolute");
                 const juce::File file (path);
                 if (!isPathAllowed (file))
                     fail ("Access to " + file.getFullPathName() + " is not allowed");
                 io::MusicXmlImportOptions options;
                 options.processorType = text (args, "processorType");
                 options.applyTempo = has (args, "applyTempo") ? (bool) args["applyTempo"] : true;
                 io::MusicXmlImportResult r;
                 const auto result = io::importMusicXml (project(), file, options, um(), &r);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 juce::Array<juce::var> ids, warnings;
                 for (auto& id : r.channelIds)
                     ids.add (id);
                 for (auto& w : r.warnings)
                     warnings.add (w);
                 return ToolResult::json (
                     O().set ("patternId", r.patternId).set ("channelIds", ids).set ("notes", r.numNotes).set ("warnings", warnings));
             });

        add ("export_musicxml",
             "Export a pattern (default: current) or the song as MusicXML sheet music into the export folder (opens in MuseScore, "
             "Finale, Sibelius, Dorico). One part per channel; key and clef from sheet mode.",
             schemaObject ({{"mode", schemaString ("pattern (default) or song")},
                            {"pattern", schemaString ("Pattern for pattern mode (default: current)")},
                            {"fileName", schemaString ("File name (default: <project>.musicxml)")}}),
             false,
             [] (const juce::var& args)
             {
                 io::MusicXmlExportOptions options;
                 const auto mode = text (args, "mode", "pattern");
                 if (mode != "song" && mode != "pattern")
                     fail ("mode must be 'song' or 'pattern'");
                 options.song = mode == "song";
                 if (!options.song)
                     options.patternId = findPattern (args).getId();
                 auto name = juce::File::createLegalFileName (text (args, "fileName"));
                 if (name.isEmpty())
                     name =
                         juce::File::createLegalFileName (project().getName().isNotEmpty() ? project().getName() : juce::String ("export"));
                 if (!name.endsWithIgnoreCase (".musicxml") && !name.endsWithIgnoreCase (".xml"))
                     name << ".musicxml";
                 const auto file = host().getExportFolder().getChildFile (name);
                 const auto result = io::exportMusicXml (project(), options, file);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 return ToolResult::json (O().set ("file", file.getFullPathName()));
             });

        add ("export_midi", "Export the song (playlist) or a pattern as a standard MIDI file into the export folder.",
             schemaObject ({{"mode", schemaString ("song (default) or pattern")},
                            {"pattern", schemaString ("Pattern for pattern mode (default: current)")},
                            {"fileName", schemaString ("File name (default: <project>.mid)")}}),
             false,
             [] (const juce::var& args)
             {
                 io::MidiExportOptions options;
                 const auto mode = text (args, "mode", "song");
                 if (mode != "song" && mode != "pattern")
                     fail ("mode must be 'song' or 'pattern'");
                 options.song = mode == "song";
                 if (!options.song)
                     options.patternId = findPattern (args).getId();
                 auto name = juce::File::createLegalFileName (text (args, "fileName"));
                 if (name.isEmpty())
                     name =
                         juce::File::createLegalFileName (project().getName().isNotEmpty() ? project().getName() : juce::String ("export"));
                 if (!name.endsWithIgnoreCase (".mid"))
                     name << ".mid";
                 const auto file = host().getExportFolder().getChildFile (name);
                 const auto result = io::exportMidiFile (project(), options, file);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 return ToolResult::json (O().set ("file", file.getFullPathName()));
             });
    }

    void registerHistoryTools()
    {
        add ("undo", "Undo the last change (the user's or the AI's).", schemaObject ({}), false,
             [] (const juce::var&)
             {
                 auto& u = project().getUndoManager();
                 if (!u.canUndo())
                     fail ("Nothing to undo");
                 const auto name = u.getUndoDescription();
                 u.undo();
                 return ToolResult::text ("Undid: " + name);
             });

        add ("redo", "Redo the last undone change.", schemaObject ({}), false,
             [] (const juce::var&)
             {
                 auto& u = project().getUndoManager();
                 if (!u.canRedo())
                     fail ("Nothing to redo");
                 const auto name = u.getRedoDescription();
                 u.redo();
                 return ToolResult::text ("Redid: " + name);
             });

        add ("get_ai_log", "Recent tool calls made by AI clients (newest last).",
             schemaObject ({{"limit", schemaInteger ("Max entries, default 20")}}), false,
             [] (const juce::var& args)
             {
                 const int limit = juce::jlimit (1, 200, (int) number (args, "limit", 20));
                 const auto& log = getAiLog();
                 juce::Array<juce::var> list;
                 for (size_t i = log.size() > (size_t) limit ? log.size() - (size_t) limit : 0; i < log.size(); ++i)
                     list.add (O().set ("time", log[i].time.toISO8601 (true))
                                   .set ("tool", log[i].tool)
                                   .set ("summary", log[i].summary)
                                   .set ("error", log[i].isError));
                 return ToolResult::json (O().set ("entries", list));
             });

        add ("render",
             "Render the song or a pattern to an audio file in the export folder (WAV, FLAC, OGG, MP3 or M4A; MP3/M4A need "
             "ffmpeg) and report how it sounds in numbers: duration, peak and RMS in dBFS, integrated loudness in LUFS, clipping "
             "and silence. Use it to check your work; startBeat and endBeat render only a part of the song, which is much faster. "
             "stems=true writes one file per mixer insert.",
             schemaObject ({{"mode", schemaString ("song (default) or pattern")},
                            {"pattern", schemaString ("Pattern to render in pattern mode (default: current)")},
                            {"loops", schemaInteger ("Pattern repetitions, default 1")},
                            {"startBeat", schemaNumber ("Song mode: render from here (default: the beginning)")},
                            {"endBeat", schemaNumber ("Song mode: render up to here (default: the end of the song)")},
                            {"tailSeconds", schemaNumber ("Extra seconds after the end, default 1")},
                            {"fileName", schemaString ("Output file name (default: <project>-<time>.<format>)")},
                            {"format", schemaString ("wav (default), flac, ogg, mp3 or m4a")},
                            {"bits", schemaInteger ("WAV/FLAC bit depth: 16, 24 (default) or 32 (float WAV)")},
                            {"normalize", schemaBoolean ("Scale so the peak is at -0.3 dBFS")},
                            {"stems", schemaBoolean ("One file per mixer insert")}}),
             false,
             [] (const juce::var& args)
             {
                 io::RenderOptions options;
                 const auto mode = text (args, "mode", "song");
                 if (mode != "song" && mode != "pattern")
                     fail ("mode must be 'song' or 'pattern'");
                 options.mode = mode == "pattern" ? PlayMode::Pattern : PlayMode::Song;
                 if (options.mode == PlayMode::Pattern)
                     options.patternId = findPattern (args).getId();
                 if (has (args, "startBeat") || has (args, "endBeat"))
                 {
                     if (options.mode == PlayMode::Pattern)
                         fail ("startBeat and endBeat only work with mode 'song'");
                     if (has (args, "startBeat"))
                         options.startTick = positiveTicks (args, "startBeat");
                     if (has (args, "endBeat"))
                         options.endTick = positiveTicks (args, "endBeat");
                     if (io::renderLengthTicks (project(), options) <= 0)
                         fail ("Nothing to render between these beats");
                 }
                 options.patternLoops = juce::jlimit (1, 64, (int) number (args, "loops", 1));
                 options.tailSeconds = juce::jlimit (0.0, 30.0, number (args, "tailSeconds", 1.0));

                 auto name = juce::File::createLegalFileName (text (args, "fileName"));
                 if (name.isEmpty())
                     name = juce::File::createLegalFileName (project().getName().isNotEmpty() ? project().getName()
                                                                                              : juce::String ("render")) +
                            "-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
                 io::ExportOptions exportOptions;
                 if (!io::formatFromExtension (text (args, "format", "wav"), exportOptions.format))
                     fail ("format must be wav, flac, ogg, mp3 or m4a");
                 const auto ext = io::extensionFor (exportOptions.format);
                 if (!name.endsWithIgnoreCase (ext))
                     name = juce::File (name).getFileNameWithoutExtension() + ext;
                 const auto file = host().getExportFolder().getChildFile (name);
                 exportOptions.render = options;
                 exportOptions.bitsPerSample = (int) number (args, "bits", 24);
                 exportOptions.normalize = (bool) args["normalize"];
                 exportOptions.stems = (bool) args["stems"];

                 io::storeProcessorStates (project(), host().getEngine());
                 io::ExportResult exported;
                 const auto result = io::exportAudio (project(), exportOptions, file, &exported);
                 if (result.failed())
                     fail (result.getErrorMessage());
                 auto v = exported.stats.toVar();
                 v.getDynamicObject()->setProperty ("file", exported.files.front().getFullPathName());
                 if (exported.files.size() > 1)
                 {
                     juce::Array<juce::var> files;
                     for (auto& f : exported.files)
                         files.add (f.getFullPathName());
                     v.getDynamicObject()->setProperty ("files", files);
                 }
                 return ToolResult::json (v);
             });
    }
} // namespace

void registerCoreTools()
{
    registerProjectTools();
    registerCompositionTools();
    registerTransportTools();
    registerSoundTools();
    registerMidiTools();
    registerHistoryTools();
}
} // namespace syntra::mcp
