/*
  ==============================================================================
    Julienne - FlHost.cpp

    Stands in for FL Studio: creates the plugin, drops a loop on it, plays its
    pattern, changes the tempo, saves and opens a project, and opens the window.

    On Windows it loads the real DLL:  julienne_fl_host Julienne_x64.dll [picture.bmp]
    Elsewhere the same code is linked in, without the window.
  ==============================================================================
*/
#ifdef _WIN32
 #define NOMINMAX
 #include <windows.h>
 #include <objidl.h>
 #include <mmsystem.h>
 #include <mmreg.h>
 #include <shlobj.h>
#else
 #include <juce_events/juce_events.h>
#endif
#include "fp_plugclass.h"

#include "Check.h"
#include "TestSounds.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

using namespace julienne;
using namespace julienne::tests;

namespace
{

TFruityPlug* plug = nullptr;

//==============================================================================
/** FL's side: remembers what the plugin asks for, and frees a voice's levels when the plugin gives it back. */
struct Host final : TFruityPlugHost
{
    struct Note { TVoiceParams params; TVoiceHandle handle = FVH_Null; bool alive = false; };
    std::vector<std::unique_ptr<Note>> notes;
    std::recursive_mutex lock;                      // only for this list
    std::vector<TNoteParams> pianoRoll;
    int dumps = 0, dirty = 0, names = 0, mixLocks = 0, returned = 0;
    std::map<int, int> params;
    std::string hint;
    // FL counts a note's own pitch from MIDI note 0 and the pitch to play from C5. On some channels it counts both from C5.
    bool initFromC5 = false;
    float pitchKnob = 0.0f;                         // the channel's, in cents: only in the pitch to play

    intptr_t _stdcall Dispatcher (TPluginTag, intptr_t id, intptr_t index, intptr_t value) override
    {
        static TParamMenuEntry entry { (char*) "Create automation clip", 0 };
        switch (id)
        {
            case FHD_AddNotesToPR:
            {
                const auto* n = (const TNotesParams*) value;
                pianoRoll.assign (n->NoteParams, n->NoteParams + n->Count);
                ++dumps;
                check (n->Target == 1 && n->PatNum == -1 && n->ChanNum == -1 && (n->Flags & NPF_EmptyFirst) == 0, "Dump adds to this channel's Piano roll and deletes nothing");
                break;
            }
            case FHD_SetDirty: ++dirty; break;
            case FHD_NamesChanged: ++names; break;
            case FHD_GetParamMenuEntry: return value == 0 ? (intptr_t) &entry : 0;
            default: juce_ignore (index);
        }
        return 0;
    }
    static void juce_ignore (intptr_t) {}

    void _stdcall OnParamChanged (TPluginTag, int index, int value) override { params[index] = value; }
    void _stdcall OnHint (TPluginTag, char* text) override { hint = text; }
    void _stdcall Voice_Kill (intptr_t tag, BOOL killHandle) override
    {
        const std::lock_guard<std::recursive_mutex> guard (lock);
        ++returned;
        if (killHandle)
            end ((int) tag);
    }
    void _stdcall ComputeLRVol (float& l, float& r, float pan, float vol) override
    {
        l = vol * std::min (1.0f, 1.0f - pan);
        r = vol * std::min (1.0f, 1.0f + pan);
    }
    void _stdcall LockMix_Shared_Old() override { ++mixLocks; }
    void _stdcall UnlockMix_Shared_Old() override { --mixLocks; }

    int start (int key, float volume = 1.0f)
    {
        auto n = std::make_unique<Note>();
        const float cents = (float) (key - 60) * 100.0f;
        n->params.InitLevels = { 0.0f, volume, cents + (initFromC5 ? 0.0f : 6000.0f), 0.0f, 0.0f };
        n->params.FinalLevels = { 0.0f, volume, cents + pitchKnob, 0.0f, 0.0f };
        int tag;
        {
            const std::lock_guard<std::recursive_mutex> guard (lock);
            tag = (int) notes.size();
            notes.push_back (std::move (n));
            notes.back()->handle = plug->TriggerVoice (&notes.back()->params, tag);
            notes.back()->alive = notes.back()->handle != FVH_Null;
        }
        return tag;
    }
    void end (int tag)
    {
        const std::lock_guard<std::recursive_mutex> guard (lock);
        Note& n = *notes[(size_t) tag];
        if (! n.alive)
            return;
        n.alive = false;
        plug->Voice_Kill (n.handle);
        std::memset (&n.params, 0xff, sizeof (n.params));       // FL reuses the memory: anything read after this is NaN
    }
    int alive()
    {
        const std::lock_guard<std::recursive_mutex> guard (lock);
        int count = 0;
        for (const auto& n : notes)
            count += n->alive;
        return count;
    }

