// cpp-httplib first: on Windows it must include winsock2.h before anything includes windows.h
#include <httplib.h>

#include "mcp/McpServer.h"

#include "engine/EngineFacade.h"
#include "engine/ProcessorRegistry.h"
#include "io/Json.h"
#include "model/Model.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <mutex>

namespace syntra::mcp
{
namespace
{
    constexpr const char* kVersionKey = "io.modelcontextprotocol/protocolVersion";
    constexpr const char* kCapabilitiesKey = "io.modelcontextprotocol/clientCapabilities";
    constexpr const char* kServerInfoKey = "io.modelcontextprotocol/serverInfo";

    const char* const kInstructions =
        "SYNTRA is a pattern-based DAW (like FL Studio). Concepts: channels (instruments) live in the channel rack; "
        "patterns hold notes per channel; the playlist arranges pattern clips on tracks (song mode); every channel "
        "feeds a mixer insert (0 = master). Units: positions and lengths are in beats (quarter notes) unless a tool "
        "says otherwise; one bar of 4/4 = 4 beats. Keys are MIDI numbers (60 = C4) or names like \"C4\", \"F#3\". "
        "Velocity and volume are 0..1. Start with get_project_summary and list_processors. Use set_steps for drum "
        "patterns and add_notes for melodies. Use render to listen: it returns peak, RMS and loudness (LUFS). Every "
        "change you make is one undo step named \"AI: <tool>\"; the user sees your edits live and can undo them.";

    juce::var obj() { return juce::var (new juce::DynamicObject()); }

    juce::var serverInfo()
    {
        auto info = obj();
        info.getDynamicObject()->setProperty ("name", "SYNTRA");
        info.getDynamicObject()->setProperty ("version", SYNTRA_VERSION);
        return info;
    }

    juce::var capabilities (bool sessions)
    {
        auto caps = obj();
        auto tools = obj();
        tools.getDynamicObject()->setProperty ("listChanged", false);
        caps.getDynamicObject()->setProperty ("tools", tools);
        auto resources = obj();
        // legacy sessions can subscribe to syntra://project and get notifications/resources/updated on GET /mcp
        resources.getDynamicObject()->setProperty ("subscribe", sessions);
        caps.getDynamicObject()->setProperty ("resources", resources);
        return caps;
    }

    juce::var makeError (int code, const juce::String& message, const juce::var& data = {})
    {
        auto e = obj();
        e.getDynamicObject()->setProperty ("code", code);
        e.getDynamicObject()->setProperty ("message", message);
        if (!data.isVoid())
            e.getDynamicObject()->setProperty ("data", data);
        return e;
    }

    juce::String envelope (const juce::var& id, const juce::var& result, const juce::var& error)
    {
        auto o = obj();
        o.getDynamicObject()->setProperty ("jsonrpc", "2.0");
        o.getDynamicObject()->setProperty ("id", id);
        if (!error.isVoid())
            o.getDynamicObject()->setProperty ("error", error);
        else
            o.getDynamicObject()->setProperty ("result", result);
        return toJson (o, false);
    }

    juce::var contentToVar (const ContentItem& item)
    {
        auto o = obj();
        if (item.kind == ContentItem::Kind::Image)
        {
            o.getDynamicObject()->setProperty ("type", "image");
            o.getDynamicObject()->setProperty ("data", juce::Base64::toBase64 (item.data.getData(), item.data.getSize()));
            o.getDynamicObject()->setProperty ("mimeType", item.mimeType);
        }
        else
        {
            o.getDynamicObject()->setProperty ("type", "text");
            o.getDynamicObject()->setProperty ("text", item.text);
        }
        return o;
    }

