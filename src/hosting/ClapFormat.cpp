#include "hosting/ClapFormat.h"

#include <clap/clap.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <map>
#include <set>

#if JUCE_MAC
    #include <objc/message.h>
    #include <objc/runtime.h>
#endif
#if JUCE_LINUX || JUCE_BSD
    #include <poll.h>
#endif

namespace syntra
{
namespace
{
    thread_local bool inAudioThread = false;

    // ---- module (shared library) handling: one load + entry->init per file, reference counted ----------------
    struct ClapModule
    {
        juce::DynamicLibrary library;
        const clap_plugin_entry_t* entry = nullptr;
        int refs = 0;
    };

    std::map<juce::String, std::unique_ptr<ClapModule>>& modules()
    {
        static std::map<juce::String, std::unique_ptr<ClapModule>> m;
        return m;
    }

    juce::String binaryPath (const juce::String& path)
    {
#if JUCE_MAC
        const juce::File bundle (path);
        if (bundle.isDirectory())
            return bundle.getChildFile ("Contents/MacOS").getChildFile (bundle.getFileNameWithoutExtension()).getFullPathName();
#endif
        return path;
    }

    ClapModule* acquireModule (const juce::String& path)
    {
        auto& slot = modules()[path];
        if (slot == nullptr)
        {
            auto m = std::make_unique<ClapModule>();
            if (!m->library.open (binaryPath (path)))
            {
                modules().erase (path);
                return nullptr;
            }
            m->entry = static_cast<const clap_plugin_entry_t*> (m->library.getFunction ("clap_entry"));
            if (m->entry == nullptr || !clap_version_is_compatible (m->entry->clap_version) || !m->entry->init (path.toRawUTF8()))
            {
                modules().erase (path);
                return nullptr;
            }
            slot = std::move (m);
        }
        ++slot->refs;
        return slot.get();
    }

    void releaseModule (const juce::String& path)
    {
        auto it = modules().find (path);
        if (it == modules().end() || --it->second->refs > 0)
            return;
        it->second->entry->deinit();
        modules().erase (it);
    }

    const clap_plugin_factory_t* factoryOf (ClapModule* m)
    {
        return m != nullptr ? static_cast<const clap_plugin_factory_t*> (m->entry->get_factory (CLAP_PLUGIN_FACTORY_ID)) : nullptr;
    }

    bool hasFeature (const clap_plugin_descriptor_t* d, const char* feature)
    {
        if (d->features != nullptr)
            for (auto* f = d->features; *f != nullptr; ++f)
                if (std::strcmp (*f, feature) == 0)
                    return true;
        return false;
    }

    juce::PluginDescription describe (const clap_plugin_descriptor_t* d, const juce::String& path, int numIns, int numOuts)
    {
        juce::PluginDescription p;
        p.name = juce::String::fromUTF8 (d->name);
        p.descriptiveName = juce::String::fromUTF8 (d->description != nullptr ? d->description : d->name);
        p.pluginFormatName = "CLAP";
        p.manufacturerName = juce::String::fromUTF8 (d->vendor != nullptr ? d->vendor : "");
        p.version = juce::String::fromUTF8 (d->version != nullptr ? d->version : "");
        p.fileOrIdentifier = path;
        p.uniqueId = p.deprecatedUid = juce::String::fromUTF8 (d->id).hashCode();
        p.isInstrument = hasFeature (d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        p.category = d->features != nullptr && d->features[0] != nullptr ? juce::String::fromUTF8 (d->features[0]) : juce::String();
        p.numInputChannels = numIns;
        p.numOutputChannels = numOuts;
        p.lastFileModTime = juce::File (path).getLastModificationTime();
        p.lastInfoUpdateTime = juce::Time::getCurrentTime();
        return p;
    }
} // namespace

// ---- plugin GUI ---------------------------------------------------------------------------------------------
#if JUCE_WINDOWS
constexpr const char* kClapWindowApi = CLAP_WINDOW_API_WIN32;
/** A native child window (HWND) that follows the component, for the plugin to attach to. */
struct ClapHostView final : public juce::HWNDComponent
{
    ClapHostView()
    {
        inner.setOpaque (true);
        inner.addToDesktop (0);
        if (auto* peer = inner.getPeer())
            setHWND (peer->getNativeHandle());
    }
    void fill (clap_window_t& w) { w.win32 = getHWND(); }
    juce::Component inner;
};
#elif JUCE_MAC
constexpr const char* kClapWindowApi = CLAP_WINDOW_API_COCOA;
/** A plain NSView (created through the Objective-C runtime, so this file stays C++) for the plugin's view. */
struct ClapHostView final : public juce::NSViewComponent
{
    ClapHostView()
    {
        using Send = id (*) (id, SEL);
        auto* cls = (id) objc_getClass ("NSView");
        id view = ((Send) objc_msgSend) (cls, sel_registerName ("alloc"));
        view = ((Send) objc_msgSend) (view, sel_registerName ("init"));
        setView (view);                                                           // retains it
        ((void (*) (id, SEL)) objc_msgSend) (view, sel_registerName ("release")); // drop our reference
    }
    void fill (clap_window_t& w) { w.cocoa = getView(); }
};
#else
constexpr const char* kClapWindowApi = CLAP_WINDOW_API_X11;
/** An X11 window (XEmbed) for the plugin to attach to. */
struct ClapHostView final : public juce::XEmbedComponent
{
    ClapHostView()
        : XEmbedComponent (juce::XEmbedComponentOptions{}
                               .withWantsKeyboardFocus (true)
                               .withAllowForeignWidgetToResizeComponent (false)
                               .withIgnoreXembedMapped())
    {
    }
    void fill (clap_window_t& w) { w.x11 = getHostWindowID(); }
};
#endif

/** Hosts the GUI of a CLAP plugin (embedded, not floating). */
class ClapEditor final : public juce::AudioProcessorEditor
{
public:
    ClapEditor (juce::AudioProcessor& owner, const clap_plugin_t* p, const clap_plugin_gui_t* g, std::function<void()> onDelete)
        : AudioProcessorEditor (owner), plugin (p), gui (g), deleted (std::move (onDelete))
    {
#if !JUCE_MAC
        // win32/x11 sizes are physical pixels
        if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            scale = juce::jmax (1.0, display->scale);
        gui->set_scale (plugin, scale);
#endif
        addAndMakeVisible (view);
        uint32_t w = 400, h = 300;
        gui->get_size (plugin, &w, &h);
        const bool resizable = gui->can_resize (plugin);
        setResizable (resizable, false);
        setPluginSize (w, h);
    }

