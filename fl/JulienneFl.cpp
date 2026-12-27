/*
  ==============================================================================
    Julienne - JulienneFl.cpp

    The native FL Studio version. FL keeps its own list of voices and calls us
    for each of them, so notes go straight to the instrument, with FL's per-note
    pitch, pan and volume, slides included.

    FL may call from its window thread and its mixer threads at the same time.
    The mixer never waits for anything here (see Instrument.h); the one thing
    that needs care is the memory with a voice's levels, which FL owns and frees
    after Voice_Kill.
  ==============================================================================
*/
#include "Window.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmsystem.h>
 #include <mmreg.h>
#endif
#include "fp_plugclass.h"

#include <cstddef>
#include <cstring>
#include <thread>

namespace
{

using namespace julienne;

constexpr int flScale = 65536;                      // FL's integer parameter range (FromMIDI_Max)
constexpr std::int32_t maxStateBytes = 64 << 20;
constexpr int longest = 512;                        // samples at a time
enum { paramPunch, paramTails, paramPitch, paramCount };        // projects remember these numbers: only ever add at the end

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

/** Settings that belong to the producer, not to a project. */
class Settings
{
public:
    bool dumpsByItself() { return file.getBoolValue ("dumpAfterFirstDrop", true); }
    void setDumpsByItself (bool on) { file.setValue ("dumpAfterFirstDrop", on); file.saveIfNeeded(); }

private:
    static juce::PropertiesFile::Options options()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Julienne";
        o.filenameSuffix = "settings";
        o.folderName = "Julienne";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }
    juce::PropertiesFile file { options() };
};

class JulienneFl final : public TFruityPlug
{
public:
    JulienneFl (TFruityPlugHost* h, TPluginTag tag) : fl (h)
    {
        // Shared by all instances, and must outlive them.
        static TFruityPlugInfo info {};
        static char name[] = "Julienne";
        info.SDKVersion = CurrentSDKVersion;
        info.LongName = info.ShortName = name;
        info.Flags = FPF_Type_FullGen;
        info.NumParams = paramCount;

        HostTag = tag;
        Info = &info;

        session.onChange = [this] { if (window != nullptr) window->refresh(); };
        session.onEdit = [this]
        {
            tell (FHD_SetDirty, 0, 0);
            countSlices();
            for (int p = 0; p < paramCount; ++p)
                if (const int now = valueOf (p); now != reported[p])
                {
                    reported[p] = now;
                    fl->OnParamChanged (HostTag, p, now);
                    hint (p);
                }
        };
        session.onLoaded = [this] (bool first) { if (first && settings.dumpsByItself()) dump(); };

        tell (FHD_SetThreadSafe, 0, 1);             // instances share nothing, so FL may render them in parallel
    }

    ~JulienneFl() override { closeEditor(); }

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
                    session.instrument.setSampleRate ((double) value);
                break;

            case FPD_Flush:
                session.instrument.silence();
                break;

            case FPD_SetTimeSig:
                if (const auto* sig = (const TTimeSigInfo*) value; sig != nullptr && sig->PPQ > 0)
                    ticksPerBeat = sig->PPQ;
                break;