    juce::String summarise (const juce::var& args, const ToolResult& r)
    {
        auto s = toJson (args, false);
        if (s == "{}" || s == "null")
            s = {};
        if (s.length() > 140)
            s = s.substring (0, 137) + "...";
        if (r.isError && !r.content.empty())
            s += (s.isEmpty() ? "" : " -> ") + juce::String ("error: ") + r.content.front().text.substring (0, 120);
        return s;
    }
} // namespace

juce::String Dispatcher::decodeHeaderValue (const juce::String& v)
{
    if (v.startsWith ("=?base64?") && v.endsWith ("?="))
    {
        juce::MemoryOutputStream out;
        if (juce::Base64::convertFromBase64 (out, v.substring (9, v.length() - 2)))
            return out.toUTF8();
    }
    return v;
}

HttpResponse Dispatcher::handle (const HttpRequest& request)
{
    HttpResponse response;

    juce::var msg;
    if (juce::JSON::parse (request.body, msg).failed() || msg.isVoid())
    {
        response.status = 400;
        response.body = envelope ({}, {}, makeError (-32700, "Parse error: the body is not valid JSON"));
        return response;
    }
    if (msg.isArray() || msg.getDynamicObject() == nullptr)
    {
        response.status = 400;
        response.body =
            envelope ({}, {}, makeError (-32600, "Invalid request: expected a single JSON-RPC object (batching is not supported)"));
        return response;
    }

    const auto* object = msg.getDynamicObject();
    const auto method = msg["method"].toString();
    const bool hasId = object->hasProperty ("id");
    const auto id = msg["id"];
    const auto params = msg["params"];

    if (method.isEmpty() || !hasId)
    {
        response.status = 202; // responses or notifications from the client (e.g. notifications/initialized)
        return response;
    }

    const auto meta = params["_meta"];
    const auto modernVersion = meta.isObject() ? meta[kVersionKey].toString() : juce::String();
    const bool modern = method != "initialize" && modernVersion.isNotEmpty();

    auto fail = [&] (int status, int code, const juce::String& message, const juce::var& data = {})
    {
        response.status = status;
        response.body = envelope (id, {}, makeError (code, message, data));
        return response;
    };

    if (modern)
    {
        if (modernVersion != kModernVersion)
        {
            auto data = obj();
            data.getDynamicObject()->setProperty ("supported", juce::Array<juce::var>{kModernVersion});
            data.getDynamicObject()->setProperty ("requested", modernVersion);
            return fail (400, -32022, "Unsupported protocol version " + modernVersion, data);
        }
        if (decodeHeaderValue (request.protocolVersionHeader) != modernVersion)
            return fail (400, -32020, "MCP-Protocol-Version header missing or not matching _meta");
        if (decodeHeaderValue (request.methodHeader) != method)
            return fail (400, -32020, "Mcp-Method header missing or not matching the method");
        if (method == "tools/call" || method == "resources/read")
        {
            const auto expected = method == "tools/call" ? params["name"].toString() : params["uri"].toString();
            if (decodeHeaderValue (request.nameHeader) != expected)
                return fail (400, -32020, "Mcp-Name header missing or not matching params");
        }
        if (!meta[kCapabilitiesKey].isObject())
            return fail (400, -32602, "Missing _meta." + juce::String (kCapabilitiesKey));
    }
    else if (method != "initialize")
    {
        if (request.sessionIdHeader.isNotEmpty() && sessions.count (request.sessionIdHeader) == 0)
            return fail (404, -32001, "Unknown or expired session; please initialize again");
        const auto v = request.protocolVersionHeader;
        if (v.isNotEmpty() && !kLegacyVersions.contains (v))
            return fail (400, -32022, "Unsupported protocol version " + v);
    }

    int httpStatus = 200;
    juce::var error;
    currentSession = modern ? juce::String() : request.sessionIdHeader;
    auto result = handleMethod (method, params, modern, httpStatus, response.sessionId, error);

    if (!error.isVoid())
        return fail (modern && (int) error["code"] == -32601 ? 404 : httpStatus, (int) error["code"], error["message"].toString(),
                     error["data"]);

    if (modern && result.isObject())
    {
        result.getDynamicObject()->setProperty ("resultType", "complete");
        auto resultMeta = obj();
        resultMeta.getDynamicObject()->setProperty (kServerInfoKey, serverInfo());
        result.getDynamicObject()->setProperty ("_meta", resultMeta);
    }

    response.status = httpStatus;
    response.body = envelope (id, result, {});
    return response;
}

juce::var Dispatcher::handleMethod (const juce::String& method, const juce::var& params, bool modern, int& httpStatus,
                                    juce::String& newSession, juce::var& error)
{
    juce::ignoreUnused (httpStatus);
    auto result = obj();
    auto* r = result.getDynamicObject();

    if (method == "initialize")
    {
        const auto requested = params["protocolVersion"].toString();
        newSession = juce::Uuid().toDashedString();
        sessions.insert (newSession);
        r->setProperty ("protocolVersion", kLegacyVersions.contains (requested) ? requested : kLegacyVersions[0]);
        r->setProperty ("capabilities", capabilities (true));
        r->setProperty ("serverInfo", serverInfo());
        r->setProperty ("instructions", kInstructions);
        return result;
    }

    if (method == "server/discover")
    {
        r->setProperty ("supportedVersions", juce::Array<juce::var>{kModernVersion});
        r->setProperty ("capabilities", capabilities (false));
        r->setProperty ("instructions", kInstructions);
        r->setProperty ("ttlMs", 3600000);
        r->setProperty ("cacheScope", "public");
        return result;
    }

    if (method == "ping")
        return result;

    if (method == "tools/list")
    {
        juce::Array<juce::var> tools;
        for (auto& t : getTools())
        {
            auto o = obj();
            o.getDynamicObject()->setProperty ("name", t.name);
            o.getDynamicObject()->setProperty ("description", t.description);
            o.getDynamicObject()->setProperty ("inputSchema", t.inputSchema.isObject() ? t.inputSchema : schemaObject ({}));
            auto annotations = obj();
            annotations.getDynamicObject()->setProperty ("readOnlyHint", !t.mutating);
            annotations.getDynamicObject()->setProperty ("destructiveHint", false);
            o.getDynamicObject()->setProperty ("annotations", annotations);
            tools.add (o);
        }
        r->setProperty ("tools", tools);
        if (modern)
        {
            r->setProperty ("ttlMs", 300000);
            r->setProperty ("cacheScope", "public");
        }
        return result;
    }

    if (method == "tools/call")
        return callTool (params, error);

    if (method == "resources/list")
        return listResources (modern);

    if (method == "resources/templates/list")
    {
        auto t = obj();
        t.getDynamicObject()->setProperty ("uriTemplate", "syntra://processors/{typeId}");
        t.getDynamicObject()->setProperty ("name", "Processor parameters");
        t.getDynamicObject()->setProperty ("description", "Parameter IDs, ranges and current values of a built-in processor type");
        t.getDynamicObject()->setProperty ("mimeType", "application/json");
        r->setProperty ("resourceTemplates", juce::Array<juce::var>{t});
        return result;
    }

    if (method == "resources/subscribe" || method == "resources/unsubscribe")
    {
        if (currentSession.isEmpty())
        {
            error = makeError (-32601, "Subscriptions need a session (initialize, Mcp-Session-Id); stateless clients poll resources/read");
            return {};
        }
        const auto uri = params["uri"].toString();
        if (uri != "syntra://project")
        {
            error = makeError (-32602, "Only syntra://project can be subscribed to");
            return {};
        }
        if (method == "resources/subscribe")
            subscriptions[currentSession].insert (uri);
        else
            subscriptions[currentSession].erase (uri);
        return result;
    }

    if (method == "resources/read")
    {
        auto read = readResource (params, error);
        if (modern && read.isObject())
        {
            read.getDynamicObject()->setProperty ("ttlMs", 60000);
            read.getDynamicObject()->setProperty ("cacheScope", "private");
        }
        return read;
    }

    error = makeError (-32601, "Method not found: " + method);
    return {};
}

juce::StringArray Dispatcher::sessionsSubscribedTo (const juce::String& uri) const
{
    juce::StringArray result;
    for (auto& [session, uris] : subscriptions)
        if (uris.count (uri) > 0 && sessions.count (session) > 0)
            result.add (session);
    return result;
}

juce::var Dispatcher::callTool (const juce::var& params, juce::var& error)
{
    const auto name = params["name"].toString();
    const auto* tool = findTool (name);
    if (tool == nullptr)
    {
        error = makeError (-32602, "Unknown tool: " + name);
        return {};
    }

    auto args = params["arguments"];
    if (!args.isObject())
        args = obj();

    ToolResult r;
    auto* host = getHost();
    juce::UndoManager* um = nullptr;
    if (tool->mutating && host != nullptr)
    {
        um = &host->getProject().getUndoManager();
        um->beginNewTransaction ("AI: " + name);
    }

    try
    {
        r = host == nullptr ? ToolResult::error ("SYNTRA has no project open") : tool->run (args);
    }
    catch (const std::exception& e)
    {
        r = ToolResult::error (juce::String ("Internal error: ") + e.what());
    }

    if (r.isError && um != nullptr)
        um->undoCurrentTransactionOnly(); // leave no half-done edits behind

    addAiLogEntry ({juce::Time::getCurrentTime(), name, summarise (args, r), r.isError, tool->mutating});

    auto result = obj();
    juce::Array<juce::var> content;
    for (auto& item : r.content)
        content.add (contentToVar (item));
    result.getDynamicObject()->setProperty ("content", content);
    result.getDynamicObject()->setProperty ("isError", r.isError);
    if (!r.structured.isVoid())
        result.getDynamicObject()->setProperty ("structuredContent", r.structured);
    return result;
}

juce::var Dispatcher::listResources (bool modern)
{
    juce::Array<juce::var> list;
    auto add = [&] (const juce::String& uri, const juce::String& name, const juce::String& description, const juce::String& mime)
    {
        auto o = obj();
        o.getDynamicObject()->setProperty ("uri", uri);
        o.getDynamicObject()->setProperty ("name", name);
        o.getDynamicObject()->setProperty ("description", description);
        o.getDynamicObject()->setProperty ("mimeType", mime);
        list.add (o);
    };

    add ("syntra://project", "Current project", "The open project as SYNTRA XML (the model without UI-only data)", "application/xml");
    add ("syntra://schema", "Project schema", "How the project model is structured, with units", "text/markdown");
    for (auto& info : getBuiltins())
        add ("syntra://processors/" + info.typeId, info.displayName + " parameters", "Parameters of the built-in " + info.displayName,
             "application/json");

    auto result = obj();
    result.getDynamicObject()->setProperty ("resources", list);
    if (modern)
    {
        result.getDynamicObject()->setProperty ("ttlMs", 300000);
        result.getDynamicObject()->setProperty ("cacheScope", "public");
    }
    return result;
}

namespace
{
    const char* const kSchemaDoc = R"(# SYNTRA project model

Time: ticks, 960 per quarter note (beat). MCP tools use beats unless they say otherwise.

- PROJECT: name, bpm, timeSigNum/timeSigDen, swing (0..1), masterVolume (fader 0..1, 0.8 = 0 dB), currentPattern
- CHANNELS/CHANNEL: id, name, colour, processorType ("builtin:<typeId>" or "plugin:..."), mixerInsert (0 = master),
  volume (fader 0..1, 0.8 = 0 dB), pan (-1..1), pitch (semitones), mute, solo, processorState (base64)
- PATTERNS/PATTERN: id, name, lengthTicks; NOTELIST per channel (channelId, keySig, clef) with NOTE children:
  start, length (ticks), key (MIDI, 60 = C4), velocity (0..1), pan, finePitch (cents), release, slide, muted
- PLAYLIST: TRACK (index, name, mute) and CLIP (kind pattern|audio|automation, refId, track, start, length, offset, muted)
- AUTOMATIONS/AUTOMATION: target, POINT (tick, value 0..1, tension, shape)
- MIXER/INSERT: index (0 = master), volume, pan, mute, solo; SLOT (index 0..9, processorType, bypass, mix); ROUTE (targetInsert, level)
)";
} // namespace

