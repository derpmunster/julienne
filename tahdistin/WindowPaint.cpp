// The window's places and pictures. What it does is in Window.cpp.
#include "PhoneFile.h"
#include "Window.h"

namespace julienne::tahdistin
{

namespace
{

constexpr int leftX = 40, rightX = 560, contentY = 558, bigY = 444, bigWidth = 251, rowY = 390;
constexpr int bigX (int i) { return 26 + 266 * i; }

} // namespace

void Window::layOut()
{
    const bool waiting = cancel.isVisible();
    load.setBounds (452, 22, 76, 40);
    record.setBounds (536, 22, waiting ? 112 : 100, 40);
    cancel.setBounds (656, 22, 92, 40);
    const int wide = juce::jlimit (88, 280, 36 + (int) std::ceil (CaseLook::widthOf (look.type (18.0f, true), undo.getButtonText())));
    undo.setBounds (1022 - wide, 22, wide, 40);
    redo.setBounds (1030, 22, 44, 40);

    trace.setBounds (20, 138, 1060, 244);
    wider.setBounds (930, 348, 38, 32);
    closer.setBounds (972, 348, 38, 32);
    everything.setBounds (1014, 348, 62, 32);

    play.setBounds (26, rowY, 96, 40);
    metronome.setBounds (130, rowY, 146, 40);
    before.setBounds (284, rowY, 108, 40);
    after.setBounds (392, rowY, 108, 40);
    trim.setBounds (508, rowY, 116, 40);
    findTakes.setBounds (632, rowY, 142, 40);
    purposeChip.setBounds (862, rowY, 212, 40);

    // What can be done with the selection stands on the paper, and only as long as there is one.
    const bool chosen = trace.selection().any() && isIdle() && session.isShown();
    selectionBar.setBounds (100, 292, 0, 48);
    int x = 112;
    for (const auto& [b, w] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &remove, 82 }, { &silence, 86 }, { &fadeIn, 88 }, { &fadeOut, 94 }, { &keep, 142 }, { &noiseHere, 168 }, { &leave, 160 } })
    {
        b->setBounds (x, 297, w, 38);
        b->setVisible (chosen);
        x += w + 6;
    }
    selectionBar.setBounds (100, 292, x + 6 - 100, 48);
    selectionBar.setVisible (chosen);

    juce::TextButton* const big[] { &clean, &find, &quantize, &send };
    for (int i = 0; i < 4; ++i)
        big[i]->setBounds (bigX (i), bigY, bigWidth, 56);
    if (host.isApp())                           // Save and Save As share the last place
    {
        send.setBounds (bigX (3), bigY, 119, 56);
        saveAs.setBounds (bigX (3) + 125, bigY, bigWidth - 125, 56);
    }
    cleanMore.setBounds (bigX (0) - 7, 506, bigWidth + 14, 24);
    quantizeMore.setBounds (bigX (2) - 7, 506, bigWidth + 14, 24);
    sendMore.setBounds (bigX (3) - 7, 506, bigWidth + 14, 24);
    bpm.setBounds (298, 503, 112, 29);
    tapButton.setBounds (468, 504, 70, 30);

    sound.setBounds (748, 722, 130, 34);
    level.setBounds (886, 722, 188, 34);
    withSong.setBounds (700, 724, 176, 30);
    startBar.setBounds (890, 722, 184, 32);
    showPanel();
}

