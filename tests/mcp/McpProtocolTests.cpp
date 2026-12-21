#include "engine/BuiltinProcessor.h"
#include "engine/Engine.h"
#include "engine/EngineFacade.h"
#include "engine/ProcessorRegistry.h"
#include "instruments/Instruments.h"
#include "mcp/McpServer.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

using namespace syntra;
using namespace syntra::mcp;

namespace
{
class TestHost : public Host
{
public:
    TestHost()
    {
        registerCoreBuiltins();
        replaceProject (Project::createDefault(), {});
        setHost (this);
        registerCoreTools();
    }
    ~TestHost() override
    {
        setHost (nullptr);
        engine = nullptr;
    }

    Project& getProject() override { return *project; }
    EngineFacade& getEngine() override { return *engine; }
    juce::File getProjectFile() const override { return file; }
    void setProjectFile (const juce::File& f) override { file = f; }
    juce::File getExportFolder() const override { return exports.getFile(); }
    juce::Array<juce::File> getAllowedFolders() const override { return allowed; }
    juce::String replaceProject (std::unique_ptr<Project> p, const juce::File& f) override
    {
        engine = nullptr;
        project = std::move (p);
        file = f;
        engine = createEngine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
        return {};
    }

    std::unique_ptr<Project> project;
    std::unique_ptr<EngineFacade> engine;
    juce::File file;
    juce::TemporaryFile exports{"syntra-exports"};
    juce::Array<juce::File> allowed;
};

class ClosedHost final : public TestHost
{
public:
    Project& getProject() override
    {
        ++numForcedProjects;
        return TestHost::getProject();
    }

    Project* findOpenProject() override
    {
        ++numLookups;
        return isOpen ? project.get() : nullptr;
    }

    bool isOpen = false;
    int numForcedProjects = 0;
    int numLookups = 0;
};

bool runWatcher (const ClosedHost& host)
{
    const int numLookups = host.numLookups;
    for (int i = 0; i < 300 && host.numLookups == numLookups; ++i)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }

    return host.numLookups > numLookups;
}

juce::String meta()
{
    return R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}})";
}

HttpResponse modernCall (Dispatcher& d, const juce::String& method, const juce::String& paramsInner, const juce::String& name = {})
{
    HttpRequest r;
    r.body = R"({"jsonrpc":"2.0","id":7,"method":")" + method + R"(","params":{)" + paramsInner + (paramsInner.isEmpty() ? "" : ",") +
             meta() + "}}";
    r.protocolVersionHeader = kModernVersion;
    r.methodHeader = method;
    r.nameHeader = name;
    return d.handle (r);
}

juce::var callTool (Dispatcher& d, const juce::String& tool, const juce::String& argsJson)
{
    auto res = modernCall (d, "tools/call", R"("name":")" + tool + R"(","arguments":)" + argsJson, tool);
    REQUIRE (res.status == 200);
    auto v = juce::JSON::parse (res.body);
    return v["result"];
}

/** A 440 Hz tone in the export folder, where the tools may read it. Deleted at the end of the test. */
struct ExportedTone
{
    ExportedTone (const Host& host, const juce::String& name, double seconds) : file (host.getExportFolder().getChildFile (name))
    {
        REQUIRE (file.getParentDirectory().createDirectory().wasOk());
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> audio (1, (int) (48000 * seconds));
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
    ~ExportedTone() { file.deleteFile(); }

    juce::File file;
};

juce::String quoted (const juce::String& s) { return juce::JSON::toString (juce::var (s)); }
} // namespace

TEST_CASE ("Legacy initialize creates a session and negotiates the version", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    HttpRequest r;
    r.body = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{}}})";
    auto res = d.handle (r);
    CHECK (res.status == 200);
    CHECK (res.sessionId.isNotEmpty());
    auto v = juce::JSON::parse (res.body);
    CHECK (v["result"]["protocolVersion"].toString() == "2025-06-18");
    CHECK (v["result"]["serverInfo"]["name"].toString() == "SYNTRA");

    r.body = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1999-01-01"}})";
    CHECK (juce::JSON::parse (d.handle (r).body)["result"]["protocolVersion"].toString() == kLegacyVersions[0]);

    // legacy request with an unknown session id -> 404
    HttpRequest list;
    list.body = R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})";
    list.sessionIdHeader = "bogus";
    CHECK (d.handle (list).status == 404);
    list.sessionIdHeader = res.sessionId;
    CHECK (d.handle (list).status == 200);
    CHECK (d.endSession (res.sessionId));
    CHECK (d.handle (list).status == 404);
}