juce::var Dispatcher::readResource (const juce::var& params, juce::var& error)
{
    const auto uri = params["uri"].toString();
    juce::String text, mime;

    if (uri == "syntra://project")
    {
        if (auto* host = getHost())
        {
            // UI-only data (window layout, cover image as base64...) is left out; the saved file keeps it
            auto copy = host->getProject().getStateCopy();
            copy.removeChild (copy.getChildWithName (ids::UI_STATE), nullptr);
            if (auto xml = copy.createXml())
                text = xml->toString();
        }
        mime = "application/xml";
    }
    else if (uri == "syntra://schema")
    {
        text = kSchemaDoc;
        mime = "text/markdown";
    }
    else if (uri.startsWith ("syntra://processors/"))
    {
        const auto typeId = uri.fromFirstOccurrenceOf ("syntra://processors/", false, false);
        if (auto proc = createBuiltin (typeId))
        {
            juce::Array<juce::var> paramsList;
            for (auto* p : proc->getParameters())
            {
                auto o = obj();
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (p))
                    o.getDynamicObject()->setProperty ("id", hosted->getParameterID());
                o.getDynamicObject()->setProperty ("name", p->getName (64));
                o.getDynamicObject()->setProperty ("label", p->getLabel());
                o.getDynamicObject()->setProperty ("default", p->getDefaultValue());
                o.getDynamicObject()->setProperty ("defaultText", p->getText (p->getDefaultValue(), 32));
                o.getDynamicObject()->setProperty ("steps", p->getNumSteps());
                paramsList.add (o);
            }
            auto o = obj();
            o.getDynamicObject()->setProperty ("typeId", typeId);
            o.getDynamicObject()->setProperty ("processorType", makeBuiltinProcessorType (typeId));
            o.getDynamicObject()->setProperty ("parameters", paramsList);
            o.getDynamicObject()->setProperty ("note", "Parameter values are normalized 0..1 in automation and set_param.");
            text = toJson (o);
            mime = "application/json";
        }
    }

    if (text.isEmpty())
    {
        error = makeError (-32602, "Resource not found: " + uri);
        return {};
    }

    auto content = obj();
    content.getDynamicObject()->setProperty ("uri", uri);
    content.getDynamicObject()->setProperty ("mimeType", mime);
    content.getDynamicObject()->setProperty ("text", text);
    auto result = obj();
    result.getDynamicObject()->setProperty ("contents", juce::Array<juce::var>{content});
    return result;
}

