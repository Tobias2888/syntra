#include "ui/HorizontalScroll.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_LINUX
    #include <X11/Xlib.h>
    #include <X11/extensions/XInput2.h>
#endif

namespace syntra
{
#if JUCE_LINUX
namespace
{
    constexpr int kWheelLeft = 6;
    constexpr int kWheelRight = 7;
    constexpr float kWheelStep = 50.0f / 256.0f;

    void scrollUnderMouse (float amount)
    {
        const juce::MouseInputSource mouse = juce::Desktop::getInstance().getMainMouseSource();
        const juce::Component* target = mouse.getComponentUnderMouse();
        juce::ComponentPeer* peer = target != nullptr ? target->getPeer() : nullptr;
        if (peer == nullptr)
            return;

        juce::MouseWheelDetails wheel{};
        wheel.deltaX = amount;
        peer->handleMouseWheel (juce::MouseInputSource::InputSourceType::mouse, peer->globalToLocal (mouse.getScreenPosition()),
                                juce::Time::currentTimeMillis(), wheel);
    }
} // namespace

struct HorizontalScroll::Listener
{
    Listener() : display (XOpenDisplay (nullptr))
    {
        int major = 2;
        int minor = 2;
        int event = 0;
        int error = 0;
        if (display == nullptr || !XQueryExtension (display, "XInputExtension", &opcode, &event, &error) ||
            XIQueryVersion (display, &major, &minor) != Success)
            return;

        std::array<unsigned char, XIMaskLen (XI_LASTEVENT)> bits{};
        XISetMask (bits.data(), XI_RawButtonPress);
        XIEventMask mask{XIAllMasterDevices, static_cast<int> (bits.size()), bits.data()};
        XISelectEvents (display, DefaultRootWindow (display), &mask, 1);
        XFlush (display);
        juce::LinuxEventLoop::registerFdCallback (ConnectionNumber (display), [this] (int) { readEvents(); });
    }

    ~Listener()
    {
        if (display == nullptr)
            return;

        juce::LinuxEventLoop::unregisterFdCallback (ConnectionNumber (display));
        XCloseDisplay (display);
    }

    void readEvents()
    {
        while (XPending (display) > 0)
        {
            XEvent event;
            XNextEvent (display, &event);
            if (event.xcookie.type != GenericEvent || event.xcookie.extension != opcode || !XGetEventData (display, &event.xcookie))
                continue;

            const int button = static_cast<const XIRawEvent*> (event.xcookie.data)->detail;
            XFreeEventData (display, &event.xcookie);
            if (button == kWheelLeft || button == kWheelRight)
            {
                scrollUnderMouse (button == kWheelLeft ? kWheelStep : -kWheelStep);
            }
        }
    }

    Display* display;
    int opcode = 0;
};
#else
struct HorizontalScroll::Listener
{
};
#endif

HorizontalScroll::HorizontalScroll() : listener (std::make_unique<Listener>()) {}

HorizontalScroll::~HorizontalScroll() = default;
} // namespace syntra
