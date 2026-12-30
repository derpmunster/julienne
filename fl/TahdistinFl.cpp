/*
  ==============================================================================
    Tahdistin - TahdistinFl.cpp

    The native FL Studio version, an effect. While the song plays it asks FL where
    the song is at every block, and puts the take there in place of the mixer
    track's sound.
  ==============================================================================
*/
#include "../tahdistin/Window.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmsystem.h>
 #include <mmreg.h>
#endif
#include "fp_plugclass.h"

#include <cstring>

namespace
{

using namespace julienne::tahdistin;

constexpr int flScale = 65536;                      // FL's integer parameter range (FromMIDI_Max)
constexpr std::int32_t maxStateBytes = 512 << 20;

/** FL's text buffers are 8-bit and 256 bytes long. */
void copyText (const juce::String& s, char* dest) { s.copyToUTF8 (dest, 256); }

juce::String fromFl (const char* text)
{
    if (juce::CharPointer_UTF8::isValidString (text, (int) std::strlen (text)))
        return juce::String::fromUTF8 (text);
   #ifdef _WIN32
    wchar_t wide[1024] = {};                        // from an FL that still speaks the system's code page
    MultiByteToWideChar (CP_ACP, 0, text, -1, wide, 1023);
    return juce::String (wide);
   #else
    return juce::String (text);
   #endif
}

/** A file's path in plain letters, so that it doesn't matter how FL reads it. */
juce::String plainPath (const juce::File& file)
{
    juce::String path = file.getFullPathName();
   #ifdef _WIN32
    if (path.toRawUTF8() != nullptr && (size_t) path.length() != path.getNumBytesAsUTF8())
    {
        wchar_t brief[1024] = {};
        if (const DWORD n = GetShortPathNameW (path.toWideCharPointer(), brief, 1023); n > 0 && n < 1023)
            path = juce::String (brief);
    }
   #endif
    return path;
}

class TahdistinFl final : public TFruityPlug,
                          private juce::Timer
{
public:
    TahdistinFl (TFruityPlugHost* h, TPluginTag tag) : fl (h)
    {
        // Shared by all instances, and must outlive them.
        static TFruityPlugInfo info {};
        static char name[] = "Tahdistin";
        info.SDKVersion = CurrentSDKVersion;
        info.LongName = info.ShortName = name;
        info.Flags = FPF_Type_Effect | FPF_CantSmartDisable;       // it plays although nothing comes in
        info.NumParams = settingCount;

        HostTag = tag;
        Info = &info;

        for (int p = 0; p < settingCount; ++p)
            reported[p] = valueOf (p);
        session.onChange = [this] { if (window != nullptr) window->refresh(); };
        session.onEdit = [this] { tell (FHD_SetDirty, 0, 0); report(); };

        tell (FHD_SetThreadSafe, 0, 1);             // instances share nothing, so FL may render them in parallel
        startTimer (50);
    }

    ~TahdistinFl() override { closeEditor(); }

    //==============================================================================
    // Calls from FL
    intptr_t _stdcall Dispatcher (intptr_t id, intptr_t, intptr_t value) override
    {
        switch (id)
        {
            case FPD_ShowEditor:
                if (value != 0) openEditor ((void*) value); else closeEditor();
                break;

            case FPD_SetSampleRate:
                if (value > 0)
                    session.player.setSampleRate ((double) value);
                break;

            case FPD_SetPlaying:                    // this and the next two may come from the mixer
                playing = value != 0;
                if (value == 0)
                    session.player.stop();          // FL's Stop also ends listening in the window
                break;

            case FPD_ProcessMode:
                rendering = (value & PM_IsRendering) != 0;
                break;

            case FPD_SetTimeSig:
                if (const auto* sig = (const TTimeSigInfo*) value; sig != nullptr && sig->PPQ > 0 && sig->StepsPerBeat > 0)
                {
                    ticksPerBeat = sig->PPQ;
                    session.setSongBeatsInBar ((double) sig->StepsPerBar / sig->StepsPerBeat);
                }
                break;

            case FPD_LoadFile:
                if (value != 0)
                    session.load (juce::File (fromFl ((const char*) value)));
                break;

            default: break;
        }
        return 0;
    }

    void _stdcall Idle_Public() override {}

    void _stdcall SaveRestoreState (IStream* stream, BOOL save) override
    {
        if (save)
        {
            juce::MemoryBlock data;
            session.save (data);
            const auto size = (std::int32_t) data.getSize();
            ULONG done = 0;
            stream->Write (&size, sizeof (size), &done);
            stream->Write (data.getData(), (ULONG) size, &done);
            return;
        }

        std::int32_t size = 0;
        if (! readAll (stream, &size, sizeof (size)) || size <= 0 || size > maxStateBytes)
            return;
        juce::MemoryBlock data ((size_t) size);
        if (! readAll (stream, data.getData(), (ULONG) size))
            return;
        session.restore (data.getData(), data.getSize());
        for (int p = 0; p < settingCount; ++p)
            reported[p] = valueOf (p);
    }

    void _stdcall GetName (int section, int index, int value, char* name) override
    {
        if (name == nullptr)
            return;
        name[0] = 0;
        if (section == FPN_Param && isParam (index))
            copyText (paramNames[index], name);
        else if (section == FPN_ParamValue && isParam (index))
            copyText (textOf (index, value), name);
    }

    int _stdcall ProcessEvent (int id, int value, int) override
    {
        if (id == FPE_Tempo)                        // may come from the mixer
        {
            float bpm = 0.0f;
            std::memcpy (&bpm, &value, sizeof (bpm));
            if (bpm > 1.0f && bpm < 1000.0f)
                session.setSongBpm (std::round (bpm * 1000.0) / 1000.0);        // 110.1 is 110.0999985 as a float
        }
        return 0;
    }

    int _stdcall ProcessParam (int index, int value, int flags) override
    {
        if (! isParam (index))
            return 0;
        if ((flags & REC_UpdateValue) != 0)
        {
            const bool cleaning = index == settingNoise || index == settingClicks || index == settingPeaks;
            if (cleaning && value > 0 && value != valueOf (index))
                session.set (settingClean, 1.0f);                               // whoever automates an amount wants to hear it
            session.set ((Setting) index, (float) value / (float) flScale);     // the timer sees to the rest
            reported[index] = valueOf (index);
        }
        else if ((flags & REC_GetValue) != 0)
            value = valueOf (index);
        if ((flags & REC_ShowHint) != 0)
            hint (index);
        return value;
    }

    void _stdcall Eff_Render (PWAV32FS source, PWAV32FS dest, int length) override
    {
        if (rendering)
            session.waitUntilReady();               // into a file: nobody hears the wait, but everybody would hear a gap
        SongTime now;
        now.playing = playing;
        now.bpm = session.songBpm() > 0.0 ? session.songBpm() : 120.0;
        now.beat = now.playing ? songBeat() : 0.0;
        session.player.process (reinterpret_cast<const float*> (source), reinterpret_cast<float*> (dest), length, now);
    }

    // Not used by an effect.
    void _stdcall Gen_Render (PWAV32FS, int&) override {}
    TVoiceHandle _stdcall TriggerVoice (PVoiceParams, intptr_t) override { return FVH_Null; }
    void _stdcall Voice_Release (TVoiceHandle) override {}
    void _stdcall Voice_Kill (TVoiceHandle) override {}
    int _stdcall Voice_ProcessEvent (TVoiceHandle, int, int, int) override { return 0; }
    int _stdcall Voice_Render (TVoiceHandle, PWAV32FS, int&) override { return FVR_NoMoreData; }
    void _stdcall NewTick() override {}
    void _stdcall MIDITick() override {}
    void _stdcall MIDIIn (int&) override {}
    void _stdcall MsgIn (intptr_t) override {}
    int _stdcall OutputVoice_ProcessEvent (TOutVoiceHandle, int, int, int) override { return 0; }
    void _stdcall OutputVoice_Kill (TVoiceHandle) override {}

private:
    /** FL tells it in two ways, beats and ticks. They have to agree, or the one that makes sense counts. */
    double songBeat()
    {
        TFPTime time {};
        fl->Dispatcher (HostTag, FHD_GetMixingTime, 0, (intptr_t) &time);
        const double beats = time.t, ticks = fl->GetSongMixingTime_A() / ticksPerBeat;
        const bool agree = std::abs (beats - ticks) < 0.05 + 0.001 * std::abs (ticks);
        return agree || ticks <= 0.0 || ! std::isfinite (ticks) ? beats : ticks;
    }

    void timerCallback() override { session.catchUp(); }

    //==============================================================================
    void openEditor (void* parent)
    {
        closeEditor();
        HostTools tools;
        tools.toPlaylist = [this] (const juce::File& file)
        {
            const juce::String path = plainPath (file);
            tell (FHD_LoadAudioClip, 0, (intptr_t) path.toRawUTF8());
            return true;
        };
        tools.menu = [this] (Setting s, juce::Component& owner) { showMenu (s, owner); };

        tools.preferences = Preferences::standardFile();

        window = std::make_unique<Window> (session, std::move (tools));
        window->onSetting = [this] (Setting) { report(); };
        if (const auto* const display = displayOf (parent))
            window->fitInto (display->userBounds.reduced (8.0f, 0.0f).withTrimmedTop (56.0f));     // FL's frame and title around it
        window->setTopLeftPosition (0, 0);
        window->addToDesktop (0, parent);
        window->setVisible (true);
        EditorHandle = (decltype (EditorHandle)) window->getWindowHandle();
    }

    /** The screen that FL shows it on. */
    static const juce::Displays::Display* displayOf ([[maybe_unused]] void* parent)
    {
        const juce::Displays& all = juce::Desktop::getInstance().getDisplays();
       #if JUCE_WINDOWS
        if (RECT r {}; GetWindowRect ((HWND) parent, &r))
            if (const auto* const there = all.getDisplayForPoint (juce::Point<int> ((int) r.left, (int) r.top), true))
                return there;
       #endif
        return all.getPrimaryDisplay();
    }

    void closeEditor()
    {
        if (window != nullptr)
        {
            juce::PopupMenu::dismissAllActiveMenus();
            window.reset();
        }
        EditorHandle = {};
    }

    /** FL's own entries: automation clip, link to controller, ... */
    void showMenu (int param, juce::Component& owner)
    {
        juce::PopupMenu menu;
        for (int n = 0; n < 100; ++n)
        {
            const auto* e = (const TParamMenuEntry*) tell (FHD_GetParamMenuEntry, param, n);
            if (e == nullptr || e->Name == nullptr)
                break;
            const juce::String text = fromFl (e->Name);
            if (text == "-")
                menu.addSeparator();
            else
                menu.addItem (text, (e->Flags & FHP_Disabled) == 0, (e->Flags & FHP_Checked) != 0,
                              [this, param, n] { tell (FHD_ParamMenu, param, n); });
        }
        // The menu goes away with the window, and so never outlives us.
        menu.setLookAndFeel (&owner.getLookAndFeel());
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (owner));
    }