TEST_CASE ("Notifications and malformed bodies", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    HttpRequest r;
    r.body = R"({"jsonrpc":"2.0","method":"notifications/initialized"})";
    CHECK (d.handle (r).status == 202);
    r.body = "not json";
    CHECK (d.handle (r).status == 400);
    r.body = "[1,2]";
    CHECK (d.handle (r).status == 400);
}

TEST_CASE ("Modern requests are validated", "[mcp]")
{
    TestHost host;
    Dispatcher d;

    auto ok = modernCall (d, "server/discover", "");
    CHECK (ok.status == 200);
    auto discover = juce::JSON::parse (ok.body)["result"];
    CHECK (discover["supportedVersions"][0].toString() == "2026-07-28");
    CHECK (discover["resultType"].toString() == "complete");
    CHECK (discover["cacheScope"].toString() == "public");
    CHECK ((int) discover["ttlMs"] > 0);

    HttpRequest r;
    r.body = R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{)" + meta() + "}}";
    r.protocolVersionHeader = kModernVersion; // Mcp-Method missing
    auto bad = d.handle (r);
    CHECK (bad.status == 400);
    CHECK ((int) juce::JSON::parse (bad.body)["error"]["code"] == -32020);

    r.body =
        R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2030-01-01","io.modelcontextprotocol/clientCapabilities":{}}}})";
    r.methodHeader = "tools/list";
    auto unsupported = d.handle (r);
    CHECK (unsupported.status == 400);
    CHECK ((int) juce::JSON::parse (unsupported.body)["error"]["code"] == -32022);

    auto unknown = modernCall (d, "does/not/exist", "");
    CHECK (unknown.status == 404);

    // Mcp-Name must match the tool name
    auto mismatch = modernCall (d, "tools/call", R"("name":"list_channels","arguments":{})", "other");
    CHECK (mismatch.status == 400);
    // base64-encoded header values are decoded
    CHECK (Dispatcher::decodeHeaderValue ("=?base64?bGlzdF9jaGFubmVscw==?=") == "list_channels");
}