    ~ClapEditor() override
    {
        if (attached)
            gui->hide (plugin);
        gui->destroy (plugin);
        if (deleted)
            deleted();
        processor.editorBeingDeleted (this);
    }

    /** The plugin asks for a new size (pixels). */
    bool pluginRequestedResize (uint32_t w, uint32_t h)
    {
        setPluginSize (w, h);
        return true;
    }

    void resized() override
    {
        view.setBounds (getLocalBounds());
        if (!attached || inPluginResize || !gui->can_resize (plugin))
            return;
        auto w = (uint32_t) juce::roundToInt (getWidth() * scale), h = (uint32_t) juce::roundToInt (getHeight() * scale);
        if (gui->adjust_size (plugin, &w, &h) && gui->set_size (plugin, w, h))
            setPluginSize (w, h);
    }

    void parentHierarchyChanged() override { attachIfShowing(); }
    void visibilityChanged() override { attachIfShowing(); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

private:
    void setPluginSize (uint32_t w, uint32_t h)
    {
        const juce::ScopedValueSetter<bool> guard (inPluginResize, true);
        setSize (juce::jmax (1, juce::roundToInt (w / scale)), juce::jmax (1, juce::roundToInt (h / scale)));
        view.setBounds (getLocalBounds());
    }

    void attachIfShowing()
    {
        if (attached || !isShowing() || getPeer() == nullptr)
            return;
        clap_window_t window{};
        window.api = kClapWindowApi;
        view.fill (window);
        attached = gui->set_parent (plugin, &window);
        if (attached)
            gui->show (plugin);
    }

    const clap_plugin_t* plugin;
    const clap_plugin_gui_t* gui;
    std::function<void()> deleted;
    ClapHostView view;
    double scale = 1.0;
    bool attached = false, inPluginResize = false;
};

class ClapPluginInstance;

// ---- parameters ---------------------------------------------------------------------------------------------
class ClapParameter final : public juce::RangedAudioParameter
{
public:
    ClapParameter (ClapPluginInstance& o, int i, const clap_param_info_t& info)
        : RangedAudioParameter (juce::ParameterID{juce::String ((juce::uint32) info.id), 1}, juce::String::fromUTF8 (info.name))
        , owner (o)
        , index (i)
        , clapId (info.id)
        , minValue (info.min_value)
        , maxValue (info.max_value)
        , stepped ((info.flags & CLAP_PARAM_IS_STEPPED) != 0)
        , automatable ((info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0)
        , range ((float) info.min_value, (float) juce::jmax (info.max_value, info.min_value + 1.0e-6), stepped ? 1.0f : 0.0f)
    {
        defaultNormalized = toNormalized (info.default_value);
        normalized = defaultNormalized;
    }

    float getValue() const override { return normalized.load(); }
    void setValue (float v) override; // any thread: marks the value for the next process call
    float getDefaultValue() const override { return defaultNormalized; }
    juce::String getText (float v, int maxLength) const override;
    float getValueForText (const juce::String& text) const override { return toNormalized (text.getDoubleValue()); }
    int getNumSteps() const override
    {
        return stepped ? juce::jmax (2, (int) (maxValue - minValue) + 1) : AudioProcessorParameter::getNumSteps();
    }
    bool isDiscrete() const override { return stepped; }
    bool isAutomatable() const override { return automatable; }
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }

