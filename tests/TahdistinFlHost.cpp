/*
  ==============================================================================
    Tahdistin - TahdistinFlHost.cpp

    Stands in for FL Studio: puts the plugin on a mixer track, records, plays a
    song, turns its knobs, saves and opens a project, and opens the window.

    On Windows it loads the real DLL:  tahdistin_fl_host Tahdistin_x64.dll [picture.bmp]
    Elsewhere the same code is linked in, without the window.
  ==============================================================================
*/
#include "FlSide.h"

#include "Check.h"
#include "guitar/MadeUp.h"
#include "../tools/Wav.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <string>

using namespace julienne;
using namespace julienne::tests;

namespace
{

TFruityPlug* plug = nullptr;

struct Host final : QuietHost
{
    double beat = 0.0;
    bool beatsAreTicks = false;                     // in case FL means something else than its header says
    int dirty = 0;
    std::map<int, int> params;
    std::string hint, clip;

    intptr_t _stdcall Dispatcher (TPluginTag, intptr_t id, intptr_t index, intptr_t value) override
    {
        static TParamMenuEntry entry { (char*) "Create automation clip", 0 };
        if (id == FHD_GetMixingTime && index == 0)
            ((TFPTime*) value)->t = beatsAreTicks ? beat * 96.0 : beat;
        else if (id == FHD_SetDirty)
            ++dirty;
        else if (id == FHD_LoadAudioClip)
            clip = (const char*) value;
        else if (id == FHD_GetParamMenuEntry)
            return value == 0 ? (intptr_t) &entry : 0;
        return 0;
    }
    double _stdcall GetSongMixingTime_A() override { return beat * 96.0; }
    void _stdcall OnParamChanged (TPluginTag, int index, int value) override { params[index] = value; }
    void _stdcall OnHint (TPluginTag, char* text) override { hint = text; }
    void _stdcall Voice_Kill (intptr_t, BOOL) override {}
    void _stdcall ComputeLRVol (float&, float&, float, float) override {}
    void _stdcall LockMix_Shared_Old() override {}
    void _stdcall UnlockMix_Shared_Old() override {}
};

constexpr double rate = 44100.0;

void setTempo (float bpm)
{
    int value;
    std::memcpy (&value, &bpm, 4);
    plug->ProcessEvent (FPE_Tempo, value, 0);
}

/** Runs the mixer, with this on the track. FL cuts blocks at its ticks, to any length. */
std::vector<float> run (Host& host, const AudioData* input, double from, double seconds, bool playing, double bpm, bool likeRealTime = false)
{
    const int frames = (int) (seconds * rate);
    std::vector<float> out;
    out.reserve ((size_t) frames * 2);
    float block[2 * 300];
    for (int at = 0; at < frames;)
    {
        const int n = std::min (frames - at, 287);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                block[2 * i + c] = input != nullptr ? input->at (c, (int) (from * rate) + at + i) : 0.0f;
        plug->Eff_Render ((PWAV32FS) block, (PWAV32FS) block, n);
        out.insert (out.end(), block, block + 2 * n);
        if (playing)
            host.beat += n / rate * bpm / 60.0;
        at += n;
        if (likeRealTime && (at / 287) % 100 == 0)
            pump (50);
    }
    return out;
}

float peak (const std::vector<float>& x)
{
    float most = 0.0f;
    for (const float f : x)
        most = std::max (most, std::abs (f));
    return most;
}

std::string nameOf (int section, int index, int value = 0)
{
    char text[256] = "?";
    plug->GetName (section, index, value, text);
    return text;
}

struct Project
{
   #ifdef _WIN32
    IStream* stream = nullptr;
    Project() { CreateStreamOnHGlobal (nullptr, TRUE, &stream); }
    ~Project() { stream->Release(); }
    void rewind() { stream->Seek ({}, STREAM_SEEK_SET, nullptr); }
   #else
    MemoryStream memory;
    IStream* stream = &memory;
    void rewind() { memory.at = 0; }
   #endif
};

#ifdef _WIN32
/** How many beats of the song have a strum of the take on them. */
int strumsOnBeats (const std::vector<float>& played, double firstBeat, int beats, double bpm)
{
    int on = 0;
    for (int b = 0; b < beats; ++b)
    {
        auto level = [&] (double from, double to)
        {
            double sum = 1.0e-9;
            for (size_t i = (size_t) (from * rate) * 2; i < (size_t) (to * rate) * 2; ++i)
                sum += (double) played[i] * played[i];
            return sum / (to - from);
        };
        const double t = (firstBeat + b) * 60.0 / bpm;
        on += level (t, t + 0.025) > 1.3 * level (t - 0.03, t - 0.008);
    }
    return on;
}

void testWindow (Host& host, const char* picture)
{
    std::puts ("Window");
    WNDCLASSW c {};
    c.lpfnWndProc = DefWindowProcW;
    c.lpszClassName = L"FL";
    RegisterClassW (&c);
    HWND parent = CreateWindowW (L"FL", L"FL", WS_POPUP | WS_VISIBLE, 0, 0, 1100, 764, nullptr, nullptr, nullptr, nullptr);
    plug->Dispatcher (FPD_ShowEditor, 0, (intptr_t) parent);
    pump (300);
    plug->Dispatcher (FPD_ShowEditor, 0, 0);
    plug->Dispatcher (FPD_ShowEditor, 0, (intptr_t) parent);
    pump (300);
    const HWND window = plug->EditorHandle;
    RECT r {};
    GetClientRect (window, &r);
    check (IsWindow (window) && GetParent (window) == parent && r.right >= 660 && std::abs (r.bottom * 1100.0 / r.right - 764.0) < 3.0, "opens inside FL's window, %ld x %ld", r.right, r.bottom);
    RECT free {};
    SystemParametersInfoW (SPI_GETWORKAREA, 0, &free, 0);
    check (r.bottom <= free.bottom - free.top && r.right <= free.right - free.left, "and fits the screen, which has %ld x %ld", free.right - free.left, free.bottom - free.top);
    const double scale = r.right / 1100.0;
    auto click = [&] (int x, int y)
    {
        POINT p { (int) (x * scale), (int) (y * scale) };
        const LPARAM at = MAKELPARAM (p.x, p.y);
        ClientToScreen (window, &p);
        SetCursorPos (p.x, p.y);
        pump (50);
        SendMessageW (window, WM_LBUTTONDOWN, MK_LBUTTON, at);
        pump (30);
        SendMessageW (window, WM_LBUTTONUP, 0, at);
        pump (50);
    };
    // The take was recorded with the song, from beat 8 on.
    auto finish = [&]
    {
        plug->Dispatcher (FPD_ProcessMode, 0, PM_IsRendering);      // it waits until the take is ready
        run (host, nullptr, 0.0, 0.01, false, 110.0);
        plug->Dispatcher (FPD_ProcessMode, 0, 0);
        pump (200);
    };
    host.params.clear();
    click (683, 472);
    check (host.params.count (0) == 0 && plug->ProcessParam (0, 0, REC_GetValue) == 0, "there is nothing to quantize before the beat is known");
    click (417, 472);                               // Find the beat
    finish();
    check (plug->ProcessParam (0, 0, REC_GetValue) == 0, "Find the beat moves nothing");
    click (683, 472);
    check (host.params[0] == 65536 && host.hint == "Quantize: On", "Quantize is a click, and FL hears of it (%s)", host.hint.c_str());
    finish();
    plug->Dispatcher (FPD_SetPlaying, 0, 1);
    host.beat = 8.0;
    const int onBeat = strumsOnBeats (run (host, nullptr, 0.0, 12.0, true, 110.0), 4.0, 16, 110.0);
    plug->Dispatcher (FPD_SetPlaying, 0, 0);
    check (onBeat >= 12, "%d of 16 beats of the song have a strum on them", onBeat);
    if (picture != nullptr)
        savePicture (window, picture);

    click (949, 472);
    std::error_code e;
    check (! host.clip.empty() && std::filesystem::file_size (host.clip, e) > 100000, "the take goes to the Playlist: %s", host.clip.c_str());
    check (host.params[7] == 0, "and no longer plays from the mixer track");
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

    // A song at 110, and a guitarist who doesn't hit every beat.
    const Pattern* four = nullptr;
    const auto all = patterns (false);
    for (const Pattern& p : all)
        if (p.beatsInBar == 4 && four == nullptr)
            four = &p;
    const auto made = makeUp (*four, 110.0, 7u);
    const double firstBar = made.beats[(size_t) made.firstBar];

    Host host {};
    host.HostVersion = 26001007;
    plug = create (&host, 42);
    std::puts ("Creating");
    check (plug != nullptr && plug->HostTag == 42 && std::strcmp (plug->Info->LongName, "Tahdistin") == 0 && (plug->Info->Flags & FPF_Generator) == 0
               && (plug->Info->Flags & FPF_NewVoiceParams) && (plug->Info->Flags & FPF_CantSmartDisable) && plug->Info->NumParams == 9, "an effect called Tahdistin");
    TTimeSigInfo signature { 16, 4, 96 };
    plug->Dispatcher (FPD_SetTimeSig, 0, (intptr_t) &signature);
    plug->Dispatcher (FPD_SetSampleRate, 0, (intptr_t) rate);
    setTempo (110.0f);
    const auto through = run (host, &made.audio, 1.0, 0.5, false, 110.0);
    bool same = true;
    for (size_t i = 0; i < through.size(); ++i)
        same = same && std::abs (through[i] - made.audio.at (0, (int) rate + (int) (i / 2))) < 1.0e-7f;
    check (same, "without a take the track's sound goes through untouched");

    //==============================================================================
    std::puts ("A take from a file");
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("tahdistin-fl-" + std::to_string (std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories (folder);
    const std::filesystem::path file = folder / std::filesystem::path (u8"s\u00e4r\u00f6.wav");
    {
        std::vector<float> mono;
        for (int i = 0; i < made.audio.frames; ++i)
            mono.push_back (made.audio.at (0, i));
        tools::writeWav ((folder / "x.wav").string(), mono, mono, (int) rate);
        std::filesystem::rename (folder / "x.wav", file);
    }
    const auto text = file.u8string();
    std::string path (text.begin(), text.end());
    plug->Dispatcher (FPD_LoadFile, 0, (intptr_t) path.data());
    check (waitFor ([&] { return host.dirty > 0; }), "loads, and FL knows that the project has changed");
    plug->Dispatcher (FPD_ProcessMode, 0, PM_IsRendering);          // so that it waits for the analysis
    run (host, nullptr, 0.0, 0.01, false, 110.0);
    pump (100);
    plug->Dispatcher (FPD_SetPlaying, 0, 1);
    host.beat = 0.0;
    const auto played = run (host, nullptr, 0.0, 12.0, true, 110.0);
    check (peak (played) > 0.05f, "plays with the song (peak %.2f)", peak (played));
    host.beat = 0.0;
    host.beatsAreTicks = true;
    const auto alsoPlayed = run (host, nullptr, 0.0, 12.0, true, 110.0);
    host.beatsAreTicks = false;
    float off = 0.0f;
    for (size_t i = 88200; i < played.size(); ++i)
        off = std::max (off, std::abs (played[i] - alsoPlayed[i]));
    check (off < 0.02f, "in the same place if FL counts ticks where its header says beats (%.4f)", off);

    float changed = 0.0f;
    for (size_t i = 88200; i < played.size(); ++i)
        changed = std::max (changed, std::abs (played[i] - made.audio.at (0, (int) (i / 2))));
    check (changed < 0.01f && plug->ProcessParam (0, 0, REC_GetValue) == 0, "and as it came in: nothing is moved by itself (%.4f)", changed);

    //==============================================================================
    std::puts ("Settings");
    plug->ProcessParam (1, 16384, REC_UpdateValue | REC_ShowHint);
    check (plug->ProcessParam (1, 0, REC_GetValue) == 16384 && nameOf (FPN_Param, 1) == "Timing" && nameOf (FPN_ParamValue, 1, 16384) == "25 %" && host.hint == "Timing: 25 %", "can be automated: %s", host.hint.c_str());
    plug->ProcessParam (0, 0, REC_UpdateValue | REC_ShowHint);
    check (host.hint == "Quantize: Off" && nameOf (FPN_ParamValue, 0, 65536) == "On", "Quantize is a switch");
    plug->ProcessParam (0, 65536, REC_UpdateValue);
    pump (200);
    check (nameOf (FPN_Param, 9).empty() && plug->ProcessParam (9, 1, REC_UpdateValue) == 0, "nothing beyond the last one");

    std::puts ("Projects");
    Project project;
    plug->SaveRestoreState (project.stream, 1);
    std::filesystem::remove_all (folder);
    TFruityPlug* const old = plug;
    host.beat = 0.0;
    const auto before = run (host, nullptr, 0.0, 6.0, true, 110.0);
    plug = create (&host, 43);
    plug->Dispatcher (FPD_SetTimeSig, 0, (intptr_t) &signature);
    plug->Dispatcher (FPD_SetSampleRate, 0, (intptr_t) rate);
    setTempo (110.0f);
    project.rewind();
    plug->SaveRestoreState (project.stream, 0);
    plug->Dispatcher (FPD_ProcessMode, 0, PM_IsRendering);
    plug->Dispatcher (FPD_SetPlaying, 0, 1);
    host.beat = 0.0;
    const auto after = run (host, nullptr, 0.0, 6.0, true, 110.0);          // at once, as when FL renders from the command line
    check (plug->ProcessParam (1, 0, REC_GetValue) == 16384 && peak (after) > 0.05f && std::equal (before.begin() + 4410, before.end(), after.begin() + 4410), "a project opens and renders the same to the last bit, although the file is gone");
    old->DestroyObject();

    std::puts ("Recording");
    plug->DestroyObject();
    plug = create (&host, 44);
    plug->Dispatcher (FPD_SetSampleRate, 0, (intptr_t) rate);
    setTempo (110.0f);
    host.dirty = 0;
    run (host, &made.audio, firstBar, 1.0, false, 110.0);
    check (host.dirty == 0, "nothing is recorded by itself");

   #ifdef _WIN32
    // Through the window, as there is no other way.
    {
        WNDCLASSW c {};
        c.lpfnWndProc = DefWindowProcW;
        c.lpszClassName = L"FL";
        RegisterClassW (&c);
        HWND parent = CreateWindowW (L"FL", L"FL", WS_POPUP | WS_VISIBLE, 0, 0, 1100, 764, nullptr, nullptr, nullptr, nullptr);
        plug->Dispatcher (FPD_ShowEditor, 0, (intptr_t) parent);
        pump (300);
        RECT r {};
        GetClientRect (plug->EditorHandle, &r);
        const double scale = r.right / 1100.0;
        auto press = [&] (int x, int y)
        {
            POINT p { (int) (x * scale), (int) (y * scale) };
            const LPARAM at = MAKELPARAM (p.x, p.y);
            ClientToScreen (plug->EditorHandle, &p);
            SetCursorPos (p.x, p.y);
            pump (50);
            SendMessageW (plug->EditorHandle, WM_LBUTTONDOWN, MK_LBUTTON, at);
            pump (30);
            SendMessageW (plug->EditorHandle, WM_LBUTTONUP, 0, at);
            pump (50);
        };
        press (586, 42);                            // Record
        host.beat = 8.0;
        plug->Dispatcher (FPD_SetPlaying, 0, 1);
        run (host, &made.audio, firstBar, 14.0, true, 110.0, true);
        plug->Dispatcher (FPD_SetPlaying, 0, 0);
        run (host, nullptr, 0.0, 0.1, false, 110.0);
        check (waitFor ([&] { return host.dirty > 0; }), "Record takes what the track plays, from play to stop");
        plug->Dispatcher (FPD_ProcessMode, 0, PM_IsRendering);
        run (host, nullptr, 0.0, 0.01, false, 110.0);
        plug->Dispatcher (FPD_ProcessMode, 0, 0);
        pump (200);

        // FL's Stop also ends what plays from the window, and nothing of it begins again by itself.
        auto heard = [&] (bool playing) { return peak (run (host, nullptr, 0.0, 1.5, playing, 110.0)); };
        press (712, 739);                           // Play with song off
        for (const bool song : { true, false })
        {
            plug->Dispatcher (FPD_SetPlaying, 0, song);
            pump (520);                             // so soon after the last press it would be a double-click
            press (74, 410);                        // Play
            const float before = heard (song);
            plug->Dispatcher (FPD_SetPlaying, 0, 0);
            run (host, nullptr, 0.0, 0.05, false, 110.0);
            const float after = heard (false);
            plug->Dispatcher (FPD_SetPlaying, 0, 1);
            const float again = heard (true);
            plug->Dispatcher (FPD_SetPlaying, 0, 0);
            check (before > 0.05f && after <= 0.0f && again <= 0.0f, "FL's Stop ends listening %s (peak %.2f, then %.2f and %.2f)", song ? "beside the song" : "while the song stands still", before, after, again);
        }
        press (712, 739);
        plug->Dispatcher (FPD_ShowEditor, 0, 0);
        DestroyWindow (parent);
    }
    testWindow (host, argc > 2 ? argv[2] : nullptr);
   #endif

    plug->DestroyObject();
    pump (50);
    check (true, "goes away quietly");
    std::printf ("%d failed\n", failures);
    return failures;
}
