#pragma once
// MCP server (Session A): JSON-RPC protocol handling and the local Streamable HTTP endpoint.
//
// Supports both protocol eras:
//  - 2026-07-28 (stateless): every request carries `_meta` with the protocol version and client
//    capabilities, plus the MCP-Protocol-Version / Mcp-Method / Mcp-Name headers; `server/discover`.
//  - 2025-11-25, 2025-06-18, 2025-03-26 (legacy): `initialize` handshake and Mcp-Session-Id.

#include "mcp/ToolRegistry.h"

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <thread>

namespace syntra::mcp
{
inline const juce::String kModernVersion{"2026-07-28"};
inline const juce::StringArray kLegacyVersions{"2025-11-25", "2025-06-18", "2025-03-26"};

struct HttpRequest
{
    juce::String body;
    juce::String protocolVersionHeader; // MCP-Protocol-Version
    juce::String methodHeader;          // Mcp-Method
    juce::String nameHeader;            // Mcp-Name
    juce::String sessionIdHeader;       // Mcp-Session-Id (legacy)
};

struct HttpResponse
{
    int status = 200;
    juce::String body;      // empty for 202
    juce::String sessionId; // set on a legacy initialize response
    juce::String contentType = "application/json";
};

/** Handles JSON-RPC messages. Message thread only (tools touch the model). */
class Dispatcher
{
public:
    HttpResponse handle (const HttpRequest&);
    /** Legacy session termination (HTTP DELETE). */
    bool endSession (const juce::String& sessionId)
    {
        subscriptions.erase (sessionId);
        return sessions.erase (sessionId) > 0;
    }
    bool hasSession (const juce::String& sessionId) const { return sessions.count (sessionId) > 0; }
    /** Sessions that subscribed to a resource (resources/subscribe, legacy protocol). */
    juce::StringArray sessionsSubscribedTo (const juce::String& uri) const;

    static juce::String decodeHeaderValue (const juce::String&); // "=?base64?...?=" -> text

private:
    juce::var handleMethod (const juce::String& method, const juce::var& params, bool modern, int& httpStatus, juce::String& newSession,
                            juce::var& error);
    juce::var callTool (const juce::var& params, juce::var& error);
    juce::var listResources (bool modern);
    juce::var readResource (const juce::var& params, juce::var& error);

    std::set<juce::String> sessions;
    std::map<juce::String, std::set<juce::String>> subscriptions; // session -> resource URIs
    juce::String currentSession;                                  // of the request being handled (legacy)
};

/** Local HTTP server on 127.0.0.1 (cpp-httplib on its own thread). Requests are handed to the
    Dispatcher on the message thread, so a JUCE message loop must be running. */
class Server
{
public:
    Server();
    ~Server();

    /** Starts listening. Returns an error message, or an empty string on success. */
    juce::String start (int port, const juce::String& bearerToken);
    /** Sends a JSON-RPC notification to the event stream (GET /mcp) of a legacy session. Any thread. */
    void notify (const juce::String& sessionId, const juce::var& notification);
    void stop();
    bool isRunning() const noexcept { return running.load(); }
    int getPort() const noexcept { return port; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::shared_ptr<Dispatcher> dispatcher;
    std::thread thread;
    std::atomic<bool> running{false};
    int port = 0;
};

/** Registers Session A's tools (project, composition, transport, history, render). */
void registerCoreTools();
} // namespace syntra::mcp
