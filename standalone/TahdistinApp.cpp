/*
  ==============================================================================
    Tahdistin - TahdistinApp.cpp

    Tahdistin as a program of its own: one window, and what Windows asks of a
    program. It opens with the latest take, and closes without a question,
    because the take is kept.
  ==============================================================================
*/
#include "Host.h"
#include "WindowsSound.h"

#include <cstdlib>

#if JUCE_WINDOWS
 #define NOMINMAX
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
#endif

namespace julienne::tahdistin
{

/** The plugin's window at any size. */
class Scaled final : public juce::Component
{
public:
    explicit Scaled (Window& w) : window (w)
    {
        setOpaque (true);
        addAndMakeVisible (window);
    }

    void paint (juce::Graphics& g) override { g.fillAll (ink::around); }

    void resized() override
    {
        const juce::Rectangle<float> whole ((float) Window::width, (float) Window::height);
        window.setTransform (juce::RectanglePlacement().getTransformToFit (whole, getLocalBounds().toFloat()));
    }

private:
    Window& window;
};

/** Keeps the proportions of what is inside. The bounds are those of the whole window with its title bar. */
class Proportions final : public juce::ComponentBoundsConstrainer
{
public:
    explicit Proportions (const juce::Component& w) : window (w)
    {
        setFixedAspectRatio ((double) Window::width / Window::height);
        setSizeLimits (Window::width * 3 / 4, Window::height * 3 / 4, Window::width * 4, Window::height * 4);
        setMinimumOnscreenAmounts (0x10000, 16, 24, 16);        // as every window: its title bar can always be reached
    }

    void checkBounds (juce::Rectangle<int>& bounds, const juce::Rectangle<int>& before, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override
    {
        juce::BorderSize<int> frame;
        if (const auto* const peer = window.getPeer())
            if (const auto itsOwn = peer->getFrameSizeIfPresent())
                frame = *itsOwn;
        juce::Rectangle<int> inside = frame.subtractedFrom (bounds);
        juce::ComponentBoundsConstrainer::checkBounds (inside, frame.subtractedFrom (before), frame.subtractedFrom (limits), top, left, bottom, right);
        bounds = frame.addedTo (inside);
    }

private:
    const juce::Component& window;
};

HostTools toolsOf (Host& h)
{
    HostTools t = h.tools();
    t.preferences = Preferences::standardFile();
    return t;
}

class Frame final : public juce::DocumentWindow
{
public:
    explicit Frame (Host& h) : juce::DocumentWindow ("Tahdistin", ink::around, allButtons), host (h), window (h.session, toolsOf (h))
    {
        setUsingNativeTitleBar (true);
        setContentNonOwned (&scaled, false);
        setResizable (true, false);
        setConstrainer (&proportions);
        if (! restoreWindowStateFromString (host.settings().getValue ("window")))
        {
            float fits = 1.0f;
            if (const auto* const screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                fits = juce::jmin (1.0f, (screen->userBounds.getWidth() - 40.0f) / (float) Window::width, (screen->userBounds.getHeight() - 60.0f) / (float) Window::height);
            centreWithSize (juce::roundToInt (fits * (float) Window::width), juce::roundToInt (fits * (float) Window::height));
        }
        host.onChange = [this] { window.refresh(); };
    }

    ~Frame() override
    {
        host.onChange = nullptr;
        setConstrainer (nullptr);
        clearContentComponent();
    }

    void remember() { host.settings().setValue ("window", getWindowStateAsString()); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    /** Everything that nothing in the window wanted ends up here. */
    bool keyPressed (const juce::KeyPress& k) override { return window.key (k); }

private:
    Host& host;
    Window window;
    Scaled scaled { window };
    Proportions proportions { *this };
};

//==============================================================================
class App final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Tahdistin"; }
    const juce::String getApplicationVersion() override { return TAHDISTIN_VERSION; }

    bool moreThanOneInstanceAllowed() override
    {
       #if JUCE_WINDOWS
        AllowSetForegroundWindow (ASFW_ANY);        // the one that is running already may come to the front
       #endif
        return false;
    }

    void initialise (const juce::String& arguments) override
    {
        host = std::make_unique<Host> (windowsSound(), folder());
        frame = std::make_unique<Frame> (*host);
        host->ask = [this] (const juce::String& title, const juce::String& text, const juce::StringArray& buttons, std::function<void (int)> answer)
        {
            auto options = juce::MessageBoxOptions().withTitle (title).withMessage (text).withAssociatedComponent (frame.get());
            for (const juce::String& b : buttons)
                options = options.withButton (b);
            juce::NativeMessageBox::showAsync (options, std::move (answer));
        };
        host->start();
        frame->setVisible (true);
        open (arguments);
    }

    void anotherInstanceStarted (const juce::String& arguments) override
    {
        if (frame == nullptr)
            return;
        frame->setMinimised (false);
        frame->toFront (true);
        open (arguments);
    }

    void systemRequestedQuit() override
    {
        if (std::exchange (leaving, true))
            return;
        frame->remember();
        frame->setVisible (false);
        const juce::String why = host->finish();
        if (why.isEmpty())
            return quit();
        frame->setVisible (true);
        host->ask ("Close Tahdistin?", "This take can't be kept for next time, because " + why + " To keep it, save it as a WAV first.", { "Don't close", "Close without the take" }, [this] (int answer)
        {
            leaving = false;
            if (answer == 1)
                quit();
        });
    }

    /** By now everything is saved. Listening to a long take goes on for some seconds and can't be stopped, and as long as
        this one is there, Tahdistin wouldn't start again. */
    void shutdown() override
    {
        frame.reset();
        std::_Exit (0);
    }

private:
    static juce::File folder()
    {
       #if JUCE_WINDOWS
        return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Tahdistin");
       #else
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Tahdistin");
       #endif
    }

    /** The file that was dropped on the icon, if there is one. */
    void open (const juce::String& arguments)
    {
        for (const juce::String& a : juce::StringArray::fromTokens (arguments, true))
            if (const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (a.unquoted()); file.existsAsFile())
                return host->open (file);
    }

    std::unique_ptr<Host> host;
    std::unique_ptr<Frame> frame;
    bool leaving = false;
};

} // namespace julienne::tahdistin

START_JUCE_APPLICATION (julienne::tahdistin::App)
