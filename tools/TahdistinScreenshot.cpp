/*
  ==============================================================================
    Tahdistin - TahdistinScreenshot.cpp

    tahdistin_screenshot out.png [take.wav] [scale] [song's BPM] [seconds from-to] [selected from-to] [loaded|off|compare|record|level|-] [app]
  ==============================================================================
*/
#include "../tahdistin/Window.h"

#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::puts ("tahdistin_screenshot out.png [take.wav] [scale] [song's BPM] [seconds from-to] [selected from-to] [loaded|off|compare|record|level|-] [app]");
        return 1;
    }
    const juce::ScopedJuceInitialiser_GUI juceInit;
    using namespace julienne::tahdistin;
    auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    auto range = [&] (int i) { const juce::String t = argc > i ? argv[i] : ""; return std::pair (t.upToFirstOccurrenceOf ("-", false, false).getDoubleValue(), t.fromFirstOccurrenceOf ("-", false, false).getDoubleValue()); };

    const juce::String mode = argc > 7 ? argv[7] : "";          // loaded: as it came in; off: detected, not quantized
    Session session;
    if (argc > 4)
        session.setSongBpm (std::atof (argv[4]));
    if (argc > 2 && *argv[2] != 0)
    {
        session.load (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
        auto settle = [&]
        {
            while (session.isWorking())
                pump (10);
            pump (30);
        };
        settle();
        if (mode != "loaded")
        {
            session.detect();
            settle();
            session.quantize (mode != "off");
            settle();
        }
    }
    HostTools tools;
    if (argc > 8 && juce::String (argv[8]) == "app")
    {
        tools.openSound = tools.watchInput = [] (bool) { return juce::String(); };
        tools.watchesInput = [] { return true; };
        tools.songTempo = [] (double) {};
    }
    Window window (session, tools);
    session.onChange = [&] { window.refresh(); };

    if (mode == "compare")
        session.setCompare (true);
    if (mode == "record")
    {
        session.record (true);
        std::vector<float> in (2 * 1470), out (in);
        for (int i = 0; i < 200; ++i)
        {
            std::fill (in.begin(), in.end(), i % 16 < 2 ? 0.7f : 0.0f);
            session.player.process (in.data(), out.data(), 1470, {});
            window.showPlaying();
        }
        pump (60);
    }
    if (mode == "level")
    {
        dynamic_cast<juce::Button&> (*window.findChildWithID ("level")).onClick();
        std::vector<float> in (2 * 1470), out (in);
        for (const float loud : { 0.45f, 0.2f })
        {
            std::fill (in.begin(), in.end(), loud);
            for (int i = 0; i < 12; ++i)
                session.player.process (in.data(), out.data(), 1470, {});
            window.showPlaying();
        }
    }
    pump (50);
    if (const auto [from, to] = range (5); to > from)
    {
        window.paper().zoom ((to - from) / (window.paper().timeAt ((float) window.paper().getWidth()) - window.paper().timeAt (0.0f)), 0.0f);
        window.paper().zoom (1.0, 0.0f);
    }
    if (const auto [from, to] = range (6); to > from)
        window.paper().select ({ session.toTake (from), session.toTake (to) });

    const juce::Image image = window.createComponentSnapshot (window.getLocalBounds(), true, argc > 3 ? (float) std::atof (argv[3]) : 1.0f);
    const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