    double toPlain (float n) const noexcept { return minValue + (maxValue - minValue) * (double) n; }
    float toNormalized (double plain) const noexcept
    {
        return maxValue > minValue ? (float) juce::jlimit (0.0, 1.0, (plain - minValue) / (maxValue - minValue)) : 0.0f;
    }
    /** Value reported by the plugin itself (no host notification). */
    void setFromPlugin (double plain) noexcept { normalized = toNormalized (plain); }

    ClapPluginInstance& owner;
    const int index;
    const clap_id clapId;
    const double minValue, maxValue;
    const bool stepped, automatable;

private:
    juce::NormalisableRange<float> range;
    float defaultNormalized = 0.0f;
    std::atomic<float> normalized{0.0f};
};

// ---- the instance ---------------------------------------------------------------------------------------------
class ClapPluginInstance final : public juce::AudioPluginInstance
{
public:
    struct HostContext
    {
        clap_host_t host{};
        ClapPluginInstance* owner = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };

    static std::unique_ptr<ClapPluginInstance> create (const juce::PluginDescription& desc, juce::String& error)
    {
        auto* module = acquireModule (desc.fileOrIdentifier);
        auto* factory = factoryOf (module);
        if (factory == nullptr)
        {
            if (module != nullptr)
                releaseModule (desc.fileOrIdentifier);
            error = "Cannot load CLAP file " + desc.fileOrIdentifier;
            return nullptr;
        }

        const char* pluginId = nullptr;
        for (uint32_t i = 0; i < factory->get_plugin_count (factory); ++i)
            if (auto* d = factory->get_plugin_descriptor (factory, i);
                d != nullptr && juce::String::fromUTF8 (d->id).hashCode() == desc.uniqueId)
                pluginId = d->id;
        if (pluginId == nullptr)
        {
            releaseModule (desc.fileOrIdentifier);
            error = "Plugin not found in " + desc.fileOrIdentifier;
            return nullptr;
        }

        auto context = std::make_unique<HostContext>();
        setUpHost (*context);
        const clap_plugin_t* plugin = factory->create_plugin (factory, &context->host, pluginId);
        if (plugin == nullptr || !plugin->init (plugin))
        {
            if (plugin != nullptr)
                plugin->destroy (plugin);
            releaseModule (desc.fileOrIdentifier);
            error = "The CLAP plugin failed to initialise";
            return nullptr;
        }

        int ins = 0, outs = 0;
        mainPortChannels (plugin, ins, outs);
        BusesProperties buses;
        if (ins > 0)
            buses = buses.withInput ("Input", juce::AudioChannelSet::canonicalChannelSet (ins), true);
        if (outs > 0)
            buses = buses.withOutput ("Output", juce::AudioChannelSet::canonicalChannelSet (outs), true);

        return std::unique_ptr<ClapPluginInstance> (new ClapPluginInstance (desc, plugin, std::move (context), buses, ins, outs));
    }

    ~ClapPluginInstance() override
    {
        jassert (editor == nullptr); // JUCE deletes the editor before the processor
        timers.clear();
#if JUCE_LINUX || JUCE_BSD
        for (int fd : fds)
            juce::LinuxEventLoop::unregisterFdCallback (fd);
#endif
        releaseResources();
        context->alive->store (false);
        plugin->destroy (plugin);
        context.reset();
        releaseModule (description.fileOrIdentifier);
    }

    // ---- AudioPluginInstance ----
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    const juce::String getName() const override { return description.name; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return hasNoteInput; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return guiExt != nullptr && guiExt->is_api_supported (plugin, kClapWindowApi, false); }
    juce::AudioProcessorEditor* createEditor() override
    {
        if (!hasEditor() || editor != nullptr || !guiExt->create (plugin, kClapWindowApi, false))
            return nullptr;
        editor = new ClapEditor (*this, plugin, guiExt, [this] { editor = nullptr; });
        return editor;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void prepareToPlay (double sampleRate, int maxBlock) override
    {
        const auto frames = (uint32_t) juce::jmax (maxBlock, 4096);
        if (active && (sampleRate != activeRate || frames > maxFrames))
            releaseResources();
        if (!active)
        {
            maxFrames = frames;
            activeRate = sampleRate;
            active = plugin->activate (plugin, sampleRate, 1, maxFrames);
            inputCopy.setSize (juce::jmax (1, numIns), (int) maxFrames);
            noteEvents.reserve (2048);
            midiEvents.reserve (2048);
            paramEvents.reserve ((size_t) params.size() + 16);
            eventList.reserve (4096 + (size_t) params.size());
            updateLatency();
        }
    }

    void releaseResources() override
    {
        if (!active)
            return;
        if (processing)
            plugin->stop_processing (plugin);
        processing = false;
        plugin->deactivate (plugin);
        active = false;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        if (!active)
        {
            buffer.clear();
            return;
        }
        const juce::ScopedValueSetter<bool> audioThread (inAudioThread, true);
        lastProcessMs = juce::Time::getMillisecondCounter();
        if (!processing)
            processing = plugin->start_processing (plugin);

        for (int pos = 0; pos < buffer.getNumSamples(); pos += (int) maxFrames)
            processChunk (buffer, midi, pos, juce::jmin ((int) maxFrames, buffer.getNumSamples() - pos));
    }
    using AudioPluginInstance::processBlock;

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (stateExt == nullptr)
            return;
        flushParametersIfIdle(); // the state must include parameter changes the plugin has not received yet
        juce::MemoryOutputStream out (dest, false);
        clap_ostream_t stream{&out, [] (const clap_ostream_t* s, const void* data, uint64_t size) -> int64_t
                              {
                                  static_cast<juce::MemoryOutputStream*> (s->ctx)->write (data, (size_t) size);
                                  return (int64_t) size;
                              }};
        stateExt->save (plugin, &stream);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (stateExt == nullptr)
            return;
        juce::MemoryInputStream in (data, (size_t) size, false);
        clap_istream_t stream{
            &in, [] (const clap_istream_t* s, void* buffer, uint64_t bytes) -> int64_t
            { return static_cast<juce::MemoryInputStream*> (s->ctx)->read (buffer, (int) juce::jmin<uint64_t> (bytes, 1 << 30)); }};
        stateExt->load (plugin, &stream);
        refreshParameterValues();
    }

