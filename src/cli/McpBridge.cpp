// syntra-mcp: connects MCP clients that only speak stdio to the running SYNTRA app (or to
// `syntra-cli serve-mcp`). Reads newline-delimited JSON-RPC from stdin, forwards each message to
// http://127.0.0.1:<port>/mcp with the bearer token from SYNTRA's settings, writes replies to stdout.
//
// Usage: syntra-mcp [--port N] [--token T] [--settings <file>]
// Example: claude mcp add syntra -- syntra-mcp

#include <httplib.h>

#include "io/AppSettings.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace
{
juce::String optionValue (const juce::StringArray& args, const juce::String& name)
{
    const int i = args.indexOf (name);
    return i >= 0 && i + 1 < args.size() ? args[i + 1] : juce::String();
}

/** Header values must be ASCII; otherwise MCP 2026-07-28 wants "=?base64?...?=". */
std::string headerValue (const juce::String& v)
{
    for (auto c : v)
        if (c < 32 || c > 126)
        {
            const auto utf8 = v.toStdString();
            return "=?base64?" + juce::Base64::toBase64 (utf8.data(), utf8.size()).toStdString() + "?=";
        }
    return v.toStdString();
}

std::mutex outputLock; // replies (main thread) and notifications (event thread) never interleave

void writeLine (const std::string& s)
{
    const std::lock_guard<std::mutex> lock (outputLock);
    std::cout << s << "\n";
    std::cout.flush();
}

/** Reads the session's event stream (GET /mcp) and passes notifications on to stdout. Reconnects while the session is
    the current one; ends when the session changes or the bridge exits. */
class EventStream
{
public:
    EventStream (int p, juce::String t) : port (p), token (std::move (t)) {}
    ~EventStream() { stop(); }

    void follow (const juce::String& sessionId)
    {
        if (sessionId == current)
            return;
        stop();
        current = sessionId;
        if (sessionId.isEmpty())
            return;
        running = true;
        thread = std::thread ([this, sessionId] { run (sessionId); });
    }

    void stop()
    {
        running = false;
        {
            const std::lock_guard<std::mutex> lock (clientLock);
            if (client != nullptr)
                client->stop();
        }
        if (thread.joinable())
            thread.join();
        current = {};
    }

private:
    void run (const juce::String sessionId)
    {
        while (running.load())
        {
            {
                const std::lock_guard<std::mutex> lock (clientLock);
                client = std::make_unique<httplib::Client> ("127.0.0.1", port);
                client->set_read_timeout (60, 0); // the server sends a keep-alive every 15 s
            }
            httplib::Headers headers{{"Authorization", "Bearer " + token.toStdString()},
                                     {"Accept", "text/event-stream"},
                                     {"Mcp-Session-Id", sessionId.toStdString()}};
            std::string pending;
            auto res = client->Get ("/mcp", headers,
                                    [&] (const char* data, size_t length)
                                    {
                                        pending.append (data, length);
                                        for (size_t end; (end = pending.find ("\n\n")) != std::string::npos;)
                                        {
                                            const auto event = pending.substr (0, end);
                                            pending.erase (0, end + 2);
                                            for (const auto& l :
                                                 juce::StringArray::fromLines (juce::String::fromUTF8 (event.data(), (int) event.size())))
                                                if (l.startsWith ("data:"))
                                                    writeLine (l.substring (5).trim().toStdString());
                                        }
                                        return running.load();
                                    });
            if (res && (res->status == 404 || res->status == 405))
                return; // session gone or no event streams: nothing to follow
            for (int i = 0; i < 20 && running.load(); ++i)
                std::this_thread::sleep_for (std::chrono::milliseconds (100));
        }
    }

    int port;
    juce::String token, current;
    std::atomic<bool> running{false};
    std::mutex clientLock;
    std::unique_ptr<httplib::Client> client;
    std::thread thread;
};

void writeError (const juce::var& id, int code, const juce::String& message)
{
    auto* e = new juce::DynamicObject();
    e->setProperty ("code", code);
    e->setProperty ("message", message);
    auto* o = new juce::DynamicObject();
    o->setProperty ("jsonrpc", "2.0");
    o->setProperty ("id", id);
    o->setProperty ("error", juce::var (e));
    writeLine (juce::JSON::toString (juce::var (o), true).toStdString());
}
} // namespace