            case FPD_LoadFile:                      // dropped on the channel's button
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
        for (int p = 0; p < paramCount; ++p)
            reported[p] = valueOf (p);
        countSlices();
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
        else if (section == FPN_Semitone)
        {
            const int slice = index - firstSliceKey;
            if (index == wholeLoopKey && sliceCount > 0)
                copyText ("Whole loop", name);
            else if (slice >= 0 && slice < sliceCount)
                copyText ("Slice " + juce::String (slice + 1), name);
        }
    }

    int _stdcall ProcessEvent (int id, int value, int) override
    {
        if (id == FPE_Tempo)                        // may come from the mixer
        {
            float bpm = 0.0f;
            std::memcpy (&bpm, &value, sizeof (bpm));
            session.instrument.setTempo (bpm);
        }
        return 0;
    }

    int _stdcall ProcessParam (int index, int value, int flags) override
    {
        if (! isParam (index))
            return 0;
        if ((flags & REC_UpdateValue) != 0)
        {
            // The window sees it by itself.
            if (index == paramPunch)
                session.instrument.setPunch ((float) value / (float) flScale);
            else if (index == paramTails)
                session.instrument.setTails ((float) value / (float) flScale);
            else
                session.instrument.setPitch (pitchAt (value));
            reported[index] = valueOf (index);
        }
        else if ((flags & REC_GetValue) != 0)
            value = valueOf (index);
        if ((flags & REC_ShowHint) != 0)
            hint (index);
        return value;
    }

    //==============================================================================
    TVoiceHandle _stdcall TriggerVoice (PVoiceParams p, intptr_t tag) override
    {
        const int key = keyOf (*p);
        const int handle = session.instrument.noteOn (key, levelsOf (p->FinalLevels, key), true);
        if (handle == Instrument::none)
            return FVH_Null;

        Voice& v = voiceOf (handle);
        v.key = key;
        v.tag = tag;
        v.returned = false;
        v.params = p;
        v.handle = handle;                          // last: from here on the mixer looks at the rest
        return handle + 1;                          // never 0
    }

    void _stdcall Voice_Release (TVoiceHandle h) override
    {
        if (h > 0)
            session.instrument.noteOff ((int) h - 1);
    }

    void _stdcall Voice_Kill (TVoiceHandle h) override
    {
        if (h <= 0)
            return;
        const int handle = (int) h - 1;
        Voice& v = voiceOf (handle);
        if (v.handle != handle)
            return;
        v.handle = Instrument::none;
        v.params = nullptr;
        // FL frees the levels when we return. If a mixer thread is reading them right now, that takes it
        // a few microseconds, and it is this thread that waits, not the mixer.
        while (reading)
            std::this_thread::yield();
        session.instrument.kill (handle);
    }

    void _stdcall Gen_Render (PWAV32FS dest, int& length) override
    {
        auto* out = reinterpret_cast<float*> (dest);
        for (int at = 0; at < length; at += longest)
        {
            const int n = std::min (longest, length - at);

            // Only copying, and no call to FL: its window thread may be waiting in Voice_Kill until this is over.
            int sounding = 0;
            reading = true;
            for (Voice& v : voices)
                if (const PVoiceParams p = v.params; p != nullptr)
                    heard[(size_t) sounding++] = { v.handle, v.key, p->FinalLevels };
            reading = false;
            for (int i = 0; i < sounding; ++i)
                session.instrument.setLevels (heard[(size_t) i].handle, levelsOf (heard[(size_t) i].levels, heard[(size_t) i].key));

            std::fill_n (left, n, 0.0f);
            std::fill_n (right, n, 0.0f);
            session.instrument.render (left, right, n);

            fl->LockMix_Shared_Old();               // FL asks for this: other channels may add to the same buffer
            for (int i = 0; i < n; ++i)
            {
                out[2 * (at + i)] += left[i];
                out[2 * (at + i) + 1] += right[i];
            }
            fl->UnlockMix_Shared_Old();

            for (Voice& v : voices)                 // sounds that have ended go back to FL, which calls Voice_Kill for them
                if (const int handle = v.handle; handle != Instrument::none && session.instrument.finished (handle) && ! v.returned.exchange (true))
                    fl->Voice_Kill (v.tag, 1);
        }
    }

    // Not used by a generator that mixes its voices itself.
    void _stdcall Eff_Render (PWAV32FS, PWAV32FS, int) override {}
    int _stdcall Voice_ProcessEvent (TVoiceHandle, int, int, int) override { return 0; }
    int _stdcall Voice_Render (TVoiceHandle, PWAV32FS, int&) override { return FVR_NoMoreData; }
    void _stdcall NewTick() override {}
    void _stdcall MIDITick() override {}
    void _stdcall MIDIIn (int&) override {}
    void _stdcall MsgIn (intptr_t) override {}
    int _stdcall OutputVoice_ProcessEvent (TOutVoiceHandle, int, int, int) override { return 0; }
    void _stdcall OutputVoice_Kill (TVoiceHandle) override {}

