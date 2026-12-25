/*
  ==============================================================================
    Julienne - Screenshot.cpp

    julienne_screenshot out.png [loop.wav] [scale] [shapes]
  ==============================================================================
*/
#include "Window.h"

#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::puts ("julienne_screenshot out.png [loop.wav] [scale]");
        return 1;
    }
    const juce::ScopedJuceInitialiser_GUI juceInit;
    using namespace julienne;

    Session session;
    session.instrument.setTempo (128.0);
    if (argc > 2)
    {
        session.load (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
        while (session.isLoading())
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

        session.instrument.noteOn (firstSliceKey + 2, {}, false);
        float left[512] = {}, right[512] = {};
        for (int i = 0; i < 8; ++i)
            session.instrument.render (left, right, 512);
    }

    if (argc > 4)                                   // to see what working on slices looks like
    {
        session.setDecay (1, 0.25f);
        session.setAttack (3, 0.15f);
        session.setReverse (5, true);
        session.setAttackCurve (3, -0.6f);
        session.setAttack (7, 0.12f);
        session.setAttackCurve (7, 0.4f);
        session.setDecayCurve (7, -0.3f);
        session.setDecay (7, 0.3f);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    }

    HostTools tools;
    tools.dump = [] {};
    tools.dumpsByItself = [] { return true; };
    tools.setDumpsByItself = [] (bool) {};
    Window window (session, tools);
    window.showPlaying();
    if (argc > 4)
        window.select (7);
    window.showPlaying();

    const juce::Image image = window.createComponentSnapshot (window.getLocalBounds(), true, argc > 3 ? (float) std::atof (argv[3]) : 1.0f);
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