TEST_CASE ("Composition tools edit the project with one undo step each", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    auto& um = host.project->getUndoManager();

    auto added = callTool (d, "add_channel", R"({"name":"Kick","processorType":"builtin:testtone"})");
    CHECK_FALSE ((bool) added["isError"]);
    REQUIRE (host.project->getChannels().size() == 1);
    CHECK (um.getUndoDescription() == "AI: add_channel");

    auto steps = callTool (d, "set_steps", R"({"channel":"kick","steps":"x---x---x--- X---","key":"C3"})");
    CHECK_FALSE ((bool) steps["isError"]);
    auto notes = host.project->getCurrentPattern().getNoteList (host.project->getChannels()[0].getId(), false, nullptr).getNotes();
    REQUIRE (notes.size() == 4);
    CHECK (notes[0].getKey() == 48);
    CHECK (notes[3].getStart() == 12 * 240);
    CHECK (notes[3].getVelocity() == 1.0f);

    callTool (d, "add_notes", R"({"channel":"Kick","notes":[{"start":20,"length":1,"key":"F#4","velocity":0.5}]})");
    CHECK (host.project->getCurrentPattern().getLengthTicks() == 24 * kPpq); // extended to whole bars

    auto pattern = callTool (d, "get_pattern", "{}");
    CHECK ((int) pattern["structuredContent"]["noteCount"] == 5);

    um.undo(); // add_notes
    CHECK (host.project->getCurrentPattern().getLengthTicks() == 16 * kPpq);
    um.undo(); // set_steps
    um.undo(); // add_channel
    CHECK (host.project->getChannels().empty());
}

TEST_CASE ("Tool errors are reported and leave no partial edits", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    callTool (d, "add_channel", R"({"name":"Lead","processorType":"builtin:testtone"})");
    const auto before = host.project->toXmlString();

    // second note has an invalid key -> whole call fails, first note must not remain
    auto r = callTool (d, "add_notes", R"({"channel":"Lead","notes":[{"start":0,"key":60},{"start":1,"key":"H9"}]})");
    CHECK ((bool) r["isError"]);
    CHECK (host.project->toXmlString() == before);

    CHECK ((bool) callTool (d, "add_channel", R"({"name":"X","processorType":"builtin:nope"})")["isError"]);
    CHECK ((bool) callTool (d, "remove_notes", "{}")["isError"]); // needs all=true
    CHECK ((bool) callTool (d, "open_project", R"({"path":"/etc/passwd"})")["isError"]);

    auto unknownTool = modernCall (d, "tools/call", R"("name":"nope","arguments":{})", "nope");
    CHECK ((int) juce::JSON::parse (unknownTool.body)["error"]["code"] == -32602);

    CHECK (getAiLog().back().isError);
}

TEST_CASE ("Render tool reports audio statistics", "[mcp][render]")
{
    TestHost host;
    Dispatcher d;
    callTool (d, "set_tempo", R"({"bpm":120})");
    callTool (d, "add_channel", R"({"name":"Tone","processorType":"builtin:testtone"})");
    callTool (d, "set_steps", R"({"channel":"Tone","steps":"x-x-x-x-","key":69})");
    auto r = callTool (d, "render", R"({"mode":"pattern","tailSeconds":0.5,"fileName":"test"})");
    REQUIRE_FALSE ((bool) r["isError"]);
    const auto stats = r["structuredContent"];
    CHECK_FALSE ((bool) stats["silent"]);
    CHECK ((double) stats["durationSeconds"] > 8.0);
    CHECK (juce::File (stats["file"].toString()).existsAsFile());
    juce::File (stats["file"].toString()).deleteFile();
}

TEST_CASE ("Resources list and read", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    auto list = modernCall (d, "resources/list", "");
    CHECK (juce::JSON::parse (list.body)["result"]["resources"].size() >= 3);

    auto project = modernCall (d, "resources/read", R"("uri":"syntra://project")", "syntra://project");
    CHECK (juce::JSON::parse (project.body)["result"]["contents"][0]["text"].toString().contains ("<PROJECT"));

    auto missing = modernCall (d, "resources/read", R"("uri":"syntra://nope")", "syntra://nope");
    CHECK ((int) juce::JSON::parse (missing.body)["error"]["code"] == -32602);
}

TEST_CASE ("Key names parse like C4 = 60", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    callTool (d, "add_channel", R"({"name":"P","processorType":"builtin:testtone"})");
    callTool (
        d, "add_notes",
        R"({"channel":"P","notes":[{"start":0,"key":"C4"},{"start":1,"key":"c#4"},{"start":2,"key":"Bb3"},{"start":3,"key":"C-1"}]})");
    auto notes = host.project->getCurrentPattern().getNoteList (host.project->getChannels()[0].getId(), false, nullptr).getNotes();
    REQUIRE (notes.size() == 4);
    CHECK (notes[0].getKey() == 60);
    CHECK (notes[1].getKey() == 61);
    CHECK (notes[2].getKey() == 58);
    CHECK (notes[3].getKey() == 0);
}

TEST_CASE ("Path checks resist .. tricks and symlinks", "[mcp][security]")
{
    TestHost host;
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-allowed-" + juce::Uuid().toString());
    const auto allowedDir = base.getChildFile ("allowed");
    const auto outside = base.getChildFile ("outside");
    allowedDir.createDirectory();
    outside.createDirectory();
    host.allowed = {allowedDir};

    CHECK (isPathAllowed (allowedDir.getChildFile ("song.snt")));
    CHECK (isPathAllowed (allowedDir.getChildFile ("sub/deeper/song.snt")));
    CHECK_FALSE (isPathAllowed (outside.getChildFile ("song.snt")));
    CHECK_FALSE (isPathAllowed (juce::File (allowedDir.getFullPathName() + "/../outside/song.snt")));
    CHECK_FALSE (isPathAllowed (juce::File (allowedDir.getFullPathName() + "-sibling/song.snt"))); // prefix but not inside

#if JUCE_LINUX || JUCE_MAC
    const auto link = allowedDir.getChildFile ("link");
    REQUIRE (outside.createSymbolicLink (link, true));
    CHECK_FALSE (isPathAllowed (link.getChildFile ("song.snt"))); // symlink pointing outside
#endif
    base.deleteRecursively();
}

TEST_CASE ("Sound tools: effects, parameters with undo, routing, analysis", "[mcp][fx]")
{
    TestHost host;
    Dispatcher d;
    auto* engine = dynamic_cast<Engine*> (host.engine.get());
    REQUIRE (engine != nullptr);

    callTool (d, "add_channel", R"({"name":"Tone","processorType":"builtin:testtone","insert":1})");
    auto added = callTool (d, "add_effect", R"({"insert":"1","processorType":"builtin:eq"})");
    REQUIRE_FALSE ((bool) added["isError"]);
    CHECK ((int) added["structuredContent"]["slot"] == 0);
    CHECK ((bool) callTool (d, "add_effect", R"({"insert":1,"processorType":"builtin:testtone"})")["isError"]); // not an effect

    auto params = callTool (d, "get_params", R"({"target":"insert:1/slot:0"})");
    CHECK (params["structuredContent"]["parameters"].size() == 33); // 8 bands x 4 + output

    auto set = callTool (d, "set_param", R"({"target":"insert:1/slot:0/param:b1_gain","value":6})");
    REQUIRE_FALSE ((bool) set["isError"]);
    CHECK (std::abs ((double) set["structuredContent"]["value"] - 6.0) < 0.01);
    engine->rebuildNow(); // in the app the engine syncs after every change (message loop)
    callTool (d, "set_param", R"({"target":"insert:1/slot:0/param:b1_type","value":"Low Cut"})");
    engine->rebuildNow();
    auto* eq = host.engine->getSlotProcessor (1, 0);
    REQUIRE (eq != nullptr);
    auto gainParam = [eq] { return dynamic_cast<BuiltinProcessor*> (eq)->getParameterState().getRawParameterValue ("b1_gain")->load(); };
    CHECK (std::abs (gainParam() - 6.0f) < 0.01f);

    // each set_param is one undo step that also restores the live effect
    host.project->getUndoManager().undo(); // type
    host.project->getUndoManager().undo(); // gain
    engine->rebuildNow();
    CHECK (std::abs (gainParam()) < 0.01f);

    callTool (d, "set_param", R"({"target":"channel:Tone/volume","value":0.5})");
    CHECK (host.project->getChannels()[0].getVolume() == 0.5f);
    CHECK ((bool) callTool (d, "set_param", R"({"target":"channel:Tone/loudness","value":1})")["isError"]);

    auto route = callTool (d, "set_route", R"({"from":1,"to":2,"level":0.8})");
    CHECK_FALSE ((bool) route["isError"]);
    CHECK (host.project->getInsert (1).getRoutes().size() == 1);
    CHECK ((bool) callTool (d, "set_route", R"({"from":0,"to":2})")["isError"]);

    callTool (d, "set_steps", R"({"channel":"Tone","steps":"x-x-x-x-","key":69})");
    auto r = callTool (d, "render", R"({"mode":"pattern","tailSeconds":0.2,"fileName":"analyze"})");
    const auto file = r["structuredContent"]["file"].toString();
    auto a = callTool (d, "analyze_audio", R"({"file":"analyze.wav"})");
    REQUIRE_FALSE ((bool) a["isError"]);
    const auto bands = a["structuredContent"]["octaveBands"];
    REQUIRE (bands.size() == 10);
    // the 440 Hz test tone puts the most energy into the 500 Hz octave band (354..707 Hz)
    int loudest = 0;
    for (int i = 1; i < bands.size(); ++i)
        if ((double) bands[i]["db"] > (double) bands[loudest]["db"])
            loudest = i;
    CHECK ((double) bands[loudest]["hz"] == 500.0);
    juce::File (file).deleteFile();
}

TEST_CASE ("create_automation stores the curve and places a clip", "[mcp][automation]")
{
    TestHost host;
    Dispatcher d;
    callTool (d, "add_channel", R"({"name":"Lead","processorType":"builtin:testtone"})");
    auto r = callTool (
        d, "create_automation",
        R"({"target":"channel:Lead/pan","points":[{"beat":0,"value":0},{"beat":8,"value":1,"shape":"smooth"}],"track":5,"startBeat":4})");
    REQUIRE_FALSE ((bool) r["isError"]);
    auto automations = host.project->getAutomations();
    REQUIRE (automations.size() == 1);
    CHECK (automations[0].getTarget() == "channel:" + host.project->getChannels()[0].getId() + "/pan");
    CHECK (automations[0].getPoints().size() == 2);
    auto clips = host.project->getClips();
    REQUIRE (clips.size() == 1);
    CHECK (clips[0].getKind() == "automation");
    CHECK (clips[0].getTrack() == 4);
    CHECK (clips[0].getStart() == 4 * kPpq);
    CHECK (clips[0].getLength() == 8 * kPpq);

    CHECK ((bool) callTool (d, "create_automation", R"({"target":"channel:Lead/pitch","points":[{"beat":0,"value":0}]})")["isError"]);
    CHECK ((bool) callTool (d, "create_automation",
                            R"({"target":"channel:Lead/pan","points":[{"beat":0,"value":0,"shape":"zigzag"}]})")["isError"]);
    CHECK (host.project->getAutomations().size() == 1); // failed calls left nothing behind
}

TEST_CASE ("syntra://project leaves UI-only data out (issue #21)", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    host.project->getUiState().appendChild (juce::ValueTree ("COVER").setProperty ("data", "QUJDREVGRw==", nullptr), nullptr);
    auto r = modernCall (d, "resources/read", R"("uri":"syntra://project")", "syntra://project");
    const auto text = juce::JSON::parse (r.body)["result"]["contents"][0]["text"].toString();
    CHECK (text.contains ("<PROJECT"));
    CHECK_FALSE (text.contains ("COVER"));
    CHECK (host.project->toXmlString().contains ("COVER")); // the project itself still has it
}

TEST_CASE ("Notes can be added muted and are listed as muted", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    callTool (d, "add_channel", R"({"name":"P","processorType":"builtin:testtone"})");
    callTool (d, "add_notes", R"({"channel":"P","notes":[{"start":0,"key":60,"muted":true},{"start":1,"key":62}]})");
    auto notes = host.project->getCurrentPattern().getNoteList (host.project->getChannels()[0].getId(), false, nullptr).getNotes();
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].isMuted());
    CHECK_FALSE (notes[1].isMuted());

    auto pattern = callTool (d, "get_pattern", "{}")["structuredContent"];
    auto listed = pattern["channels"][0]["notes"];
    CHECK ((bool) listed[0]["muted"]);
    CHECK_FALSE (listed[1].hasProperty ("muted"));
}

TEST_CASE ("A running server does not open a project by itself", "[mcp]")
{
    ClosedHost host;
    Server server;
    REQUIRE (server.start (47923, "t").isEmpty());

    REQUIRE (runWatcher (host));
    host.isOpen = true;
    REQUIRE (runWatcher (host));
    host.isOpen = false;
    REQUIRE (runWatcher (host));
    CHECK (host.numForcedProjects == 0);

    server.stop();
}

TEST_CASE ("Audio clips can be placed and changed", "[mcp][audioclips]")
{
    TestHost host;
    Dispatcher d;
    auto& um = host.project->getUndoManager();
    callTool (d, "set_tempo", R"({"bpm":120})");
    ExportedTone tone (host, "tone.wav", 4.0); // 8 beats at 120 BPM

    auto r = callTool (d, "place_audio_clip", R"({"file":"tone.wav","track":2,"startBeat":4})");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK ((double) r["structuredContent"]["fileLengthBeats"] == 8.0);
    REQUIRE (host.project->getClips().size() == 1);
    auto clip = host.project->getClips()[0];
    CHECK (clip.getKind() == "audio");
    CHECK (clip.getTrack() == 1);
    CHECK (clip.getStart() == 4 * kPpq);
    CHECK (clip.getLength() == 8 * kPpq);
    CHECK (clip.getStretchMode() == "none");

    // a second part of the same recording, with its absolute path: the file is not listed twice
    r = callTool (d, "place_audio_clip",
                  R"({"file":)" + quoted (tone.file.getFullPathName()) +
                      R"(,"track":3,"startBeat":0,"offsetBeats":2,"lengthBeats":1,"gainDb":-6,"fadeInBeats":0.25,"fadeOutBeats":0.5})");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK (host.project->getAudioFiles().size() == 1);
    clip = host.project->getClips()[1];
    CHECK (clip.getOffset() == 2 * kPpq);
    CHECK (clip.getLength() == kPpq);
    CHECK (clip.getGainDb() == -6.0f);
    CHECK (clip.getFadeIn() == kPpq / 4);
    CHECK (clip.getFadeOut() == kPpq / 2);

    // twice as fast: still the same part of the recording, so everything gets half as long
    r = callTool (d, "set_clip", R"({"clip":)" + quoted (clip.getId()) + R"(,"speed":2})");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK (clip.getStretchMode() == "stretch");
    CHECK (clip.getSpeed() == 2.0);
    CHECK (clip.getLength() == kPpq / 2);
    CHECK (clip.getOffset() == kPpq);
    CHECK (clip.getFadeIn() == kPpq / 8);
    um.undo(); // one step for the whole call
    CHECK (clip.getLength() == kPpq);
    CHECK (clip.getStretchMode() == "none");

    const auto listed = callTool (d, "list_playlist", "{}")["structuredContent"]["clips"];
    REQUIRE (listed.size() == 2);
    CHECK (listed[1]["file"].toString() == tone.file.getFullPathName());
    CHECK ((double) listed[1]["offset"] == 2.0);
    CHECK ((double) listed[1]["gainDb"] == -6.0);

    // the clip is heard: 120 BPM, 1 beat = 0.5 s
    r = callTool (d, "render", R"({"mode":"song","startBeat":4,"endBeat":6,"tailSeconds":0,"fileName":"part"})");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK_FALSE ((bool) r["structuredContent"]["silent"]);
    CHECK (std::abs ((double) r["structuredContent"]["durationSeconds"] - 1.0) < 0.01);
    juce::File (r["structuredContent"]["file"].toString()).deleteFile();
    r = callTool (d, "render", R"({"mode":"song","startBeat":1.5,"endBeat":3.5,"tailSeconds":0,"fileName":"gap"})");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK ((bool) r["structuredContent"]["silent"]); // between the two clips
    juce::File (r["structuredContent"]["file"].toString()).deleteFile();
}

TEST_CASE ("Wrong audio clip calls change nothing", "[mcp][audioclips]")
{
    TestHost host;
    Dispatcher d;
    ExportedTone tone (host, "tone.wav", 1.0);
    const auto text = host.getExportFolder().getChildFile ("notes.wav");
    REQUIRE (text.replaceWithText ("not a sound"));
    const juce::TemporaryFile outside (".wav");
    REQUIRE (tone.file.copyFileTo (outside.getFile()));
    REQUIRE_FALSE ((bool) callTool (d, "place_clip", R"({"track":1,"startBeat":0})")["isError"]);
    const auto patternClip = quoted (host.project->getClips()[0].getId());
    const auto before = host.project->toXmlString();

    const auto fails = [&d] (const juce::String& tool, const juce::String& args) { return (bool) callTool (d, tool, args)["isError"]; };
    CHECK (fails ("place_audio_clip", R"({"file":"missing.wav","track":1,"startBeat":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":"notes.wav","track":1,"startBeat":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":)" + quoted (outside.getFile().getFullPathName()) + R"(,"track":1,"startBeat":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":"../tone.wav","track":1,"startBeat":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":0,"startBeat":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":40,"startBeat":0,"offsetBeats":500})")); // adds no tracks either
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":1,"startBeat":0,"insert":99})"));
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":1,"startBeat":0,"speed":0})"));
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":1,"startBeat":0,"speed":2,"stretchMode":"none"})"));
    CHECK (fails ("place_audio_clip", R"({"file":"tone.wav","track":1,"startBeat":0,"pitch":3,"stretchMode":"resample"})"));
    CHECK (fails ("set_clip", R"({"clip":)" + patternClip + R"(,"insert":1})"));
    CHECK (fails ("set_clip", R"({"clip":"nope","gainDb":1})"));
    CHECK (fails ("render", R"({"mode":"song","startBeat":100})"));
    CHECK (fails ("render", R"({"mode":"pattern","startBeat":1})"));
    CHECK (host.project->toXmlString() == before);
    text.deleteFile();
}