private:
    //==============================================================================
    /** FL's side of a note. Sits next to the instrument's slot with the same number. */
    struct Voice
    {
        std::atomic<int> handle { Instrument::none }, key { 0 };
        std::atomic<PVoiceParams> params { nullptr };
        std::atomic<intptr_t> tag { 0 };
        std::atomic<bool> returned { false };
    };

    Voice& voiceOf (int handle) { return voices[(size_t) (handle % Instrument::slots)]; }

    /** The MIDI key of a note. FinalLevels counts cents from C5, but includes the channel's pitch knob, which should bend
        a slice and not pick another one. InitLevels has the key alone, counted from MIDI note 0. Some channels are reported
        to count that from C5 as well, so the two are compared: the starting points are 60 semitones apart. */
    static int keyOf (const TVoiceParams& p)
    {
        const float own = p.InitLevels.Pitch, toPlay = p.FinalLevels.Pitch;
        const bool fromC5 = own - toPlay < 3000.0f;
        return (int) std::lround (own / 100.0f) + (fromC5 ? 60 : 0);
    }

    Levels levelsOf (const TLevelParams& p, int key)
    {
        Levels l;
        fl->ComputeLRVol (l.left, l.right, p.Pan, p.Vol);
        l.cents = p.Pitch - 100.0f * (float) (key - firstSliceKey);
        return l;
    }

    //==============================================================================
    void dump()
    {
        const auto loop = session.loop();
        if (loop == nullptr)
            return;
        const std::vector<PatternNote> pattern = patternOf (*loop);

        // One block with the notes right behind the header, as FL wants it.
        std::vector<char> block (offsetof (TNotesParams, NoteParams) + pattern.size() * sizeof (TNoteParams));
        auto* notes = reinterpret_cast<PNotesParams> (block.data());
        notes->Target = 1;                          // the Piano roll
        notes->Flags = 0;                           // adds to what is there: we can't see what that is
        notes->PatNum = notes->ChanNum = -1;        // this pattern, this channel
        notes->Count = (int) pattern.size();

        for (size_t i = 0; i < pattern.size(); ++i)
        {
            const int start = (int) std::lround (pattern[i].beat * ticksPerBeat);
            const int end = (int) std::lround ((pattern[i].beat + pattern[i].length) * ticksPerBeat);
            TNoteParams note {};
            note.Position = start;
            note.Length = std::max (1, end - start);
            // The C++ header calls this an int, but FL reads a float from 0 to 1, as its Delphi header says.
            // This is the volume of a note drawn by hand.
            const float volume = 100.0f / 128.0f;
            static_assert (sizeof (note.Vol) == sizeof (volume));
            std::memcpy (&note.Vol, &volume, sizeof (volume));
            note.Note = (short) pattern[i].key;
            std::memcpy (block.data() + offsetof (TNotesParams, NoteParams) + i * sizeof (TNoteParams), &note, sizeof (note));
        }
        tell (FHD_AddNotesToPR, 0, (intptr_t) notes);
    }

    //==============================================================================
    void openEditor (void* parent)
    {
        closeEditor();
        HostTools tools;
        tools.dump = [this] { dump(); };
        tools.dumpsByItself = [this] { return settings.dumpsByItself(); };
        tools.setDumpsByItself = [this] (bool on) { settings.setDumpsByItself (on); };
        tools.punchMenu = [this] (juce::Component& owner) { showMenu (paramPunch, owner); };
        tools.tailsMenu = [this] (juce::Component& owner) { showMenu (paramTails, owner); };
        tools.pitchMenu = [this] (juce::Component& owner) { showMenu (paramPitch, owner); };

        window = std::make_unique<Window> (session, std::move (tools));
        window->setTopLeftPosition (0, 0);
        window->addToDesktop (0, parent);
        window->setVisible (true);
        EditorHandle = (decltype (EditorHandle)) window->getWindowHandle();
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
    static constexpr const char* paramNames[] { "Punch", "Tails", "Pitch" };
    static bool isParam (int index) { return index >= 0 && index < paramCount; }

    /** The recorded pitch is in the middle of an automation clip. */
    static int pitchAt (int value) { return juce::roundToInt (value * 2.0 * Instrument::furthestPitch / flScale) - Instrument::furthestPitch; }

    int valueOf (int param) const
    {
        const Instrument& i = session.instrument;
        return juce::roundToInt (flScale * (param == paramPunch ? i.getPunch() : param == paramTails ? i.getTails()
                                                                : (float) (i.getPitch() + Instrument::furthestPitch) / (2.0f * Instrument::furthestPitch)));
    }

    static juce::String textOf (int param, int value)
    {
        if (param == paramPitch)
            return (pitchAt (value) > 0 ? "+" : "") + juce::String (pitchAt (value)) + " semitones";
        return juce::String (juce::roundToInt (value * 100.0 / flScale)) + " %";
    }

    /** The names of the keys follow the slices. FL may ask for them from the mixer, hence the copy. */
    void countSlices()
    {
        const auto l = session.loop();
        if (const int now = l != nullptr ? (int) l->slices.size() : 0; sliceCount.exchange (now) != now)
            tell (FHD_NamesChanged, 0, FPN_Semitone);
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
    Settings settings;
    Session session;

    std::array<Voice, Instrument::slots> voices;
    std::atomic<bool> reading { false };
    struct Heard { int handle, key; TLevelParams levels; };
    std::array<Heard, Instrument::slots> heard {};  // the mixer's
    float left[longest] = {}, right[longest] = {};
    int ticksPerBeat = 96;
    std::atomic<int> reported[paramCount] { flScale, 0, flScale / 2 }, sliceCount { 0 };

    std::unique_ptr<Window> window;
};

} // namespace

#ifdef _WIN32
extern "C" __declspec (dllexport) TFruityPlug* _stdcall CreatePlugInstance (TFruityPlugHost* host, TPluginTag tag)
{
    return new JulienneFl (host, tag);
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
    return new JulienneFl (host, tag);
}
#endif
