// syntra-mcp: connects MCP clients that only speak stdio to the running SYNTRA app (or to
// `syntra-cli serve-mcp`). Reads newline-delimited JSON-RPC from stdin, forwards each message to
// http://127.0.0.1:<port>/mcp with the bearer token from SYNTRA's settings, writes replies to stdout.
//
// Usage: syntra-mcp [--port N] [--token T] [--settings <file>]
// Example: claude mcp add syntra -- syntra-mcp

#include <httplib.h>

#include "io/AppSettings.h"

#include <iostream>
#include <string>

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

void writeLine (const std::string& s)
{
    std::cout << s << "\n";
    std::cout.flush();
}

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
                                "). Start SYNTRA and enable Preferences > AI / MCP, or run `syntra-cli serve-mcp`.");
            continue;
        }

        if (res->status == 401)
        {
            if (isRequest)
                writeError (msg["id"], -32001, "SYNTRA rejected the token. Check Preferences > AI / MCP or pass --token.");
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
        else if (isRequest && res->status >= 400)
            writeError (msg["id"], -32603, "HTTP error " + juce::String (res->status));
    }
    return 0;
}