    // ---- called from the parameter / host callbacks ----
    void markParameterDirty (int index) noexcept
    {
        dirty[(size_t) index] = true;
        anyDirty = true;
    }

    juce::String valueToText (clap_id id, double value) const
    {
        char text[256] = {};
        if (paramsExt != nullptr && paramsExt->value_to_text != nullptr && juce::MessageManager::existsAndIsCurrentThread() &&
            paramsExt->value_to_text (plugin, id, value, text, sizeof (text)))
            return juce::String::fromUTF8 (text);
        return juce::String (value, 3);
    }

    void refreshParameterValues()
    {
        if (paramsExt == nullptr)
            return;
        for (auto* p : params)
        {
            double v = 0.0;
            if (paramsExt->get_value (plugin, p->clapId, &v))
                p->setFromPlugin (v);
        }
    }

    void updateLatency()
    {
        if (latencyExt != nullptr && active)
            setLatencySamples ((int) latencyExt->get (plugin));
    }

    void restart()
    {
        if (!active)
            return;
        const auto rate = activeRate;
        const auto frames = (int) maxFrames;
        releaseResources();
        prepareToPlay (rate, frames);
    }

    void onMainThreadCallback() { plugin->on_main_thread (plugin); }

private:
    ClapPluginInstance (const juce::PluginDescription& desc, const clap_plugin_t* p, std::unique_ptr<HostContext> ctx,
                        const BusesProperties& buses, int ins, int outs)
        : AudioPluginInstance (buses), description (desc), plugin (p), context (std::move (ctx)), numIns (ins), numOuts (outs)
    {
        context->owner = this;
        paramsExt = static_cast<const clap_plugin_params_t*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        stateExt = static_cast<const clap_plugin_state_t*> (plugin->get_extension (plugin, CLAP_EXT_STATE));
        latencyExt = static_cast<const clap_plugin_latency_t*> (plugin->get_extension (plugin, CLAP_EXT_LATENCY));
        guiExt = static_cast<const clap_plugin_gui_t*> (plugin->get_extension (plugin, CLAP_EXT_GUI));
        timerExt = static_cast<const clap_plugin_timer_support_t*> (plugin->get_extension (plugin, CLAP_EXT_TIMER_SUPPORT));
        fdExt = static_cast<const clap_plugin_posix_fd_support_t*> (plugin->get_extension (plugin, CLAP_EXT_POSIX_FD_SUPPORT));

        if (auto* notePorts = static_cast<const clap_plugin_note_ports_t*> (plugin->get_extension (plugin, CLAP_EXT_NOTE_PORTS)))
            if (notePorts->count (plugin, true) > 0)
            {
                clap_note_port_info_t info{};
                if (notePorts->get (plugin, 0, true, &info))
                {
                    hasNoteInput = true;
                    useClapNotes = (info.supported_dialects & CLAP_NOTE_DIALECT_CLAP) != 0;
                    midiSupported = (info.supported_dialects & (CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE)) != 0;
                }
            }

        if (paramsExt != nullptr)
        {
            const auto count = paramsExt->count (plugin);
            dirty = std::vector<std::atomic<bool>> (count);
            for (uint32_t i = 0; i < count; ++i)
            {
                clap_param_info_t info{};
                if (!paramsExt->get_info (plugin, i, &info))
                    continue;
                auto param = std::make_unique<ClapParameter> (*this, (int) params.size(), info);
                params.push_back (param.get());
                addHostedParameter (std::move (param));
            }
            refreshParameterValues();
        }

        inputEvents = {this, [] (const clap_input_events_t* list) -> uint32_t
                       { return (uint32_t) static_cast<ClapPluginInstance*> (list->ctx)->eventList.size(); },
                       [] (const clap_input_events_t* list, uint32_t i) -> const clap_event_header_t*
                       {
                           auto& events = static_cast<ClapPluginInstance*> (list->ctx)->eventList;
                           return i < events.size() ? events[i] : nullptr;
                       }};
        outputEvents = {this, [] (const clap_output_events_t* list, const clap_event_header_t* e) -> bool
                        {
                            auto* self = static_cast<ClapPluginInstance*> (list->ctx);
                            if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_PARAM_VALUE)
                            {
                                auto* pv = reinterpret_cast<const clap_event_param_value_t*> (e);
                                for (auto* param : self->params)
                                    if (param->clapId == pv->param_id)
                                        param->setFromPlugin (pv->value);
                            }
                            return true;
                        }};
    }