void Window::showPanel()
{
    const auto place = [] (juce::Component& c, bool visible, int x, int y, int w, int h)
    {
        c.setVisible (visible);
        c.setBounds (x, y, w, h);
    };
    const int y = contentY;
    const bool detail = detailed();
    detailsButton.setButtonText (juce::String ("Details ") + juce::String::charToString (detail ? 0x25c2 : 0x25b8));
    place (detailsButton, panel != Panel::purposes && panel != Panel::save && panel != Panel::takes, 960, 682, 106, 24);

    const bool asks = panel == Panel::purposes;
    for (int i = 0; i < (int) purposes.size(); ++i)
        place (purposes[(size_t) i], asks, leftX + i * 256, y + 34, 246, 62);
    place (same, asks, leftX, y + 106, 430, 40);
    place (own, asks, leftX + 442, y + 106, 150, 40);
    if (! asks)
        ownName.setVisible (false);
    ownName.setBounds (leftX + 610, y + 110, 404, 32);

    const bool cleans = panel == Panel::clean;
    place (noise, cleans, leftX, y, 230, 44);
    place (clicks, cleans, leftX + 250, y, 230, 44);
    place (peaks, cleans, leftX, y + 64, 230, 44);
    place (ends, cleans, leftX + 250, y + 70, 230, 30);
    place (fromRecording, cleans && detail, rightX + 230, y - 4, 145, 38);
    place (fromSelection, cleans && detail, rightX + 375, y - 4, 125, 38);

    const bool finds = panel == Panel::find;
    for (int i = 0; i < (int) counts.size(); ++i)
        place (counts[(size_t) i], finds && counts[(size_t) i].isEnabled(), leftX + (i % 3) * 166, y + 30 + (i / 3) * 56, 158, 48);
    place (inBar, finds, rightX, y, 200, 36);
    place (earlier, finds, rightX + 216, y, 140, 38);
    place (later, finds, rightX + 364, y, 140, 38);
    place (songTempo, finds && detail, rightX, y + 52, 200, 36);
    place (exactly, finds && detail, rightX + 216, y + 58, 240, 28);

    const bool paces = panel == Panel::quantize;
    place (feel, paces, leftX + 80, y, 200, 38);
    place (grid, paces, leftX + 280, y, 200, 38);
    place (timing, paces, leftX, y + 58, 230, 44);
    place (loudness, paces, leftX + 250, y + 58, 230, 44);
    for (int i = 0; i < 4; ++i)
        place (gridSteps[(size_t) i], paces && detail, rightX + 60 + i * 110, y, 110, 38);

    const bool chooses = panel == Panel::takes;
    int many = 0;
    for (const auto& b : takeButtons)
        many += b.isEnabled();
    const int inRow = many > 28 ? 10 : 7, step = 490 / inRow;
    for (int i = 0; i < (int) takeButtons.size(); ++i)
        place (takeButtons[(size_t) i], chooses && i < many, leftX + (i % inRow) * step, y - 4 + (i / inRow) * 38, step - 5, 34);
    place (keepOne, chooses, rightX, y + 66, 236, 42);
    place (keepAtOnce, chooses, rightX + 256, y + 72, 244, 30);
    place (pause, chooses, rightX, y + 114, 280, 34);

    const bool keeps = panel == Panel::save, app = host.isApp();
    place (wav, keeps && app && canWriteMp3(), leftX + 90, y, 125, 38);
    place (mp3, keeps && app && canWriteMp3(), leftX + 215, y, 125, 38);
    place (showFile, keeps && app && isSaved(), rightX, y + 72, 180, 42);
    place (withSongInstead, keeps && ! app, leftX, y + 70, 250, 42);
}

void Window::Backing::paint (juce::Graphics& g)
{
    g.setColour (ink::panel.withAlpha (0.94f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 24.0f);
    g.setColour (ink::pace);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 23.0f, 2.0f);
}