// ---- HTTP server ---------------------------------------------------------------------------------
struct Server::Impl
{
    httplib::Server http;
    std::atomic<bool> shuttingDown{false};

    // event streams (GET /mcp) per legacy session
    struct Stream
    {
        std::deque<std::string> events;
        bool closed = false;
    };
    std::mutex streamLock;
    std::condition_variable streamWake;
    std::multimap<juce::String, std::shared_ptr<Stream>> streams;

    void push (const juce::String& session, const std::string& event)
    {
        {
            const std::lock_guard<std::mutex> lock (streamLock);
            auto range = streams.equal_range (session);
            for (auto it = range.first; it != range.second; ++it)
                if (it->second->events.size() < 256) // a client that stopped reading
                    it->second->events.push_back (event);
        }
        streamWake.notify_all();
    }

    void closeAll()
    {
        {
            const std::lock_guard<std::mutex> lock (streamLock);
            for (auto& [session, stream] : streams)
                stream->closed = true;
        }
        streamWake.notify_all();
    }

    /** Watches the host's project and tells subscribed sessions when it changed (message thread). */
    struct ProjectWatcher final : juce::Timer, juce::ValueTree::Listener
    {
        ProjectWatcher (Impl& i, std::shared_ptr<Dispatcher> d) : impl (i), dispatcher (std::move (d)) { startTimer (100); }
        ~ProjectWatcher() override { watched.removeListener (this); }