TEST_CASE ("Playlist tracks can be named, muted and added", "[mcp]")
{
    TestHost host;
    Dispatcher d;
    const int count = (int) host.project->getTracks().size();
    REQUIRE_FALSE ((bool) callTool (d, "set_track", R"({"track":2,"name":"Vocals","muted":true})")["isError"]);
    CHECK (host.project->getTracks()[1].getName() == "Vocals");
    CHECK (host.project->getTracks()[1].isMuted());
    REQUIRE_FALSE ((bool) callTool (d, "set_track", R"({"track":2,"muted":false})")["isError"]);
    CHECK (host.project->getTracks()[1].getName() == "Vocals");
    CHECK_FALSE (host.project->getTracks()[1].isMuted());
    CHECK ((bool) callTool (d, "set_track", R"({"name":"X"})")["isError"]);
    CHECK ((bool) callTool (d, "set_track", R"({"track":0,"name":"X"})")["isError"]);

    // a clip below the last track brings its tracks along, otherwise the playlist could not show it
    const auto track = juce::String (count + 3);
    REQUIRE_FALSE ((bool) callTool (d, "place_clip", R"({"track":)" + track + R"(,"startBeat":0})")["isError"]);
    auto tracks = host.project->getTracks();
    REQUIRE ((int) tracks.size() == count + 3);
    CHECK (tracks.back().getIndex() == count + 2);
    CHECK (tracks.back().getName() == "Track " + track);
    host.project->getUndoManager().undo();
    CHECK ((int) host.project->getTracks().size() == count);
}