    // Not needed here.
    void _stdcall ComputeLRVol_Old (float&, float&, int, float) override {}
    void _stdcall Voice_Release (intptr_t) override {}
    int _stdcall Voice_ProcessEvent (intptr_t, intptr_t, intptr_t, intptr_t) override { return 0; }
    void _stdcall LockMix() override {}
    void _stdcall UnlockMix() override {}
    void _stdcall MIDIOut_Delayed (TPluginTag, intptr_t) override {}
    void _stdcall MIDIOut (TPluginTag, intptr_t) override {}
    void _stdcall AddWave_32FM_32FS_Ramp (void*, void*, int, float, float, float&, float&) override {}
    void _stdcall AddWave_32FS_32FS_Ramp (void*, void*, int, float, float, float&, float&) override {}
    bool _stdcall LoadSample (TSampleHandle&, char*, PWaveFormatExtensible, int) override { return false; }
    void* _stdcall GetSampleData (TSampleHandle, int&) override { return nullptr; }
    void _stdcall CloseSample (TSampleHandle) override {}
    int _stdcall GetSongMixingTime() override { return 0; }
    double _stdcall GetSongMixingTime_A() override { return 0; }
    double _stdcall GetSongPlayingTime() override { return 0; }
    void _stdcall OnControllerChanged (TPluginTag, intptr_t, intptr_t) override {}
    void* _stdcall GetSendBuffer (intptr_t) override { return nullptr; }
    void _stdcall PlugMsg_Delayed (TPluginTag, intptr_t) override {}
    void _stdcall PlugMsg_Kill (TPluginTag, intptr_t) override {}
    void _stdcall GetSampleInfo (TSampleHandle, PSampleInfo) override {}
    void _stdcall DistWave_32FM (int, int, void*, int, float, float, float) override {}
    void* _stdcall GetMixBuffer (int) override { return nullptr; }
    void* _stdcall GetInsBuffer (TPluginTag, int) override { return nullptr; }
    bool _stdcall PromptEdit (int, int, char*, char*, int&) override { return false; }
    void _stdcall SuspendOutput() override {}
    void _stdcall ResumeOutput() override {}
    void _stdcall GetSampleRegion (TSampleHandle, int, PSampleRegion) override {}
    void _stdcall LockPlugin (TPluginTag) override {}
    void _stdcall UnlockPlugin (TPluginTag) override {}
    void _stdcall GetInBuffer (TPluginTag, intptr_t, PIOBuffer) override {}
    void _stdcall GetOutBuffer (TPluginTag, intptr_t, PIOBuffer) override {}
    TOutVoiceHandle _stdcall TriggerOutputVoice (TVoiceParams*, intptr_t, intptr_t) override { return -1; }
    void _stdcall OutputVoice_Release (TOutVoiceHandle) override {}
    void _stdcall OutputVoice_Kill (TOutVoiceHandle) override {}
    int _stdcall OutputVoice_ProcessEvent (TOutVoiceHandle, intptr_t, intptr_t, intptr_t) override { return 0; }
};

//==============================================================================
/** Lets the plugin's message thread work, as FL's own window loop does. */
void pump (int milliseconds)
{
   #ifdef _WIN32
    const auto until = GetTickCount64() + (ULONGLONG) milliseconds;
    do
    {
        MSG m;
        while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage (&m);
            DispatchMessageW (&m);
        }
        Sleep (2);
    }
    while (GetTickCount64() < until);
   #else
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
   #endif
}

bool waitFor (const std::function<bool()>& done)
{
    for (int i = 0; i < 1000 && ! done(); ++i)
        pump (5);
    return done();
}

#ifndef _WIN32
/** The project file, in memory. Windows has its own. */
struct MemoryStream final : IStream
{
    std::vector<char> data;
    size_t at = 0;
    void QueryInterface() override {}
    ULONG AddRef() override { return 1; }
    ULONG Release() override { return 1; }
    HRESULT Read (void* to, ULONG n, ULONG* done) override
    {
        *done = std::min<ULONG> (std::min<ULONG> (n, 1000), (ULONG) (data.size() - at));       // in pieces, as a stream may
        std::memcpy (to, data.data() + at, *done);
        at += *done;
        return 0;
    }
    HRESULT Write (const void* from, ULONG n, ULONG* done) override
    {
        data.insert (data.end(), (const char*) from, (const char*) from + n);
        *done = n;
        return 0;
    }
    HRESULT Seek (LARGE_INTEGER, DWORD, ULARGE_INTEGER*) override { at = 0; return 0; }
    HRESULT SetSize (ULARGE_INTEGER) override { return 0; }
    HRESULT CopyTo (IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return 0; }
    HRESULT Commit (DWORD) override { return 0; }
    HRESULT Revert() override { return 0; }
    HRESULT LockRegion (ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return 0; }
    HRESULT UnlockRegion (ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return 0; }
    HRESULT Stat (void*, DWORD) override { return 0; }
    HRESULT Clone (IStream**) override { return 0; }
};
#endif

