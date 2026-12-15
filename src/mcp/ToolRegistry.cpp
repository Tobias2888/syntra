#include "mcp/ToolRegistry.h"

#include "io/Json.h"

#include <filesystem>

namespace syntra::mcp
{
namespace
{
    std::vector<Tool>& tools()
    {
        static std::vector<Tool> t;
        return t;
    }

    UiBridge*& bridge()
    {
        static UiBridge* b = nullptr;
        return b;
    }

    juce::var typed (const juce::String& type, const juce::String& description)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", type);
        if (description.isNotEmpty())
            o->setProperty ("description", description);
        return juce::var (o);
    }
} // namespace

ToolResult ToolResult::text (const juce::String& s)
{
    ToolResult r;
    r.content.push_back ({ContentItem::Kind::Text, s, {}, {}});
    return r;
}

ToolResult ToolResult::json (const juce::var& object)
{
    auto r = text (toJson (object));
    r.structured = object;
    return r;
}

ToolResult ToolResult::error (const juce::String& message)
{
    auto r = text (message);
    r.isError = true;
    return r;
}

ToolResult ToolResult::image (const juce::Image& img, const juce::String& caption)
{
    ToolResult r;
    ContentItem item;
    item.kind = ContentItem::Kind::Image;
    item.mimeType = "image/png";
    juce::MemoryOutputStream out (item.data, false);
    juce::PNGImageFormat().writeImageToStream (img, out);
    out.flush();
    r.content.push_back (std::move (item));
    if (caption.isNotEmpty())
        r.content.push_back ({ContentItem::Kind::Text, caption, {}, {}});
    return r;
}

void registerTool (Tool t)
{
    jassert (t.name.isNotEmpty() && t.run != nullptr);
    for (auto& existing : tools())
    {
        if (existing.name == t.name)
        {
            existing = std::move (t);
            return;
        }
    }
    tools().push_back (std::move (t));
}

const std::vector<Tool>& getTools() { return tools(); }

const Tool* findTool (const juce::String& name)
{
    for (auto& t : tools())
        if (t.name == name)
            return &t;
    return nullptr;
}

void setUiBridge (UiBridge* b) { bridge() = b; }
UiBridge* getUiBridge() { return bridge(); }

namespace
{
    Host*& host()
    {
        static Host* h = nullptr;
        return h;
    }

    struct AiLogState
    {
        std::deque<AiLogEntry> entries;
        juce::ChangeBroadcaster broadcaster;
        juce::uint32 lastActivityMs = 0;
    };

    AiLogState& aiLog()
    {
        static AiLogState s;
        return s;
    }
} // namespace

void setHost (Host* h) { host() = h; }
Host* getHost() { return host(); }

namespace
{
    /** Absolute, with "." and ".." removed and existing symlinks resolved. */
    std::filesystem::path normalised (const juce::File& f)
    {
        std::error_code ec;
        auto p = std::filesystem::weakly_canonical (std::filesystem::path (f.getFullPathName().toStdString()), ec);
        if (ec)
            p = std::filesystem::path (f.getFullPathName().toStdString()).lexically_normal();
        return p;
    }

    bool isInside (const std::filesystem::path& child, const std::filesystem::path& folder)
    {
        auto c = child.begin();
        for (auto f = folder.begin(); f != folder.end(); ++f, ++c)
        {
            if (f->empty() && std::next (f) == folder.end())
                break; // trailing separator
            if (c == child.end() || *c != *f)
                return false;
        }
        return true;
    }
} // namespace

bool isPathAllowed (const juce::File& file)
{
    auto* h = getHost();
    if (h == nullptr || file == juce::File())
        return false;

    auto folders = h->getAllowedFolders();
    folders.add (h->getExportFolder());
    if (h->getProjectFile() != juce::File())
        folders.add (h->getProjectFile().getParentDirectory());

    const auto target = normalised (file);
    for (auto& folder : folders)
        if (folder != juce::File() && isInside (target, normalised (folder)))
            return true;
    return false;
}

const std::deque<AiLogEntry>& getAiLog() { return aiLog().entries; }

void addAiLogEntry (AiLogEntry entry)
{
    auto& log = aiLog();
    log.entries.push_back (std::move (entry));
    while (log.entries.size() > 200)
        log.entries.pop_front();
    log.lastActivityMs = juce::Time::getMillisecondCounter();
    log.broadcaster.sendChangeMessage();
}

juce::ChangeBroadcaster& getAiLogBroadcaster() { return aiLog().broadcaster; }

bool isAiActive()
{
    const auto last = aiLog().lastActivityMs;
    return last != 0 && juce::Time::getMillisecondCounter() - last < 3000;
}

juce::var schemaObject (std::initializer_list<std::pair<juce::String, juce::var>> properties, juce::StringArray required)
{
    auto* props = new juce::DynamicObject();
    for (auto& [name, schema] : properties)
        props->setProperty (name, schema);

    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "object");
    o->setProperty ("properties", juce::var (props));
    if (!required.isEmpty())
    {
        juce::Array<juce::var> req;
        for (auto& r : required)
            req.add (r);
        o->setProperty ("required", req);
    }
    return juce::var (o);
}

juce::var schemaString (const juce::String& d) { return typed ("string", d); }
juce::var schemaNumber (const juce::String& d) { return typed ("number", d); }
juce::var schemaInteger (const juce::String& d) { return typed ("integer", d); }
juce::var schemaBoolean (const juce::String& d) { return typed ("boolean", d); }

juce::var schemaArray (const juce::var& itemSchema, const juce::String& d)
{
    auto v = typed ("array", d);
    v.getDynamicObject()->setProperty ("items", itemSchema);
    return v;
}
} // namespace syntra::mcp
