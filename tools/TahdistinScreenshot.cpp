/*
  ==============================================================================
    Tahdistin - TahdistinScreenshot.cpp

    Presses the window's buttons one after another and takes pictures of it.

    tahdistin_screenshot app|fl scale step...

      song=110        the song's tempo           load=take.wav     as a file
      record=take.wav[@beat]                     as a recording that begins on that beat of the song
      wait            until nothing is worked on
      press=clean     a button by its id         count=2           the second count
      type=110        the tempo                  turn=timing:50    an amount
      select=1.5-4    seconds of what is heard   view=0-12         the part of the paper that is seen
      arm             the recording waits for the song
      shot=out.png
  ==============================================================================
*/
#include "../tahdistin/Window.h"

#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 4)
    {
        std::puts ("tahdistin_screenshot app|fl scale step...   The steps are explained in tools/TahdistinScreenshot.cpp.");
        return 1;
    }
    const juce::ScopedJuceInitialiser_GUI juceInit;
    using namespace julienne::tahdistin;
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const auto here = [] (const juce::String& name) { return juce::File::getCurrentWorkingDirectory().getChildFile (name); };

    Session session;
    HostTools tools;
    if (juce::String (argv[1]) == "app")
    {
        tools.openSound = tools.watchInput = [] (bool) { return juce::String(); };
        tools.watchesInput = [] { return true; };
        tools.chooseSound = [] (juce::Component&) {};
        tools.songTempo = [] (double) {};
    }
    else
        tools.toPlaylist = [] (const juce::File&) { return true; };
    Window window (session, tools);
    session.onChange = [&] { window.refresh(); };
    const auto wait = [&]
    {
        do pump (20); while (session.isWorking());
        pump (60);
    };
    const auto press = [&] (juce::Component* c)
    {
        auto* const b = dynamic_cast<juce::Button*> (c);
        if (b == nullptr || ! b->isEnabled() || ! b->isVisible())
            return false;
        b->onClick();
        return true;
    };

    for (int i = 3; i < argc; ++i)
    {
        const juce::String step = juce::String::fromUTF8 (argv[i]), what = step.upToFirstOccurrenceOf ("=", false, false), with = step.fromFirstOccurrenceOf ("=", false, false);
        const auto range = std::pair (with.upToFirstOccurrenceOf ("-", false, false).getDoubleValue(), with.fromFirstOccurrenceOf ("-", false, false).getDoubleValue());
        bool good = true;
        if (what == "song")
            session.setSongBpm (with.getDoubleValue());
        else if (what == "load")
            session.load (here (with));
        else if (what == "record")
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (here (with.upToFirstOccurrenceOf ("@", false, false))));
            good = reader != nullptr;
            if (good)
            {
                juce::AudioBuffer<float> all (2, (int) reader->lengthInSamples);
                reader->read (&all, 0, all.getNumSamples(), 0, true, true);
                session.player.setSampleRate (reader->sampleRate);
                session.record (! with.contains ("@"));
                std::vector<float> in (1024), out (1024);
                SongTime time { true, with.fromFirstOccurrenceOf ("@", false, false).getDoubleValue(), juce::jmax (30.0, session.songBpm()) };
                for (int at = 0; at + 512 <= all.getNumSamples(); at += 512)
                {
                    for (int n = 0; n < 512; ++n)
                        for (int c = 0; c < 2; ++c)
                            in[(size_t) (2 * n + c)] = all.getSample (c, at + n);
                    session.player.process (in.data(), out.data(), 512, time);
                    time.beat += 512 / reader->sampleRate * time.bpm / 60.0;
                    if (at % 51200 == 0)
                        pump (5);
                }
                session.stopRecording();
                session.waitUntilLoaded();
            }
        }
        else if (what == "arm")
            session.record (false);
        else if (what == "wait")
            wait();
        else if (what == "press")
            good = press (window.findChildWithID (with));
        else if (what == "count")
        {
            int n = with.getIntValue();
            good = false;
            for (auto* const c : window.getChildren())
                if (c->getComponentID() == "count" && --n == 0)
                    good = press (c);
        }
        else if (what == "type")
            dynamic_cast<juce::Label&> (*window.findChildWithID ("bpm")).setText (with, juce::sendNotificationSync);
        else if (what == "turn")
            dynamic_cast<juce::Slider&> (*window.findChildWithID (with.upToFirstOccurrenceOf (":", false, false))).setValue (with.fromFirstOccurrenceOf (":", false, false).getDoubleValue(), juce::sendNotificationSync);
        else if (what == "select")
            window.paper().select ({ session.toTake (range.first), session.toTake (range.second) });
        else if (what == "view")
            window.paper().show (range.first, range.second - range.first);
        else if (what == "shot")
        {
            pump (60);
            const juce::Image image = window.createComponentSnapshot (window.getLocalBounds(), true, (float) std::atof (argv[2]));
            const juce::File file = here (with);
            file.deleteFile();
            juce::FileOutputStream stream (file);
            good = stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream);
            std::printf ("%s: %s\n", with.toRawUTF8(), window.message().toRawUTF8());
        }
        else
            good = false;
        if (! good)
        {
            std::printf ("Can't do this step: %s\n", step.toRawUTF8());
            return 1;
        }
        window.refresh();
    }
    return 0;
}