/** 16-bit WAV of one bar of drums per 8 parts. */
std::string writeLoop (const std::filesystem::path& file, double bpm)
{
    std::vector<Part> parts;
    for (int i = 0; i < 16; ++i)
        parts.push_back ({ i * 30.0 / bpm, "KhShKKSh"[i % 8] });
    const AudioData a = mix (parts, 480.0 / bpm, 44100.0, 2, true);

    std::ofstream out (file, std::ios::binary);
    auto number = [&] (uint32_t x, int bytes) { for (int i = 0; i < bytes; ++i) out.put ((char) (x >> (8 * i))); };
    const uint32_t size = (uint32_t) a.pcm16.size() * 2;
    out << "RIFF"; number (36 + size, 4); out << "WAVEfmt "; number (16, 4); number (1, 2); number (2, 2);
    number (44100, 4); number (44100 * 4, 4); number (4, 2); number (16, 2); out << "data"; number (size, 4);
    out.write ((const char*) a.pcm16.data(), (std::streamsize) size);

    const auto text = file.u8string();              // FL's text calls are 8-bit
    return { text.begin(), text.end() };
}

struct Sound
{
    std::vector<float> samples;                     // interleaved
    float peak (double from, double to) const       // seconds
    {
        float most = 0.0f;
        for (size_t i = (size_t) (from * 48000.0) * 2; i < (size_t) (to * 48000.0) * 2 && i < samples.size(); ++i)
            most = std::max (most, std::abs (samples[i]));
        return most;
    }
    double level (double from, double to) const
    {
        double sum = 0.0;
        size_t n = 0;
        for (size_t i = (size_t) (from * 48000.0) * 2; i < (size_t) (to * 48000.0) * 2 && i < samples.size(); ++i, ++n)
            sum += (double) samples[i] * samples[i];
        return std::sqrt (sum / (double) std::max<size_t> (1, n));
    }
};

void render (Sound& s, double seconds)
{
    const size_t start = s.samples.size(), frames = (size_t) std::lround (seconds * 48000.0);
    s.samples.resize (start + frames * 2);
    for (size_t at = 0; at < frames;)
    {
        int n = (int) std::min<size_t> (333, frames - at);      // FL cuts blocks at its ticks, to any length
        plug->Gen_Render ((PWAV32FS) (s.samples.data() + start + at * 2), n);
        at += (size_t) n;
    }
}

/** As FL reads it: a float, whatever the C++ header says. */
float volumeOf (const TNoteParams& n)
{
    float volume;
    std::memcpy (&volume, &n.Vol, sizeof (volume));
    return volume;
}

void setTempo (float bpm)
{
    int value;
    std::memcpy (&value, &bpm, 4);
    plug->ProcessEvent (FPE_Tempo, value, 0);
}

std::string nameOf (int section, int index, int value = 0)
{
    char text[256] = "?";
    plug->GetName (section, index, value, text);
    return text;
}