        void timerCallback() override
        {
            auto* host = getHost();
            if (host == nullptr)
                return;
            Project* project = host->findOpenProject();
            if (project == nullptr)
            {
                watched.removeListener (this);
                watched = {};
                return;
            }

            const juce::ValueTree state = project->getState();
            if (state != watched)
            {
                watched.removeListener (this);
                watched = state;
                watched.addListener (this);
                dirty = dirty || lastSent > 0; // another project (opened, new tab): counts as a change
            }
            const auto now = juce::Time::getMillisecondCounter();
            if (!dirty || now - lastSent < 500) // at most twice a second
                return;
            dirty = false;
            lastSent = now;
            auto params = new juce::DynamicObject();
            params->setProperty ("uri", "syntra://project");
            auto note = new juce::DynamicObject();
            note->setProperty ("jsonrpc", "2.0");
            note->setProperty ("method", "notifications/resources/updated");
            note->setProperty ("params", juce::var (params));
            const auto text = juce::JSON::toString (juce::var (note), true); // one line: SSE data
            for (auto& session : dispatcher->sessionsSubscribedTo ("syntra://project"))
                impl.push (session, "event: message\ndata: " + text.toStdString() + "\n\n");
        }
        void changed (const juce::ValueTree& t)
        {
            for (auto p = t; p.isValid(); p = p.getParent())
                if (p.hasType (ids::UI_STATE))
                    return; // window layout, zoom ...: not part of the project's content
            dirty = true;
            if (lastSent == 0)
                lastSent = 1;
        }
        void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier&) override { changed (t); }
        void valueTreeChildAdded (juce::ValueTree& t, juce::ValueTree&) override { changed (t); }
        void valueTreeChildRemoved (juce::ValueTree& t, juce::ValueTree&, int) override { changed (t); }
        void valueTreeChildOrderChanged (juce::ValueTree& t, int, int) override { changed (t); }