    static void setUpHost (HostContext& ctx)
    {
        auto& h = ctx.host;
        h.clap_version = CLAP_VERSION;
        h.host_data = &ctx;
        h.name = "SYNTRA";
        h.vendor = "SYNTRA";
        h.url = "https://github.com/Tobias2888/syntra";
        h.version = SYNTRA_VERSION;
        h.get_extension = [] (const clap_host_t*, const char* id) -> const void*
        {
            static const clap_host_thread_check_t threadCheck{[] (const clap_host_t*)
                                                              { return juce::MessageManager::existsAndIsCurrentThread(); },
                                                              [] (const clap_host_t*) { return inAudioThread; }};
            static const clap_host_log_t log{[] (const clap_host_t*, clap_log_severity, const char* msg) { DBG ("CLAP: " << msg); }};
            static const clap_host_params_t params{[] (const clap_host_t* host, clap_param_rescan_flags)
                                                   { onMain (host, [] (ClapPluginInstance& i) { i.refreshParameterValues(); }); },
                                                   [] (const clap_host_t*, clap_id, clap_param_clear_flags) {}, [] (const clap_host_t*) {}};
            static const clap_host_state_t state{[] (const clap_host_t*) {}};
            static const clap_host_latency_t latency{[] (const clap_host_t* host)
                                                     { onMain (host, [] (ClapPluginInstance& i) { i.updateLatency(); }); }};
            static const clap_host_audio_ports_t audioPorts{[] (const clap_host_t*, uint32_t) { return false; },
                                                            [] (const clap_host_t*, uint32_t) {}};
            static const clap_host_note_ports_t notePorts{
                [] (const clap_host_t*) -> uint32_t
                { return CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE; },
                [] (const clap_host_t*, uint32_t) {}};

            static const clap_host_gui_t gui{
                [] (const clap_host_t*) {},
                [] (const clap_host_t* host, uint32_t width, uint32_t height) -> bool
                {
                    if (!juce::MessageManager::existsAndIsCurrentThread())
                    {
                        onMain (host,
                                [width, height] (ClapPluginInstance& i)
                                {
                                    if (i.editor != nullptr)
                                        i.editor->pluginRequestedResize (width, height);
                                });
                        return true;
                    }
                    auto* self = ownerOf (host);
                    return self != nullptr && self->editor != nullptr && self->editor->pluginRequestedResize (width, height);
                },
                [] (const clap_host_t*) { return false; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*, bool) {}};
            static const clap_host_timer_support_t timerSupport{[] (const clap_host_t* host, uint32_t periodMs, clap_id* timerId) -> bool
                                                                {
                                                                    auto* self = ownerOf (host);
                                                                    return self != nullptr && self->registerTimer (periodMs, timerId);
                                                                },
                                                                [] (const clap_host_t* host, clap_id timerId) -> bool
                                                                {
                                                                    auto* self = ownerOf (host);
                                                                    return self != nullptr && self->timers.erase (timerId) > 0;
                                                                }};
#if JUCE_LINUX || JUCE_BSD
            static const clap_host_posix_fd_support_t fdSupport{[] (const clap_host_t* host, int fd, clap_posix_fd_flags_t flags) -> bool
                                                                {
                                                                    auto* self = ownerOf (host);
                                                                    return self != nullptr && self->registerFd (fd, flags);
                                                                },
                                                                [] (const clap_host_t* host, int fd, clap_posix_fd_flags_t flags) -> bool
                                                                {
                                                                    auto* self = ownerOf (host);
                                                                    return self != nullptr && self->unregisterFd (fd) &&
                                                                           self->registerFd (fd, flags);
                                                                },
                                                                [] (const clap_host_t* host, int fd) -> bool
                                                                {
                                                                    auto* self = ownerOf (host);
                                                                    return self != nullptr && self->unregisterFd (fd);
                                                                }};
            if (std::strcmp (id, CLAP_EXT_POSIX_FD_SUPPORT) == 0)
                return &fdSupport;
#endif
            if (std::strcmp (id, CLAP_EXT_GUI) == 0)
                return &gui;
            if (std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0)
                return &timerSupport;
            if (std::strcmp (id, CLAP_EXT_THREAD_CHECK) == 0)
                return &threadCheck;
            if (std::strcmp (id, CLAP_EXT_LOG) == 0)
                return &log;
            if (std::strcmp (id, CLAP_EXT_PARAMS) == 0)
                return &params;
            if (std::strcmp (id, CLAP_EXT_STATE) == 0)
                return &state;
            if (std::strcmp (id, CLAP_EXT_LATENCY) == 0)
                return &latency;
            if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0)
                return &audioPorts;
            if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0)
                return &notePorts;
            return nullptr;
        };
        h.request_restart = [] (const clap_host_t* host) { onMain (host, [] (ClapPluginInstance& i) { i.restart(); }); };
        h.request_process = [] (const clap_host_t*) {};
        h.request_callback = [] (const clap_host_t* host) { onMain (host, [] (ClapPluginInstance& i) { i.onMainThreadCallback(); }); };
    }