#ifdef _WIN32
void savePicture (HWND window, const char* path)
{
    RECT r;
    GetClientRect (window, &r);
    HDC screen = GetDC (window), memory = CreateCompatibleDC (screen);
    BITMAPINFO info {};
    info.bmiHeader = { sizeof (BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject (memory, bitmap);
    PrintWindow (window, memory, PW_CLIENTONLY | 2);            // 2: also what the graphics card has drawn
    GdiFlush();
    const DWORD size = (DWORD) (r.right * r.bottom * 4);
    BITMAPFILEHEADER header { 0x4d42, 54 + size, 0, 0, 54 };
    std::ofstream out (path, std::ios::binary);
    out.write ((const char*) &header, 14);
    out.write ((const char*) &info.bmiHeader, 40);
    out.write ((const char*) bits, size);
    DeleteDC (memory);
    DeleteObject (bitmap);
    ReleaseDC (window, screen);
}

/** The system's file dialog, once it is on the screen. */
HWND openDialog()
{
    HWND found = nullptr;
    EnumWindows ([] (HWND window, LPARAM result) -> BOOL
    {
        DWORD process = 0;
        GetWindowThreadProcessId (window, &process);
        wchar_t name[16] = {};
        GetClassNameW (window, name, 16);
        if (process != GetCurrentProcessId() || ! IsWindowVisible (window) || std::wcscmp (name, L"#32770") != 0)
            return TRUE;
        *(HWND*) result = window;
        return FALSE;
    }, (LPARAM) &found);
    return found;
}

/** The first loop in a new channel, the way a producer gets it there. It once froze the window. */
void testFirstLoad (Host& host, TFruityPlug* (_stdcall* create) (TFruityPlugHost*, TPluginTag))
{
    std::puts ("The first loop");
    TFruityPlug* const others = plug;
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("julienne-first-" + std::to_string (GetTickCount64()));
    std::filesystem::create_directories (folder);
    const std::filesystem::path file = folder / std::filesystem::path (u8"ensimm\u00e4inen 128bpm.wav");
    writeLoop (file, 128.0);
    HWND parent = CreateWindowW (L"FL", L"FL", WS_POPUP | WS_VISIBLE, 0, 0, 960, 560, nullptr, nullptr, nullptr, nullptr);

    std::atomic<bool> stop { false };
    std::thread mixer;
    auto open = [&] (bool playing)
    {
        plug = create (&host, 50);
        plug->Dispatcher (FPD_SetSampleRate, 0, 48000);
        setTempo (128.0f);
        plug->Dispatcher (FPD_ShowEditor, 0, (intptr_t) parent);
        pump (100);
        stop = false;
        if (playing)
            mixer = std::thread ([&]
            {
                while (! stop)
                {
                    const int note = host.start (60, 0.05f);
                    Sound s;
                    render (s, 0.02);
                    host.end (note);
                    std::this_thread::sleep_for (std::chrono::milliseconds (5));
                }
            });
    };
    auto close = [&]
    {
        stop = true;
        if (mixer.joinable())
            mixer.join();
        plug->DestroyObject();
        pump (50);
    };
    auto click = [&]
    {
        RECT r {};
        GetClientRect (plug->EditorHandle, &r);
        POINT p { r.right / 2, r.bottom / 3 };
        const LPARAM at = MAKELPARAM (p.x, p.y);
        ClientToScreen (plug->EditorHandle, &p);
        SetCursorPos (p.x, p.y);
        pump (50);
        PostMessageW (plug->EditorHandle, WM_LBUTTONDOWN, MK_LBUTTON, at);
        PostMessageW (plug->EditorHandle, WM_LBUTTONUP, 0, at);
    };

    for (bool playing : { false, true })
    {
        int dropped = 0, chosen = 0, owned = 0;
        constexpr int rounds = 3;
        for (int i = 0; i < rounds; ++i)
        {
            open (playing);
            int dumps = host.dumps;
            IShellItem* item = nullptr;
            IDataObject* data = nullptr;
            SHCreateItemFromParsingName (file.c_str(), nullptr, IID_PPV_ARGS (&item));
            item->BindToHandler (nullptr, BHID_DataObject, IID_PPV_ARGS (&data));
            if (auto* target = (IDropTarget*) GetPropW (plug->EditorHandle, L"OleDropTargetInterface"))
            {
                DWORD effect = DROPEFFECT_COPY;
                target->DragEnter (data, MK_LBUTTON, { 480, 200 }, &effect);
                pump (30);
                effect = DROPEFFECT_COPY;
                target->DragOver (MK_LBUTTON, { 482, 200 }, &effect);
                target->Drop (data, 0, { 482, 200 }, &effect);
            }
            dropped += waitFor ([&] { return host.dumps > dumps; });
            data->Release();
            item->Release();
            close();

            open (playing);
            dumps = host.dumps;
            click();
            waitFor ([&] { return openDialog() != nullptr; });
            const HWND dialog = openDialog();
            owned += dialog != nullptr && GetWindow (dialog, GW_OWNER) == parent && ! IsWindowEnabled (parent);
            for (int k = 0; k < 20 && IsWindow (dialog); ++k)       // it takes a moment before it listens
            {
                pump (200);
                if (const HWND name = GetDlgItem (dialog, 1148))
                    SendMessageW (name, WM_SETTEXT, 0, (LPARAM) file.c_str());
                PostMessageW (dialog, WM_COMMAND, IDOK, 0);
                pump (200);
            }
            chosen += waitFor ([&] { return host.dumps > dumps; }) && IsWindowEnabled (parent);
            close();
        }
        check (dropped == rounds, "%d of %d first loops arrive when dropped, %s", dropped, rounds, playing ? "while playing" : "stopped");
        check (chosen == rounds && owned == rounds, "%d of %d arrive from the dialog, which belonged to FL's window %d times, %s", chosen, rounds, owned, playing ? "while playing" : "stopped");
    }

    // Cancelled, opened once more, and then FL closes everything with the dialog still there.
    open (false);
    const int dumps = host.dumps;
    click();
    waitFor ([&] { return openDialog() != nullptr; });
    pump (300);
    if (const HWND dialog = openDialog())
        PostMessageW (dialog, WM_CLOSE, 0, 0);
    const bool gone = waitFor ([&] { return openDialog() == nullptr; });
    pump (200);
    check (gone && IsWindowEnabled (parent) && host.dumps == dumps, "Cancel changes nothing");
    click();
    const bool again = waitFor ([&] { return openDialog() != nullptr; });
    pump (300);
    const auto before = GetTickCount64();
    plug->Dispatcher (FPD_ShowEditor, 0, 0);
    const auto took = (int) (GetTickCount64() - before);
    check (again && took < 1500 && openDialog() == nullptr && IsWindowEnabled (parent), "closing the window closes the dialog too, in %d ms, and FL's window works again", took);
    close();

    DestroyWindow (parent);
    std::filesystem::remove_all (folder);
    plug = others;
}

void testWindow (Host& host, const char* picture)
{
    std::puts ("Window");
    WNDCLASSW c {};
    c.lpfnWndProc = DefWindowProcW;
    c.lpszClassName = L"FL";
    RegisterClassW (&c);
    HWND parent = CreateWindowW (L"FL", L"FL", WS_POPUP | WS_VISIBLE, 0, 0, 960, 560, nullptr, nullptr, nullptr, nullptr);

    for (int i = 0; i < 3; ++i)
    {
        plug->Dispatcher (FPD_ShowEditor, 0, (intptr_t) parent);
        pump (300);
        RECT r {};
        GetClientRect (plug->EditorHandle, &r);
        if (i == 0)
            check (IsWindow (plug->EditorHandle) && GetParent (plug->EditorHandle) == parent && r.right >= 960 && r.bottom >= 560, "opens inside FL's window, %ld x %ld", r.right, r.bottom);
        if (i < 2)
            plug->Dispatcher (FPD_ShowEditor, 0, 0);
    }
    check (plug->EditorHandle != nullptr, "closes and opens again");

    HWND window = plug->EditorHandle;
    RECT r;
    GetClientRect (window, &r);
    const double scale = r.right / 960.0;
    auto at = [&] (int x, int y) { return MAKELPARAM ((int) (x * scale), (int) (y * scale)); };
    Sound s;
    render (s, 0.2);
    // JUCE follows the real mouse as well, so it has to be there.
    POINT p { (int) (300 * scale), (int) (130 * scale) };
    ClientToScreen (window, &p);
    SetCursorPos (p.x, p.y);
    pump (50);
    SendMessageW (window, WM_LBUTTONDOWN, MK_LBUTTON, at (300, 130));
    pump (30);
    render (s, 0.1);
    pump (100);
    check (s.peak (0.0, 0.2) <= 0.0f && s.peak (0.2, 0.3) > 0.05f, "a click on a slice plays it (peak %.2f)", s.peak (0.2, 0.3));
    SendMessageW (window, WM_LBUTTONUP, 0, at (300, 130));
    pump (30);

    // The piano below: C5, and C#5 where it lies on top of C5's right edge.
    auto press = [&] (int x, int y)
    {
        Sound rest, k;
        render (rest, 0.3);
        p = { (int) (x * scale), (int) (y * scale) };
        ClientToScreen (window, &p);
        SetCursorPos (p.x, p.y);
        pump (50);
        SendMessageW (window, WM_LBUTTONDOWN, MK_LBUTTON, at (x, y));
        pump (30);
        render (k, 0.1);
        SendMessageW (window, WM_LBUTTONUP, 0, at (x, y));
        pump (30);
        return k;
    };
    const Sound white = press (115, 515), black = press (164, 470), beyond = press (930, 515);
    check (white.peak (0.0, 0.1) > 0.02f && black.peak (0.0, 0.1) > 0.02f && white.samples != black.samples && beyond.peak (0.0, 0.1) <= 0.0f,
           "the piano plays: white %.2f, black %.2f, a key without a slice %.2f", white.peak (0.0, 0.1), black.peak (0.0, 0.1), beyond.peak (0.0, 0.1));

    // Clicking a slice also selects it, so this is for the one the piano played last.
    const int edits = host.dirty;
    press (634, 419);
    check (host.dirty == edits + 1, "the Reverse button works on the selected slice");

    // The attack is a handle on the slice, at its top left corner until it is dragged.
    const int before = host.dirty;
    p = { (int) (246 * scale), (int) (202 * scale) };
    ClientToScreen (window, &p);
    SetCursorPos (p.x, p.y);
    pump (50);
    SendMessageW (window, WM_LBUTTONDOWN, MK_LBUTTON, at (246, 202));
    for (int x = 256; x <= 326; x += 10)
    {
        POINT q { (int) (x * scale), (int) (205 * scale) };
        ClientToScreen (window, &q);
        SetCursorPos (q.x, q.y);
        SendMessageW (window, WM_MOUSEMOVE, MK_LBUTTON, at (x, 205));
        pump (10);
    }
    SendMessageW (window, WM_LBUTTONUP, 0, at (326, 205));
    pump (30);
    check (host.dirty > before, "the attack is dragged on the slice itself");
    if (picture != nullptr)
        savePicture (window, picture);

    const int dumps = host.dumps;
    p = { (int) (883 * scale), (int) (34 * scale) };
    ClientToScreen (window, &p);
    SetCursorPos (p.x, p.y);
    pump (50);
    SendMessageW (window, WM_LBUTTONDOWN, MK_LBUTTON, at (883, 34));
    pump (30);
    SendMessageW (window, WM_LBUTTONUP, 0, at (883, 34));
    pump (50);
    check (host.dumps == dumps + 1, "the Dump button writes to the Piano roll");

    plug->Dispatcher (FPD_ShowEditor, 0, 0);
    DestroyWindow (parent);
}
#endif

} // namespace

#ifndef _WIN32
extern "C" TFruityPlug* CreatePlugInstance (TFruityPlugHost*, TPluginTag);
#endif

int main (int argc, char** argv)
{
    using Create = TFruityPlug* (_stdcall*) (TFruityPlugHost*, TPluginTag);
   #ifdef _WIN32
    if (argc < 2)
        return 2;
    CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
    HMODULE dll = LoadLibraryA (argv[1]);
    if (dll == nullptr)
    {
        std::printf ("the DLL doesn't load: error %lu\n", GetLastError());
        return 2;
    }
    const auto create = (Create) (void*) GetProcAddress (dll, "CreatePlugInstance");
   #else
    (void) argc;
    (void) argv;
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const Create create = CreatePlugInstance;
   #endif

    // A name that only survives if the path is read as UTF-8.
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("julienne-fl-" + std::to_string (std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories (folder);
    std::string first = writeLoop (folder / std::filesystem::path (u8"p\u00e4\u00e4ty\u00f6 120bpm.wav"), 120.0);
    std::string second = writeLoop (folder / "second 90bpm.wav", 90.0);

    Host host {};
    host.HostVersion = 26001007;
    plug = create (&host, 42);
    std::puts ("Creating");
    check (plug != nullptr && plug->HostTag == 42 && std::strcmp (plug->Info->LongName, "Julienne") == 0
               && (plug->Info->Flags & FPF_Generator) && (plug->Info->Flags & FPF_NewVoiceParams), "a generator called Julienne");

    TTimeSigInfo signature { 16, 4, 96 };
    plug->Dispatcher (FPD_SetTimeSig, 0, (intptr_t) &signature);
    plug->Dispatcher (FPD_SetSampleRate, 0, 48000);
    setTempo (120.0f);
    Sound s;
    const int early = host.start (60);
    render (s, 0.1);
    check (host.returned == 1 && ! host.notes[(size_t) early]->alive && s.peak (0, 0.1) <= 0.0f, "a note before anything is loaded is handed back at once");

    //==============================================================================
    std::puts ("Dropping a loop on the channel");
    plug->Dispatcher (FPD_LoadFile, 0, (intptr_t) first.data());
    check (waitFor ([&] { return host.dumps > 0; }), "it loads and writes its pattern to the Piano roll by itself");
    bool right = host.pianoRoll.size() == 8;
    for (size_t i = 0; i < host.pianoRoll.size(); ++i)
        right = right && host.pianoRoll[i].Position == (int) i * 96 && host.pianoRoll[i].Length == 96 && host.pianoRoll[i].Note == 60 + (int) i;
    check (right, "%d notes, one per beat, each on its own key", (int) host.pianoRoll.size());
    bool audible = true;
    for (const TNoteParams& n : host.pianoRoll)
        audible = audible && std::abs (volumeOf (n) - 100.0f / 128.0f) < 1.0e-6f;
    check (audible, "at the volume of a note drawn by hand (%.2f)", volumeOf (host.pianoRoll.front()));
    check (nameOf (FPN_Semitone, 60) == "Slice 1" && nameOf (FPN_Semitone, 67) == "Slice 8" && nameOf (FPN_Semitone, 68).empty() && nameOf (FPN_Semitone, 59) == "Whole loop" && host.names > 0,
           "the keys have names: %s, %s", nameOf (FPN_Semitone, 59).c_str(), nameOf (FPN_Semitone, 60).c_str());
    check (host.dirty > 0, "FL knows that the project has changed");

    //==============================================================================
    std::puts ("Playing");
    auto playPattern = [&] (Sound& out, float bpm)
    {
        setTempo (bpm);
        int playing = -1;
        double at = 0.0;
        for (const TNoteParams& n : host.pianoRoll)
        {
            const double start = n.Position / 96.0 * 60.0 / bpm;
            render (out, start - at);
            at = start;
            if (playing >= 0 && host.notes[(size_t) playing]->alive)
                plug->Voice_Release (host.notes[(size_t) playing]->handle);
            playing = host.start (n.Note, volumeOf (n));
        }
        render (out, 480.0 / bpm - at + 0.2);
        plug->Voice_Release (host.notes[(size_t) playing]->handle);
        render (out, 0.05);
    };
    for (float bpm : { 120.0f, 90.0f, 150.0f })
    {
        Sound p;
        playPattern (p, bpm);
        int onTime = 0;
        const double eighth = 30.0 / bpm;
        for (int i = 1; i < 16; ++i)
            onTime += p.level (i * eighth, i * eighth + 0.01) > 1.5 * p.level (i * eighth - 0.012, i * eighth - 0.003);
        check (onTime == 15 && host.alive() == 0, "the pattern at %.0f BPM: %d of 15 hits on time, two to a slice, every voice given back", bpm, onTime);
    }

    // Every key plays its own slice, however FL counts, and the channel's pitch knob bends it instead of picking another.
    setTempo (120.0f);
    auto playKey = [&] (int key)
    {
        Sound k;
        const int tag = host.start (key);
        render (k, 0.1);
        host.end (tag);
        Sound tail;
        render (tail, 0.05);
        return k;
    };
    const Sound kick = playKey (60), hat = playKey (61);
    host.initFromC5 = true;
    const Sound sameKick = playKey (60), sameHat = playKey (61);
    host.initFromC5 = false;
    check (kick.peak (0, 0.1) > 0.05f && hat.peak (0, 0.1) > 0.05f && kick.samples != hat.samples && kick.samples == sameKick.samples && hat.samples == sameHat.samples,
           "C5 plays slice 1 and C#5 slice 2, whether FL counts keys from 0 or from C5");
    check (playKey (76).peak (0, 0.1) <= 0.0f && playKey (0).peak (0, 0.1) <= 0.0f && playKey (120).peak (0, 0.1) <= 0.0f, "keys without a slice are silent");
    host.pitchKnob = 200.0f;
    const Sound bent = playKey (67);
    host.pitchKnob = 0.0f;
    check (bent.peak (0, 0.1) > 0.05f, "with the channel's pitch up two semitones the last key still plays the last slice");

    // A held loop, and the tempo changes under it.
    setTempo (120.0f);
    Sound held;
    const int whole = host.start (59);
    render (held, 2.0);                             // one bar; then half a beat takes 1/3 s
    setTempo (90.0f);
    render (held, 4.0);
    const double snare = 2.0 + 2.0 / 3.0;
    check (held.level (snare, snare + 0.01) > 3.0 * held.level (snare - 0.012, snare - 0.003) && host.notes[(size_t) whole]->alive, "a held loop follows from 120 to 90 BPM without a new note");
    host.end (whole);
    render (held, 0.1);
    check (held.peak (6.05, 6.1) <= 0.0f && host.mixLocks == 0, "and is silent after FL has killed it");

    Sound left;
    const int panned = host.start (60);
    host.notes[(size_t) panned]->params.FinalLevels.Pan = -1.0f;
    render (left, 0.02);
    left.samples.clear();
    render (left, 0.1);
    float leaks = 0.0f;
    for (size_t i = 1; i < left.samples.size(); i += 2)
        leaks = std::max (leaks, std::abs (left.samples[i]));
    check (leaks <= 0.0f && left.peak (0, 0.1) > 0.01f, "FL's panning is followed while the note sounds");
    host.end (panned);

    //==============================================================================
    std::puts ("Punch");
    plug->ProcessParam (0, 16384, REC_UpdateValue | REC_ShowHint);
    check (plug->ProcessParam (0, 0, REC_GetValue) == 16384 && nameOf (FPN_Param, 0) == "Punch" && nameOf (FPN_ParamValue, 0, 16384) == "25 %" && host.hint == "Punch: 25 %", "can be automated: %s", host.hint.c_str());
    plug->ProcessParam (1, 40000, REC_UpdateValue | REC_ShowHint);
    check (plug->ProcessParam (1, 0, REC_GetValue) == 40000 && nameOf (FPN_Param, 1) == "Tails" && nameOf (FPN_ParamValue, 1, 65536) == "100 %" && host.hint == "Tails: 61 %", "so can the tails: %s", host.hint.c_str());
    plug->ProcessParam (2, 46000, REC_UpdateValue | REC_ShowHint);
    check (std::abs (plug->ProcessParam (2, 0, REC_GetValue) - 46421) < 2 && nameOf (FPN_Param, 2) == "Pitch" && nameOf (FPN_ParamValue, 2, 32768) == "0 semitones" && host.hint == "Pitch: +5 semitones", "and the pitch: %s", host.hint.c_str());

    //==============================================================================
    std::puts ("Projects");
   #ifdef _WIN32
    IStream* stream = nullptr;
    CreateStreamOnHGlobal (nullptr, TRUE, &stream);
    auto rewind = [&] { stream->Seek ({}, STREAM_SEEK_SET, nullptr); };
   #else
    MemoryStream memory;
    IStream* stream = &memory;
    auto rewind = [&] { memory.at = 0; };
   #endif
    plug->SaveRestoreState (stream, 1);
    const int dumpsBefore = host.dumps;

    plug->Dispatcher (FPD_LoadFile, 0, (intptr_t) second.data());
    waitFor ([&] { return host.dirty > 2; });
    pump (300);
    check (host.dumps == dumpsBefore, "a second drop leaves the Piano roll alone");

    std::filesystem::remove_all (folder);
    TFruityPlug* const old = plug;
    plug = create (&host, 43);
    plug->Dispatcher (FPD_SetSampleRate, 0, 48000);
    setTempo (120.0f);
    rewind();
    plug->SaveRestoreState (stream, 0);
    Sound reopened;
    host.start (60);
    render (reopened, 0.2);                         // at once, as when FL renders from the command line
    check (reopened.peak (0, 0.2) > 0.1f && plug->ProcessParam (0, 0, REC_GetValue) == 16384 && plug->ProcessParam (1, 0, REC_GetValue) == 40000 && std::abs (plug->ProcessParam (2, 0, REC_GetValue) - 46421) < 2 && nameOf (FPN_Semitone, 67) == "Slice 8",
           "a project opens with its loop, Punch, Tails and Pitch, although the file is gone, and plays at once");
    check (host.dumps == dumpsBefore, "and writes nothing to the Piano roll");
   #ifdef _WIN32
    stream->Release();
   #endif
    old->DestroyObject();
    for (size_t i = 0; i < host.notes.size(); ++i)
        host.end ((int) i);

    //==============================================================================
    std::puts ("Everything at once");
    std::atomic<bool> stop { false };
    std::atomic<int> played { 0 };
    std::vector<std::thread> threads;
    for (int t = 0; t < 2; ++t)
        threads.emplace_back ([&, t]
        {
            std::mt19937 r ((unsigned) t);
            std::vector<int> mine;
            while (! stop)
            {
                mine.push_back (host.start (57 + (int) (r() % 22), 0.05f));
                if (mine.size() > 24)
                {
                    host.end (mine[r() % 4]);
                    host.end (mine.front());
                    mine.erase (mine.begin());
                }
                setTempo (60.0f + (float) (r() % 120));
                ++played;
                std::this_thread::sleep_for (std::chrono::microseconds (200));
            }
            for (int tag : mine)
                host.end (tag);
        });
    bool sane = true;
    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - begin < std::chrono::seconds (2))
    {
        Sound x;
        render (x, 0.02);
        for (float f : x.samples)
            sane = sane && std::abs (f) < 20.0f;    // false for NaN too: levels read after FL has freed them
    }
    stop = true;
    for (std::thread& t : threads)
        t.join();
    Sound x;
    render (x, 0.1);
    check (sane && host.alive() == 0 && x.peak (0.05, 0.1) <= 0.0f && host.mixLocks == 0, "%d notes from two threads: sane sound, nothing left hanging", played.load());

   #ifdef _WIN32
    testWindow (host, argc > 2 ? argv[2] : nullptr);
    testFirstLoad (host, create);
   #endif

    plug->DestroyObject();
    pump (50);
    check (true, "goes away quietly");
    std::printf ("%d failed\n", failures);
    return failures;
}