    //==============================================================================
    static constexpr const char* paramNames[] { "Quantize", "Timing", "Loudness", "Exactly on the grid", "Noise", "Crackle", "Loud spikes", "Play with song", "Clean" };
    static_assert (std::size (paramNames) == settingCount);
    static bool isParam (int index) { return index >= 0 && index < settingCount; }
    static bool isSwitch (int index) { return index == settingOn || index == settingExtreme || index == settingWithSong || index == settingClean; }

    int valueOf (int param) const { return juce::roundToInt ((float) flScale * session.get ((Setting) param)); }

    static juce::String textOf (int param, int value)
    {
        if (isSwitch (param))
            return value >= flScale / 2 ? "On" : "Off";
        return juce::String (juce::roundToInt (value * 100.0 / flScale)) + " %";
    }

    /** Tells FL what was changed in the window. */
    void report()
    {
        for (int p = 0; p < settingCount; ++p)
            if (const int now = valueOf (p); now != reported[p])
            {
                reported[p] = now;
                fl->OnParamChanged (HostTag, p, now);
                hint (p);
            }
    }

    void hint (int param)
    {
        char text[256];
        copyText (juce::String (paramNames[param]) + ": " + textOf (param, valueOf (param)), text);
        fl->OnHint (HostTag, text);
    }