TEST_CASE ("Presets of the built-in instruments can be listed and loaded", "[mcp]")
{
    registerInstrumentBuiltins();
    TestHost host;
    Dispatcher d;
    auto* engine = dynamic_cast<Engine*> (host.engine.get());
    REQUIRE (engine != nullptr);
    callTool (d, "add_channel", R"({"name":"Lead","processorType":"builtin:synth"})");
    callTool (d, "add_channel", R"({"name":"Tone","processorType":"builtin:testtone"})");
    engine->rebuildNow();

    const auto list = callTool (d, "list_presets", R"({"channel":"Lead"})")["structuredContent"];
    REQUIRE (list["presets"].size() > 2);
    const auto first = list["current"].toString(), last = list["presets"][list["presets"].size() - 1]["name"].toString();
    CHECK (list["presets"][0]["name"].toString() == first);

    auto r = callTool (d, "load_preset", R"({"channel":"Lead","preset":)" + quoted (last.toLowerCase()) + "}");
    REQUIRE_FALSE ((bool) r["isError"]);
    CHECK (r["structuredContent"]["preset"].toString() == last);
    engine->rebuildNow();
    const auto current = [&d] { return callTool (d, "list_presets", R"({"channel":"Lead"})")["structuredContent"]["current"].toString(); };
    CHECK (current() == last);
    CHECK (host.project->getChannels()[0].getProcessorState().isNotEmpty());

    REQUIRE_FALSE ((bool) callTool (d, "load_preset", R"({"channel":"Lead","preset":1})")["isError"]);
    engine->rebuildNow();
    CHECK (current() == list["presets"][1]["name"].toString());
    host.project->getUndoManager().undo();
    engine->rebuildNow();
    CHECK (current() == last);

    CHECK ((bool) callTool (d, "load_preset", R"({"channel":"Lead","preset":"no such sound"})")["isError"]);
    CHECK ((bool) callTool (d, "load_preset", R"({"channel":"Lead","preset":"999"})")["isError"]);
    CHECK ((bool) callTool (d, "load_preset", R"({"channel":"Lead","preset":"4294967297"})")["isError"]); // no int overflow
    CHECK ((bool) callTool (d, "load_preset", R"({"channel":"Lead","preset":""})")["isError"]);
    CHECK ((bool) callTool (d, "list_presets", R"({"channel":"Tone"})")["isError"]);
    CHECK (current() == last);
}