//==============================================================================
void Window::paint (juce::Graphics& g)
{
    // The case fills the window, with its header on top.
    g.setGradientFill (juce::ColourGradient::vertical (ink::titanium.brighter (0.25f), 84.0f, ink::titanium.darker (0.04f), (float) height));
    g.fillAll();
    g.setColour (ink::resin);
    g.fillRect (0, 0, width, 84);
    g.setColour (ink::edge);
    g.fillRect (0.0f, 83.0f, (float) width, 1.5f);

    // Two leads come in from the side: what enters, and what goes out.
    for (int i = 0; i < 2; ++i)
    {
        const float y = 18.0f + 26.0f * (float) i;
        const float full = i == 0 ? shownLevel : played ? 1.0f : 0.0f;
        g.setColour (ink::bore);
        g.fillRoundedRectangle (-8.0f, y, 104.0f, 18.0f, 4.0f);
        g.setColour (i == 0 && shownLevel >= 0.995f ? ink::record : ink::paper);
        if (full > 0.02f)
            g.fillRoundedRectangle (8.0f, y + 5.0f, 82.0f * full, 8.0f, 3.0f);
        if (const float held = i == 0 ? std::sqrt (juce::jmin (1.0f, loudest)) : 0.0f; held > 0.02f)       // how far it came
        {
            g.setColour (loudest >= 0.99f ? ink::record : ink::paper);
            g.fillRect (8.0f + 82.0f * held - 2.0f, y + 3.0f, 2.5f, 12.0f);
        }
        g.setColour (ink::text);
        g.setFont (look.type (16.0f, true));
        g.drawText (i == 0 ? "IN" : "OUT", juce::Rectangle<float> (104.0f, y - 1.0f, 44.0f, 20.0f), juce::Justification::centredLeft);
    }

    // Whose take this is.
    g.setColour (ink::text);
    if (const auto s = session.source())
    {
        g.setFont (look.type (22.0f, true));
        g.drawText (s->name, 160, 13, 280, 30, juce::Justification::centredLeft);
        const int seconds = juce::roundToInt (session.cuts().length() / s->audio->sampleRate);
        g.setColour (ink::quiet);
        g.setFont (look.type (16.0f));
        g.drawText (juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2) + (s->audio->channels == 1 ? ", mono." : ", stereo.") + " Your recording is safe.", 160, 43, 288, 22, juce::Justification::centredLeft);
    }
    else
    {
        g.setFont (look.type (30.0f, true));
        g.drawText ("Tahdistin", 160, 22, 200, 40, juce::Justification::centredLeft);
        g.strokePath (heartbeat ({ 316.0f, 24.0f, 96.0f, 36.0f }), juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));
    }

    // What came of the last press.
    const auto line = answerLine();
    const bool isWrong = isBad();
    g.setColour (ink::paper);
    g.fillRect (line);
    g.setColour (isWrong ? ink::record : ink::pace);
    g.fillRect (line.withTop (line.getBottom() - 2));
    const juce::String text = answer();
    float size = 20.0f;
    while (size > 16.0f && CaseLook::widthOf (look.type (size, true), text) > (float) line.getWidth() - 28.0f)
        size -= 1.0f;
    g.setColour (isWrong ? ink::record.darker (0.35f) : ink::text);
    g.setFont (look.type (size, true));
    g.drawFittedText (text, line.reduced (14, 0).withTrimmedBottom (2), juce::Justification::centredLeft, size > 16.0f ? 1 : 2, 1.0f);

    // The tempo, on a line to write on.
    g.setColour (bpm.isEnabled() ? ink::etched : ink::dashes);
    g.fillRect (298, 532, 158, 2);
    if (bpm.getText().isEmpty() && ! bpm.isBeingEdited())
    {
        g.setColour (bpm.isEnabled() ? ink::quiet : ink::faint);
        g.setFont (look.type (16.0f));
        g.drawText ("Type the tempo", 298, 504, 158, 28, juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (ink::quiet);
        g.setFont (look.type (16.0f));
        g.drawText ("BPM", 410, 504, 46, 28, juce::Justification::centredRight);
    }

    paintPanel (g);

    g.setColour (ink::quiet);
    g.setFont (look.type (16.0f));
    g.drawFittedText (explanation(), hintLine(), juce::Justification::centredLeft, 1, 0.9f);
}