        Impl& impl;
        std::shared_ptr<Dispatcher> dispatcher;
        juce::ValueTree watched;
        bool dirty = false;
        juce::uint32 lastSent = 0;
    };
    std::unique_ptr<ProjectWatcher> watcher;
};

void Server::notify (const juce::String& sessionId, const juce::var& notification)
{
    impl->push (sessionId, "event: message\ndata: " + juce::JSON::toString (notification, true).toStdString() + "\n\n");
}

Server::Server() : impl (std::make_unique<Impl>()), dispatcher (std::make_shared<Dispatcher>()) {}

Server::~Server() { stop(); }

namespace
{
    bool isLocalOrigin (const std::string& origin)
    {
        const juce::String o (origin);
        for (auto prefix :
             {"http://localhost", "https://localhost", "http://127.0.0.1", "https://127.0.0.1", "http://[::1]", "https://[::1]"})
            if (o == prefix || o.startsWith (juce::String (prefix) + ":") || o.startsWith (juce::String (prefix) + "/"))
                return true;
        return false;
    }

    bool constantTimeEquals (const std::string& a, const std::string& b)
    {
        if (a.size() != b.size())
            return false;
        unsigned char diff = 0;
        for (size_t i = 0; i < a.size(); ++i)
            diff |= (unsigned char) (a[i] ^ b[i]);
        return diff == 0;
    }

    void setJsonError (httplib::Response& res, int status, const juce::String& message)
    {
        res.status = status;
        res.set_content (envelope ({}, {}, makeError (-32600, message)).toStdString(), "application/json");
    }
} // namespace