    /** The instance behind a host pointer (nullptr while the plugin is still being created). */
    static ClapPluginInstance* ownerOf (const clap_host_t* host) { return static_cast<HostContext*> (host->host_data)->owner; }

    struct PluginTimer final : juce::Timer
    {
        std::function<void()> callback;
        void timerCallback() override { callback(); }
    };

    bool registerTimer (uint32_t periodMs, clap_id* timerId)
    {
        if (timerExt == nullptr)
            timerExt = static_cast<const clap_plugin_timer_support_t*> (plugin->get_extension (plugin, CLAP_EXT_TIMER_SUPPORT));
        if (timerExt == nullptr)
            return false;
        const clap_id newId = nextTimerId++;
        auto timer = std::make_unique<PluginTimer>();
        timer->callback = [this, newId] { timerExt->on_timer (plugin, newId); };
        timer->startTimer ((int) juce::jmax (1u, periodMs));
        timers[newId] = std::move (timer);
        *timerId = newId;
        return true;
    }

#if JUCE_LINUX || JUCE_BSD
    bool registerFd (int fd, clap_posix_fd_flags_t flags)
    {
        if (fdExt == nullptr)
            fdExt = static_cast<const clap_plugin_posix_fd_support_t*> (plugin->get_extension (plugin, CLAP_EXT_POSIX_FD_SUPPORT));
        if (fdExt == nullptr || fds.count (fd) > 0)
            return false;
        short mask = 0;
        if ((flags & CLAP_POSIX_FD_READ) != 0)
            mask |= POLLIN;
        if ((flags & CLAP_POSIX_FD_WRITE) != 0)
            mask |= POLLOUT;
        juce::LinuxEventLoop::registerFdCallback (
            fd, [this, flags] (int f) { fdExt->on_fd (plugin, f, flags); }, mask == 0 ? (short) POLLIN : mask);
        fds.insert (fd);
        return true;
    }

    bool unregisterFd (int fd)
    {
        if (fds.erase (fd) == 0)
            return false;
        juce::LinuxEventLoop::unregisterFdCallback (fd);
        return true;
    }
#endif

    /** Runs `fn` on the message thread if the instance is still alive then. */
    static void onMain (const clap_host_t* host, std::function<void (ClapPluginInstance&)> fn)
    {
        auto* ctx = static_cast<HostContext*> (host->host_data);
        auto alive = ctx->alive;
        juce::MessageManager::callAsync (
            [ctx, alive, fn = std::move (fn)]
            {
                if (alive->load() && ctx->owner != nullptr)
                    fn (*ctx->owner);
            });
    }

    static void mainPortChannels (const clap_plugin_t* plugin, int& ins, int& outs)
    {
        auto* ports = static_cast<const clap_plugin_audio_ports_t*> (plugin->get_extension (plugin, CLAP_EXT_AUDIO_PORTS));
        if (ports == nullptr)
        {
            ins = 0;
            outs = 2;
            return;
        }
        for (const bool isInput : {true, false})
        {
            int channels = 0;
            for (uint32_t i = 0; i < ports->count (plugin, isInput); ++i)
            {
                clap_audio_port_info_t info{};
                if (ports->get (plugin, i, isInput, &info) && (i == 0 || (info.flags & CLAP_AUDIO_PORT_IS_MAIN) != 0))
                {
                    channels = (int) info.channel_count;
                    break;
                }
            }
            (isInput ? ins : outs) = juce::jlimit (0, 32, channels);
        }
    }