void Window::paintPanel (juce::Graphics& g)
{
    // It belongs to the button that it points at.
    const auto area = panelArea().toFloat().reduced (0.75f);
    juce::Path shape;
    shape.addRoundedRectangle (area, 14.0f);
    if (panel != Panel::purposes && panel != Panel::takes)
    {
        const float x = (float) bigX ((int) panel - 1) + 0.5f * (float) bigWidth;
        juce::Path pointer;
        pointer.addTriangle (x - 12.0f, area.getY() + 1.0f, x + 12.0f, area.getY() + 1.0f, x, area.getY() - 11.0f);
        g.setColour (ink::panel);
        g.fillPath (shape);
        g.setColour (ink::dashes);
        g.strokePath (shape, juce::PathStrokeType (1.5f));
        g.setColour (ink::panel);
        g.fillPath (pointer);
        g.fillRect (x - 11.0f, area.getY() - 1.0f, 22.0f, 4.0f);
        g.setColour (ink::dashes);
        g.drawLine (x - 12.0f, area.getY(), x, area.getY() - 11.0f, 1.5f);
        g.drawLine (x, area.getY() - 11.0f, x + 12.0f, area.getY(), 1.5f);
        g.fillRect (540, contentY, 1, 144);
    }
    else
    {
        g.setColour (ink::panel);
        g.fillPath (shape);
        g.setColour (ink::dashes);
        g.strokePath (shape, juce::PathStrokeType (1.5f));
        if (panel == Panel::takes)
            g.fillRect (540, contentY, 1, 144);
    }

    const int y = contentY;
    const auto say = [&] (const juce::String& text, int x, int top, int wide, float size = 16.0f, bool strong = false)
    {
        g.setColour (strong || size > 17.0f ? ink::text : ink::quiet);
        const juce::Font f = look.type (size, strong);
        g.setFont (f);
        g.drawMultiLineText (text, x, top + juce::roundToInt (0.95f * size), wide, juce::Justification::left, 0.12f * size);
    };

    switch (panel)
    {
        case Panel::purposes:
            say (session.source() == nullptr ? "First, get a recording in. Then this place asks what it is for." : "What is this recording for?", leftX, y, 900, 20.0f, true);
            if (session.source() != nullptr && ! ownName.isVisible())
                say ("Or go straight to any of the four buttons.", leftX + 610, y + 117, 410);
            break;

        case Panel::clean:
            say ("Too much noise removal dulls the pick. Turn it down by ear.", leftX, y + 124, 490);
            if (! detailed())
                say ("Clean works on what you hear. The recording itself never changes, and Undo takes any of this back.", rightX, y, 490, 18.0f);
            else
            {
                say ("Noise is measured from", rightX, y + 6, 224, 18.0f);
                say ("Click a number to type it exactly. Double-click an amount to put it back. Keys: C cleans, E trims the ends.", rightX, y + 56, 490);
            }
            break;

        case Panel::find:
            if (isCounted() && counts[0].isVisible())
                say ("Which one fits your playing? Press to hear it.", leftX, y - 2, 490, 18.0f, true);
            else
                say (session.isWorking() ? "Listening for the beat." : session.isDetected() ? "No clear beat was found. Type the tempo above, or press Tap four times in time with your playing."
                                                                                          : "Press Find the beat, type the tempo above, or tap it.", leftX, y, 480, 18.0f);
            if (! detailed())
                say ("If the click fits but the strong beat is somewhere else, move beat 1 until it sounds right.", rightX, y + 56, 440);
            else
                say ("Keys: F finds, T taps, 1 to 6 pick a count, [ and ] move beat 1.", rightX, y + 104, 490);
            break;

        case Panel::quantize:
            say ("Aim for", leftX, y + 8, 80, 18.0f);
            say ("0 is as you played it. Press Before to compare.", leftX, y + 124, 480);
            if (! detailed())
                say ("My usual feel moves strums to where you usually play them. The grid puts them exactly on the beat.", rightX, y, 470, 18.0f);
            else
            {
                say ("Grid", rightX, y + 8, 60, 18.0f);
                double left = 0.0;
                const auto parts = session.leftAsPlayed();
                if (session.source() != nullptr)
                    for (const Selection& s : parts)
                        left += (s.to - s.from) / session.source()->audio->sampleRate;
                say (parts.empty() ? juce::String ("Left as played: nothing. Select a part on the paper and press Leave as played.")
                                   : "Left as played: " + juce::String (parts.size()) + (parts.size() == 1 ? " part, " : " parts, ") + juce::String (left, 1) + " s. Select one and press Leave as played to quantize it again.",
                     rightX, y + 56, 470, 18.0f);
                say ("Click a number to type it. Key: Q", rightX, y + 124, 380);
            }
            break;

        case Panel::takes:
        {
            const FoundTakes* const found = session.takes();
            if (found == nullptr)
                say (session.isWorking() && session.looksForTakes() ? "Looking for the takes." : "Press Find takes to see where each take is.", leftX, y, 480, 18.0f);
            else if (found->parts.size() < 2)
                say ("There is only one take here, or the pauses between them are shorter than expected.", leftX, y, 480, 18.0f);
            if (found != nullptr && take >= 0 && take < (int) found->parts.size() && found->parts.size() > 1)
            {
                const guitar::FoundTake& t = found->takes.all[(size_t) take];
                const int seconds = juce::roundToInt (t.to - t.from);
                say ("Take " + juce::String (take + 1) + ", " + juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2), rightX, y - 4, 500, 20.0f, true);
                say (aboutTake(), rightX, y + 22, 500);
            }
            if (found != nullptr)
                say ("Found with " + juce::String (found->takes.pause, 1) + " s.", rightX + 296, y + 122, 200);
            break;
        }

        case Panel::save:
            if (host.isApp())
            {
                if (canWriteMp3())
                {
                    say ("Kind", leftX, y + 8, 90, 18.0f);
                    say (juce::String ("MP3 is small enough to send. WAV keeps every detail.") + (isSaved() ? " The other kind is saved beside this one when you press it." : ""), leftX, y + 56, 470);
                }
                else
                    say ("It is saved as a WAV, which keeps every detail. Your recording stays as it is.", leftX, y, 470, 18.0f);
                const juce::File folder = isSaved() ? file.getParentDirectory() : session.savedAs() != juce::File() ? session.savedAs().getParentDirectory() : Session::standardFolder();
                say (folder == Session::standardFolder() ? juce::String ("In Documents, in the folder Tahdistin") : "In the folder " + folder.getFileName(), rightX, y, 500, 20.0f, true);
                say (isSaved() ? file.getFileName() + ", " + juce::File::descriptionOfSizeInBytes (file.getSize()) : session.savedAs() != juce::File() ? "Save puts your changes into " + session.savedAs().getFileName() + ". Save As makes another file."
                                    : juce::String ("Press Save, or Save As to choose the name and the place."), rightX, y + 34, 500);
            }
            else
            {
                say ("The clip is " + (session.isQuantized() ? "quantized at " + juce::String (juce::roundToInt (100.0f * session.get (settingTiming))) + " %" : juce::String ("as you hear it now")) + " all the way through. To automate it, turn Play with song back on instead.", leftX, y, 480);
                say (session.source() == nullptr ? juce::String() : session.source()->name, rightX, y, 500, 20.0f, true);
                say ((isSaved() ? "On the Playlist at bar " : "It belongs at bar ") + juce::String (session.startBar()) + ".", rightX, y + 34, 500);
                say ("Another take plays with the song again by itself.", rightX, y + 62, 500);
            }
            break;
    }
}

void Window::paintOverChildren (juce::Graphics& g)
{
    if (dropping)
    {
        g.setColour (ink::pace);
        g.drawRect (trace.getBounds(), 4);
    }
}

void Window::resized() { layOut(); }

} // namespace julienne::tahdistin