    intptr_t tell (intptr_t id, intptr_t index, intptr_t value) const { return fl->Dispatcher (HostTag, id, index, value); }

    static bool readAll (IStream* stream, void* dest, ULONG size)
    {
        auto* d = static_cast<char*> (dest);
        while (size > 0)
        {
            ULONG n = 0;
            if (stream->Read (d, size, &n) < 0 || n == 0)
                return false;
            d += n;
            size -= n;
        }
        return true;
    }

    juce::ScopedJuceInitialiser_GUI juceInit;       // first: everything below needs JUCE running
    TFruityPlugHost* fl;
    Session session;
    std::atomic<bool> playing { false }, rendering { false };
    std::atomic<int> ticksPerBeat { 96 };
    std::atomic<int> reported[settingCount] {};
    std::unique_ptr<Window> window;
};

} // namespace

#ifdef _WIN32
extern "C" __declspec (dllexport) TFruityPlug* _stdcall CreatePlugInstance (TFruityPlugHost* host, TPluginTag tag)
{
    return new TahdistinFl (host, tag);
}

BOOL WINAPI DllMain (HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
        juce::Process::setCurrentModuleInstanceHandle (instance);
    return TRUE;
}
#else
extern "C" __attribute__ ((visibility ("default"))) TFruityPlug* CreatePlugInstance (TFruityPlugHost* host, TPluginTag tag)
{
    return new TahdistinFl (host, tag);
}
#endif