    /** Pending parameter changes (automation, UI, MIDI learn) as events at time 0, into paramEvents/eventList. */
    void collectParameterEvents() noexcept
    {
        if (anyDirty.exchange (false))
            for (auto* p : params)
                if (dirty[(size_t) p->index].exchange (false) && paramEvents.size() < paramEvents.capacity())
                {
                    clap_event_param_value_t e{};
                    e.header = {sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
                    e.param_id = p->clapId;
                    e.note_id = -1, e.port_index = -1, e.channel = -1, e.key = -1;
                    e.value = p->toPlain (p->getValue());
                    paramEvents.push_back (e);
                }
        for (auto& e : paramEvents)
            eventList.push_back (&e.header);
    }

    /** Delivers pending parameter changes without audio processing (CLAP params.flush), e.g. before saving the state
        when nothing is playing (offline renders, the CLI, a save right after a change). Message thread. */
    void flushParametersIfIdle()
    {
        if (!anyDirty.load() || paramsExt == nullptr || paramsExt->flush == nullptr || inputEvents.ctx == nullptr ||
            paramEvents.capacity() == 0) // not prepared yet: prepareToPlay sets up the event lists
            return;
        const bool idle = !active || juce::Time::getMillisecondCounter() - lastProcessMs.load() > 200;
        if (!idle)
            return; // the audio thread delivers them with the next block
        paramEvents.clear();
        eventList.clear();
        collectParameterEvents();
        // an active plugin expects flush on the audio thread; nothing processes now, so this thread stands in for it
        const juce::ScopedValueSetter<bool> audioThread (inAudioThread, active);
        paramsExt->flush (plugin, &inputEvents, &outputEvents);
        paramEvents.clear();
        eventList.clear();
    }

    void processChunk (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, int pos, int n) noexcept
    {
        noteEvents.clear();
        midiEvents.clear();
        paramEvents.clear();
        eventList.clear();

        // transport (tempo, position, playing)
        transport = {};
        transport.header = {sizeof (transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
        if (auto* ph = getPlayHead())
            if (auto info = ph->getPosition())
            {
                if (auto bpm = info->getBpm())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_TEMPO;
                    transport.tempo = *bpm;
                }
                if (auto ppq = info->getPpqPosition())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
                    transport.song_pos_beats = (clap_beattime) std::llround (*ppq * (double) CLAP_BEATTIME_FACTOR);
                }
                if (auto bar = info->getPpqPositionOfLastBarStart())
                    transport.bar_start = (clap_beattime) std::llround (*bar * (double) CLAP_BEATTIME_FACTOR);
                if (auto sig = info->getTimeSignature())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
                    transport.tsig_num = (uint16_t) sig->numerator;
                    transport.tsig_denom = (uint16_t) sig->denominator;
                }
                if (info->getIsPlaying())
                    transport.flags |= CLAP_TRANSPORT_IS_PLAYING;
            }

        // parameter changes from automation / UI (time 0)
        collectParameterEvents();

        // notes and MIDI inside this chunk
        if (hasNoteInput)
            for (const auto m : midi)
            {
                if (m.samplePosition < pos || m.samplePosition >= pos + n || m.numBytes > 3)
                    continue;
                const auto time = (uint32_t) (m.samplePosition - pos);
                const auto status = m.data[0] & 0xf0;
                const bool isNote = (status == 0x90 || status == 0x80) && m.numBytes == 3;
                if (isNote && useClapNotes && noteEvents.size() < noteEvents.capacity())
                {
                    const bool on = status == 0x90 && m.data[2] > 0;
                    clap_event_note_t e{};
                    e.header = {sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, (uint16_t) (on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
                    e.note_id = -1;
                    e.port_index = 0;
                    e.channel = (int16_t) (m.data[0] & 0x0f);
                    e.key = (int16_t) m.data[1];
                    e.velocity = m.data[2] / 127.0;
                    noteEvents.push_back (e);
                    eventList.push_back (&noteEvents.back().header);
                }
                else if (midiSupported && midiEvents.size() < midiEvents.capacity())
                {
                    clap_event_midi_t e{};
                    e.header = {sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
                    e.port_index = 0;
                    for (int b = 0; b < m.numBytes; ++b)
                        e.data[b] = m.data[b];
                    midiEvents.push_back (e);
                    eventList.push_back (&midiEvents.back().header);
                }
            }

        // audio: inputs are copied (the plugin may write outputs in place)
        float* inPtrs[32]{};
        float* outPtrs[32]{};
        const int ins = juce::jmin (numIns, buffer.getNumChannels(), 32);
        const int outs = juce::jmin (numOuts, buffer.getNumChannels(), 32);
        for (int c = 0; c < ins; ++c)
        {
            inputCopy.copyFrom (c, 0, buffer, c, pos, n);
            inPtrs[c] = inputCopy.getWritePointer (c);
        }
        for (int c = 0; c < outs; ++c)
            outPtrs[c] = buffer.getWritePointer (c, pos);

        clap_audio_buffer_t in{inPtrs, nullptr, (uint32_t) ins, 0, 0};
        clap_audio_buffer_t out{outPtrs, nullptr, (uint32_t) outs, 0, 0};
        clap_process_t process{};
        process.steady_time = steadyTime;
        process.frames_count = (uint32_t) n;
        process.transport = &transport;
        process.audio_inputs = ins > 0 ? &in : nullptr;
        process.audio_inputs_count = ins > 0 ? 1 : 0;
        process.audio_outputs = outs > 0 ? &out : nullptr;
        process.audio_outputs_count = outs > 0 ? 1 : 0;
        process.in_events = &inputEvents;
        process.out_events = &outputEvents;
        plugin->process (plugin, &process);
        steadyTime += n;

        // a mono plugin in a stereo slot: copy to the second channel
        if (outs == 1 && buffer.getNumChannels() > 1)
            buffer.copyFrom (1, pos, buffer, 0, pos, n);
    }

    juce::PluginDescription description;
    const clap_plugin_t* plugin;
    std::unique_ptr<HostContext> context;
    const clap_plugin_params_t* paramsExt = nullptr;
    const clap_plugin_state_t* stateExt = nullptr;
    const clap_plugin_latency_t* latencyExt = nullptr;
    const clap_plugin_gui_t* guiExt = nullptr;
    const clap_plugin_timer_support_t* timerExt = nullptr;
    const clap_plugin_posix_fd_support_t* fdExt = nullptr;
    ClapEditor* editor = nullptr; // owned by JUCE (AudioProcessor::createEditorIfNeeded)
    std::map<clap_id, std::unique_ptr<PluginTimer>> timers;
    clap_id nextTimerId = 1;
    std::set<int> fds;
    int numIns = 0, numOuts = 0;
    bool hasNoteInput = false, useClapNotes = false, midiSupported = false;

    std::vector<ClapParameter*> params;
    std::vector<std::atomic<bool>> dirty;
    std::atomic<bool> anyDirty{false};
    std::atomic<juce::uint32> lastProcessMs{0};

    bool active = false, processing = false;
    double activeRate = 0.0;
    uint32_t maxFrames = 0;
    int64_t steadyTime = 0;

    juce::AudioBuffer<float> inputCopy;
    std::vector<clap_event_note_t> noteEvents;
    std::vector<clap_event_midi_t> midiEvents;
    std::vector<clap_event_param_value_t> paramEvents;
    std::vector<const clap_event_header_t*> eventList;
    clap_event_transport_t transport{};
    clap_input_events_t inputEvents{};
    clap_output_events_t outputEvents{};

    friend class ClapParameter;
};

void ClapParameter::setValue (float v)
{
    normalized = juce::jlimit (0.0f, 1.0f, v);
    owner.markParameterDirty (index);
}

juce::String ClapParameter::getText (float v, int maxLength) const
{
    return owner.valueToText (clapId, toPlain (v)).substring (0, maxLength);
}

// ---- format ---------------------------------------------------------------------------------------------------
void ClapPluginFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results, const juce::String& path)
{
    if (!fileMightContainThisPluginType (path))
        return;
    auto* module = acquireModule (path);
    if (auto* factory = factoryOf (module))
    {
        for (uint32_t i = 0; i < factory->get_plugin_count (factory); ++i)
        {
            auto* d = factory->get_plugin_descriptor (factory, i);
            if (d == nullptr || !clap_version_is_compatible (d->clap_version))
                continue;
            // channel counts need an instance; create it briefly
            juce::String error;
            juce::PluginDescription probe = describe (d, path, 0, 2);
            int ins = 0, outs = 2;
            if (auto instance = ClapPluginInstance::create (probe, error))
            {
                ins = instance->getTotalNumInputChannels();
                outs = instance->getTotalNumOutputChannels();
            }
            results.add (new juce::PluginDescription (describe (d, path, ins, outs)));
        }
    }
    if (module != nullptr)
        releaseModule (path);
}

bool ClapPluginFormat::fileMightContainThisPluginType (const juce::String& path)
{
    const juce::File f (path);
    return f.hasFileExtension (".clap") && f.exists();
}

juce::String ClapPluginFormat::getNameOfPluginFromIdentifier (const juce::String& path)
{
    return juce::File (path).getFileNameWithoutExtension();
}

bool ClapPluginFormat::pluginNeedsRescanning (const juce::PluginDescription& d)
{
    return juce::File (d.fileOrIdentifier).getLastModificationTime() != d.lastFileModTime;
}

bool ClapPluginFormat::doesPluginStillExist (const juce::PluginDescription& d) { return juce::File (d.fileOrIdentifier).exists(); }

juce::StringArray ClapPluginFormat::searchPathsForPlugins (const juce::FileSearchPath& paths, bool recursive, bool)
{
    juce::StringArray found;
    for (int i = 0; i < paths.getNumPaths(); ++i)
        for (const auto& entry : juce::RangedDirectoryIterator (paths[i], recursive, "*.clap", juce::File::findFilesAndDirectories))
            found.addIfNotAlreadyThere (entry.getFile().getFullPathName());
    return found;
}

juce::FileSearchPath ClapPluginFormat::getDefaultLocationsToSearch()
{
    juce::FileSearchPath paths;
#if JUCE_WINDOWS
    paths.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files/CLAP"));
    paths.add (juce::File (juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {})).getChildFile ("Programs/Common/CLAP"));
#elif JUCE_MAC
    paths.add (juce::File ("~/Library/Audio/Plug-Ins/CLAP"));
    paths.add (juce::File ("/Library/Audio/Plug-Ins/CLAP"));
#else
    paths.add (juce::File ("~/.clap"));
    paths.add (juce::File ("/usr/lib/clap"));
    paths.add (juce::File ("/usr/local/lib/clap"));
#endif
    for (auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {}),
                                                  juce::File::getSeparatorChar() == '\\' ? ";" : ":", {}))
        if (p.isNotEmpty())
            paths.add (juce::File (p));
    return paths;
}

void ClapPluginFormat::createPluginInstance (const juce::PluginDescription& desc, double, int, PluginCreationCallback callback)
{
    juce::String error;
    auto instance = ClapPluginInstance::create (desc, error);
    callback (std::move (instance), error);
}
} // namespace syntra
