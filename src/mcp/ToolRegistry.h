#pragma once
// CONTRACT FILE: MCP tool registry (docs/PLAN.md §5.4).
// Session A registers core tools; Session B registers UI tools and installs the UiBridge.
// Tools run on the message thread. Mutating tools are wrapped in one undo transaction
// named "AI: <tool name>" by the server, so a tool must not call beginNewTransaction itself.

#include <juce_gui_basics/juce_gui_basics.h>

#include <deque>
#include <functional>
#include <vector>

namespace syntra
{
class Project;
class EngineFacade;
} // namespace syntra

namespace syntra::mcp
{
struct ContentItem
{
    enum class Kind
    {
        Text,
        Image
    };

    Kind kind = Kind::Text;
    juce::String text;      // Kind::Text
    juce::MemoryBlock data; // Kind::Image (encoded bytes)
    juce::String mimeType;  // Kind::Image, e.g. "image/png"
};

struct ToolResult
{
    std::vector<ContentItem> content;
    juce::var structured; // optional JSON object (MCP structuredContent)
    bool isError = false;

    static ToolResult text (const juce::String&);
    static ToolResult json (const juce::var& object); // text content with the JSON + structuredContent
    static ToolResult error (const juce::String& message);
    static ToolResult image (const juce::Image&, const juce::String& caption = {});
};

struct Tool
{
    juce::String name;        // snake_case, unique
    juce::String description; // what it does, units, examples; written for an AI reader
    juce::var inputSchema;    // JSON schema object
    std::function<ToolResult (const juce::var& args)> run;
    bool mutating = false; // true: changes the project (undo transaction + AI log entry)
};

/** Message thread. Registering an existing name replaces it. */
void registerTool (Tool);
const std::vector<Tool>& getTools();
const Tool* findTool (const juce::String& name);

/** Implemented by Session B (app/ui) for UI tools. */
struct UiBridge
{
    virtual ~UiBridge() = default;
    /** Renders a panel ("channel_rack", "piano_roll", "playlist", "mixer", "browser", "main") to an image. */
    virtual juce::Image screenshot (const juce::String& panel) = 0;
    virtual void showPanel (const juce::String& panel) = 0;
    virtual void selectPattern (const juce::String& patternId) = 0;
};

void setUiBridge (UiBridge*); // nullptr to remove
UiBridge* getUiBridge();

/** What the MCP tools need from the application. The GUI app (Session B) and the headless
    `syntra-cli serve-mcp` (Session A) implement it. All calls happen on the message thread. */
struct Host
{
    virtual ~Host() = default;
    virtual Project& getProject() = 0;
    virtual Project* findOpenProject() { return &getProject(); }
    virtual EngineFacade& getEngine() = 0;
    /** The file the project was loaded from / last saved to; empty if never saved. */
    virtual juce::File getProjectFile() const = 0;
    virtual void setProjectFile (const juce::File&) = 0;
    /** Replaces the open project (new/open). The host recreates engine and UI as needed.
        Returns an error message, or an empty string on success. */
    virtual juce::String replaceProject (std::unique_ptr<Project>, const juce::File& file) = 0;
    /** Folder for rendered audio (created on demand). */
    virtual juce::File getExportFolder() const = 0;
    /** Folders the AI may read from / write to (projects, samples). The export folder and the
        current project's folder are always allowed in addition. */
    virtual juce::Array<juce::File> getAllowedFolders() const = 0;
};

void setHost (Host*); // nullptr to remove
Host* getHost();

/** True if `file` is inside one of the allowed folders, the export folder or the project folder. */
bool isPathAllowed (const juce::File& file);

/** Log of tool calls, newest last (max 200), for the AI activity panel (Session B). Message thread. */
struct AiLogEntry
{
    juce::Time time;
    juce::String tool;
    juce::String summary; // short human-readable description of the arguments/result
    bool isError = false;
    bool mutating = false;
};

const std::deque<AiLogEntry>& getAiLog();
void addAiLogEntry (AiLogEntry);
/** Sends a change message whenever an entry is added. */
juce::ChangeBroadcaster& getAiLogBroadcaster();
/** True while an AI client has called a tool within the last few seconds ("AI is editing"). */
bool isAiActive();

/** Helper for building JSON schemas tersely: schemaObject ({ {"name", schemaString ("...")} }, {"name"}). */
juce::var schemaObject (std::initializer_list<std::pair<juce::String, juce::var>> properties, juce::StringArray required = {});
juce::var schemaString (const juce::String& description);
juce::var schemaNumber (const juce::String& description);
juce::var schemaInteger (const juce::String& description);
juce::var schemaBoolean (const juce::String& description);
juce::var schemaArray (const juce::var& itemSchema, const juce::String& description);
} // namespace syntra::mcp