juce::String Server::start (int portToUse, const juce::String& bearerToken)
{
    stop();
    impl = std::make_unique<Impl>();
    port = portToUse;

    auto d = dispatcher;
    auto* implPtr = impl.get();
    const std::string expectedAuth = "Bearer " + bearerToken.toStdString();

    auto checkRequest = [expectedAuth] (const httplib::Request& req, httplib::Response& res)
    {
        const auto origin = req.get_header_value ("Origin");
        if (!origin.empty() && !isLocalOrigin (origin))
        {
            setJsonError (res, 403, "Forbidden origin");
            return false;
        }
        if (!constantTimeEquals (req.get_header_value ("Authorization"), expectedAuth))
        {
            res.set_header ("WWW-Authenticate", "Bearer");
            setJsonError (res, 401, "Missing or wrong bearer token (see SYNTRA Settings > General > MCP)");
            return false;
        }
        return true;
    };

    // Runs `fn` on the message thread and waits, without blocking shutdown.
    auto onMessageThread = [implPtr] (std::function<HttpResponse()> fn, HttpResponse& out)
    {
        auto promise = std::make_shared<std::promise<HttpResponse>>();
        auto future = promise->get_future();
        juce::MessageManager::callAsync ([fn = std::move (fn), promise] { promise->set_value (fn()); });
        for (int waited = 0; waited < 300000; waited += 50) // up to 5 min (plugin scans, long renders)
        {
            if (implPtr->shuttingDown.load())
                return false;
            if (future.wait_for (std::chrono::milliseconds (50)) == std::future_status::ready)
            {
                out = future.get();
                return true;
            }
        }
        return false;
    };

    impl->http.set_payload_max_length (16 * 1024 * 1024);

    impl->http.Post ("/mcp",
                     [d, checkRequest, onMessageThread] (const httplib::Request& req, httplib::Response& res)
                     {
                         if (!checkRequest (req, res))
                             return;

                         HttpRequest r;
                         r.body = juce::String::fromUTF8 (req.body.data(), (int) req.body.size());
                         r.protocolVersionHeader = req.get_header_value ("MCP-Protocol-Version");
                         r.methodHeader = req.get_header_value ("Mcp-Method");
                         r.nameHeader = req.get_header_value ("Mcp-Name");
                         r.sessionIdHeader = req.get_header_value ("Mcp-Session-Id");

                         HttpResponse out;
                         if (!onMessageThread ([d, r] { return d->handle (r); }, out))
                         {
                             setJsonError (res, 503, "SYNTRA is busy or shutting down; try again");
                             return;
                         }

                         res.status = out.status;
                         if (out.sessionId.isNotEmpty())
                             res.set_header ("Mcp-Session-Id", out.sessionId.toStdString());
                         if (out.body.isNotEmpty())
                             res.set_content (out.body.toStdString(), out.contentType.toStdString());
                     });

    // Event stream for a legacy session: server-to-client notifications (resources/updated). Stateless clients
    // (2026-07-28) have no session and get 405, as before.
    impl->http.Get ("/mcp",
                    [d, checkRequest, onMessageThread, implPtr] (const httplib::Request& req, httplib::Response& res)
                    {
                        if (!checkRequest (req, res))
                            return;
                        const juce::String session (req.get_header_value ("Mcp-Session-Id"));
                        HttpResponse known;
                        if (session.isEmpty() ||
                            !onMessageThread (
                                [d, session]
                                {
                                    HttpResponse r;
                                    r.status = d->hasSession (session) ? 200 : 404;
                                    return r;
                                },
                                known) ||
                            known.status != 200)
                        {
                            res.status = session.isEmpty() ? 405 : 404;
                            res.set_header ("Allow", "POST, DELETE");
                            return;
                        }

                        auto stream = std::make_shared<Impl::Stream>();
                        {
                            const std::lock_guard<std::mutex> lock (implPtr->streamLock);
                            implPtr->streams.insert ({session, stream});
                        }
                        res.set_header ("Cache-Control", "no-cache");
                        res.set_chunked_content_provider (
                            "text/event-stream",
                            [implPtr, stream] (size_t, httplib::DataSink& sink)
                            {
                                std::deque<std::string> ready;
                                {
                                    std::unique_lock<std::mutex> lock (implPtr->streamLock);
                                    implPtr->streamWake.wait_for (lock, std::chrono::seconds (15),
                                                                  [&] { return !stream->events.empty() || stream->closed; });
                                    if (stream->closed || implPtr->shuttingDown.load())
                                        return false;
                                    ready.swap (stream->events);
                                }
                                if (ready.empty())
                                    ready.push_back (": keep-alive\n\n");
                                for (auto& event : ready)
                                    if (!sink.write (event.data(), event.size()))
                                        return false;
                                return true;
                            },
                            [implPtr, session, stream] (bool)
                            {
                                const std::lock_guard<std::mutex> lock (implPtr->streamLock);
                                for (auto it = implPtr->streams.begin(); it != implPtr->streams.end(); ++it)
                                    if (it->second == stream)
                                    {
                                        implPtr->streams.erase (it);
                                        break;
                                    }
                            });
                    });

    impl->http.Delete ("/mcp",
                       [d, checkRequest, onMessageThread] (const httplib::Request& req, httplib::Response& res)
                       {
                           if (!checkRequest (req, res))
                               return;
                           const juce::String session (req.get_header_value ("Mcp-Session-Id"));
                           if (session.isEmpty())
                           {
                               res.status = 405;
                               res.set_header ("Allow", "POST");
                               return;
                           }
                           HttpResponse out;
                           onMessageThread (
                               [d, session]
                               {
                                   HttpResponse r;
                                   r.status = d->endSession (session) ? 200 : 404;
                                   return r;
                               },
                               out);
                           res.status = out.status;
                       });

    if (!impl->http.bind_to_port ("127.0.0.1", port))
        return "Could not listen on 127.0.0.1:" + juce::String (port) + " (is the port in use?)";

    if (juce::MessageManager::existsAndIsCurrentThread())
        impl->watcher = std::make_unique<Impl::ProjectWatcher> (*impl, dispatcher);
    running = true;
    thread = std::thread (
        [this]
        {
            impl->http.listen_after_bind();
            running = false;
        });
    return {};
}

void Server::stop()
{
    if (impl != nullptr)
    {
        impl->shuttingDown = true;
        impl->closeAll();
        impl->http.stop();
        if (juce::MessageManager::existsAndIsCurrentThread())
            impl->watcher.reset();
    }
    if (thread.joinable())
        thread.join();
    running = false;
}
} // namespace syntra::mcp