int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    if (args.contains ("--help") || args.contains ("-h"))
    {
        std::cerr << "syntra-mcp: stdio bridge to SYNTRA's MCP server.\n"
                     "Usage: syntra-mcp [--port N] [--token T] [--settings <file>]\n";
        return 0;
    }

    std::unique_ptr<syntra::AppSettings> settings;
    const auto settingsPath = optionValue (args, "--settings");
    if (settingsPath.isNotEmpty())
        settings = std::make_unique<syntra::AppSettings> (juce::File (settingsPath));
    else
        settings = std::make_unique<syntra::AppSettings>();

    const int port = optionValue (args, "--port").isNotEmpty() ? optionValue (args, "--port").getIntValue() : settings->getMcpPort();
    const auto token = optionValue (args, "--token").isNotEmpty() ? optionValue (args, "--token") : settings->getMcpToken();
    settings->save();

    httplib::Client client ("127.0.0.1", port);
    client.set_connection_timeout (3, 0);
    client.set_read_timeout (310, 0); // renders and plugin scans can take a while
    client.set_write_timeout (30, 0);

    juce::String sessionId, legacyVersion;
    EventStream events (port, token);
    std::string line;
    while (std::getline (std::cin, line))
    {
        if (juce::String (line).trim().isEmpty())
            continue;

        juce::var msg;
        if (juce::JSON::parse (juce::String::fromUTF8 (line.data(), (int) line.size()), msg).failed() || msg.isArray() ||
            msg.getDynamicObject() == nullptr)
        {
            writeError ({}, -32700, "Parse error");
            continue;
        }

        const auto method = msg["method"].toString();
        const bool isRequest = msg.getDynamicObject()->hasProperty ("id") && method.isNotEmpty();
        const auto params = msg["params"];
        const auto modernVersion = params["_meta"]["io.modelcontextprotocol/protocolVersion"].toString();

        httplib::Headers headers{{"Authorization", "Bearer " + token.toStdString()}, {"Accept", "application/json, text/event-stream"}};
        if (method.isNotEmpty())
            headers.insert ({"Mcp-Method", headerValue (method)});
        if (modernVersion.isNotEmpty())
        {
            headers.insert ({"MCP-Protocol-Version", headerValue (modernVersion)});
            if (method == "tools/call")
                headers.insert ({"Mcp-Name", headerValue (params["name"].toString())});
            else if (method == "resources/read")
                headers.insert ({"Mcp-Name", headerValue (params["uri"].toString())});
        }
        else
        {
            if (legacyVersion.isNotEmpty())
                headers.insert ({"MCP-Protocol-Version", legacyVersion.toStdString()});
            if (sessionId.isNotEmpty())
                headers.insert ({"Mcp-Session-Id", sessionId.toStdString()});
        }

        auto res = client.Post ("/mcp", headers, line, "application/json");
        if (!res)
        {
            if (isRequest)
                writeError (msg["id"], -32000,
                            "SYNTRA is not running or its MCP server is off (port " + juce::String (port) +
                                "). Start SYNTRA and turn on Settings > General > MCP, or run `syntra-cli serve-mcp`.");
            continue;
        }

        if (res->status == 401)
        {
            if (isRequest)
                writeError (msg["id"], -32001, "SYNTRA rejected the token. Check Settings > General > MCP or pass --token.");
            continue;
        }

        if (res->has_header ("Mcp-Session-Id"))
            sessionId = res->get_header_value ("Mcp-Session-Id");
        if (res->status == 404 && sessionId.isNotEmpty() && modernVersion.isEmpty())
            sessionId = {}; // server restarted; client will re-initialize after the error below

        if (method == "initialize" && res->status == 200)
        {
            juce::var reply;
            if (juce::JSON::parse (juce::String::fromUTF8 (res->body.data(), (int) res->body.size()), reply).wasOk())
                legacyVersion = reply["result"]["protocolVersion"].toString();
        }

        if (!res->body.empty())
            writeLine (res->body);
        if (method == "notifications/initialized" || (sessionId.isEmpty() && modernVersion.isEmpty()))
            events.follow (sessionId); // legacy session ready: start following its notifications
        else if (isRequest && res->status >= 400)
            writeError (msg["id"], -32603, "HTTP error " + juce::String (res->status));
    }
    return 0;
}
