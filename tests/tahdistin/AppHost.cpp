/*
  ==============================================================================
    Tahdistin - AppHost.cpp

    Uses the finished program as its user does: starts it with a take, starts it
    once more, records, closes it and opens it again.

        tahdistin_app_host Tahdistin.exe [picture.bmp]

    The program keeps its take where it always does, so this is only for
    machines where nobody has Tahdistin.
  ==============================================================================
*/
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <shlobj.h>

#include "../Check.h"
#include "../Picture.h"
#include "../guitar/MadeUp.h"
#include "../../tools/Wav.h"

#include <chrono>
#include <filesystem>
#include <functional>

using namespace julienne;
using namespace julienne::tests;
namespace fs = std::filesystem;

namespace
{

double now() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool until (const std::function<bool()>& done, double seconds)
{
    for (const double end = now() + seconds; now() < end; Sleep (10))
        if (done())
            return true;
    return done();
}

/** Tells how long it took, from `since` on. */
void checkTime (const std::function<bool()>& done, double since, const char* text)
{
    const bool ok = done();
    check (ok, text, now() - since);
}

struct Program
{
    Program (const fs::path& exe, const std::wstring& argument = {})
    {
        std::wstring line = L"\"" + exe.wstring() + L"\"" + (argument.empty() ? L"" : L" \"" + argument + L"\"");
        STARTUPINFOW start { sizeof start };
        CreateProcessW (nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &info);
        started = now();
    }
    ~Program()
    {
        if (runs())
            TerminateProcess (info.hProcess, 99);
        CloseHandle (info.hThread);
        CloseHandle (info.hProcess);
    }
    Program (const Program&) = delete;

    bool runs() const { return WaitForSingleObject (info.hProcess, 0) == WAIT_TIMEOUT; }
    bool ends (double seconds) const { return WaitForSingleObject (info.hProcess, (DWORD) (1000.0 * seconds)) == WAIT_OBJECT_0; }
    int exitCode() const
    {
        DWORD code = 0;
        GetExitCodeProcess (info.hProcess, &code);
        return (int) code;
    }
    double cpuSeconds() const
    {
        FILETIME made, ended, kernel, user;
        GetProcessTimes (info.hProcess, &made, &ended, &kernel, &user);
        auto seconds = [] (FILETIME t) { return ((double) t.dwHighDateTime * 4294967296.0 + t.dwLowDateTime) * 1.0e-7; };
        return seconds (kernel) + seconds (user);
    }

    /** Its window, once it can be seen. */
    HWND window()
    {
        struct Search { DWORD process; HWND found; } search { info.dwProcessId, nullptr };
        EnumWindows ([] (HWND w, LPARAM p) -> BOOL
        {
            auto& s = *reinterpret_cast<Search*> (p);
            DWORD process = 0;
            GetWindowThreadProcessId (w, &process);
            wchar_t title[32] {};
            GetWindowTextW (w, title, 32);
            if (process != s.process || ! IsWindowVisible (w) || std::wstring (title) != L"Tahdistin")
                return TRUE;
            s.found = w;
            return FALSE;
        }, reinterpret_cast<LPARAM> (&search));
        return search.found;
    }
    bool shows() { return until ([this] { return window() != nullptr || ! runs(); }, 20.0) && window() != nullptr; }
    void press (int key)
    {
        PostMessageW (window(), WM_KEYDOWN, (WPARAM) key, 1 | (LPARAM) MapVirtualKeyW ((UINT) key, 0) << 16);
        PostMessageW (window(), WM_KEYUP, (WPARAM) key, 1 | (LPARAM) MapVirtualKeyW ((UINT) key, 0) << 16 | (LPARAM) 3 << 30);
    }

    /** On a window of 1100 x 764. */
    void click (int x, int y)
    {
        RECT r {};
        GetClientRect (window(), &r);
        POINT p { x * r.right / 1100, y * r.bottom / 764 };
        const LPARAM at = MAKELPARAM (p.x, p.y);
        ClientToScreen (window(), &p);
        SetCursorPos (p.x, p.y);
        Sleep (100);
        PostMessageW (window(), WM_LBUTTONDOWN, MK_LBUTTON, at);
        PostMessageW (window(), WM_LBUTTONUP, 0, at);
    }

    PROCESS_INFORMATION info {};
    double started = 0.0;
};

/** How much of the paper with the take looks different, 0 to 1. */
double difference (const Picture& a, const Picture& b)
{
    if (a.width != b.width || a.height != b.height || a.pixels.empty())
        return 1.0;
    size_t all = 0, other = 0;
    for (int y = a.height * 170 / 764; y < a.height * 340 / 764; ++y)
        for (int x = a.width * 25 / 1100; x < a.width * 1075 / 1100; ++x, ++all)
        {
            const size_t i = (size_t) y * (size_t) a.width + (size_t) x;
            other += (a.pixels[i] & 0xffffff) != (b.pixels[i] & 0xffffff) ? 1 : 0;
        }
    return (double) other / (double) all;
}

fs::path recordingIn (const fs::path& folder)
{
    fs::path found;
    std::error_code e;
    for (const auto& f : fs::directory_iterator (folder, e))
        if (f.path().extension() == ".flac")
            found = f.path();
    return found;
}

void writeTake (const fs::path& file, unsigned seed)
{
    const auto all = patterns (false);
    const auto made = makeUp (*std::find_if (all.begin(), all.end(), [] (const Pattern& p) { return p.beatsInBar == 4; }), 110.0, seed);
    std::vector<float> sound ((size_t) made.audio.frames);
    for (int i = 0; i < made.audio.frames; ++i)
        sound[(size_t) i] = made.audio.at (0, i);
    tools::writeWav (file.string(), sound, sound, (int) made.audio.sampleRate);
}

} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
        return 1;
    const fs::path exe = fs::absolute (argv[1]);
    const std::string picture = argc > 2 ? argv[2] : "";

    PWSTR local = nullptr;
    SHGetKnownFolderPath (FOLDERID_LocalAppData, 0, nullptr, &local);
    const fs::path folder = fs::path (local) / "Tahdistin", kept = folder / "Latest take", state = kept / "Latest take.tahdistin";
    CoTaskMemFree (local);
    if (fs::exists (folder))
    {
        std::printf ("%s is somebody's.\n", folder.string().c_str());
        return 1;
    }
    const fs::path temp = fs::temp_directory_path() / "tahdistin app host";
    fs::create_directories (temp);
    const fs::path first = temp / "first take.wav", second = temp / "second take.wav";
    writeTake (first, 7u);
    writeTake (second, 8u);
    // The file with what was done to the take grows once the beat is known.
    auto counted = [&] { std::error_code e; return fs::file_size (state, e) > 2000 && ! e; };

    std::puts ("The first start, with a file");
    Picture before;
    {
        Program app (exe, first.wstring());
        checkTime ([&] { return app.shows(); }, app.started, "its window is there after %.2f s");
        checkTime ([&] { return until ([&] { return fs::exists (state) && ! recordingIn (kept).empty(); }, 60.0); }, app.started, "the take is loaded and kept after %.1f s");
        Sleep (1500);
        check (! counted(), "as it came in");
        const double asked = now();
        app.click (417, 472);                           // Find the beat
        checkTime ([&] { return until (counted, 60.0); }, asked, "Find the beat works, and that is kept too after %.1f s");
        const fs::path recording = recordingIn (kept);
        Sleep (1500);
        const Picture one = pictureOf (app.window());
        // Windows counts in steps of 16 ms, so four of them that fell on this program are 1.5 %. What it costs all the
        // time is there at every look, and whatever is only being finished isn't.
        double idle = 1.0;
        for (int look = 0; look < 3 && idle >= 0.01; ++look)
        {
            const double busy = app.cpuSeconds();
            Sleep (4000);
            idle = std::min (idle, (app.cpuSeconds() - busy) / 4.0);
        }
        check (idle < 0.01, "%.2f %% of a core while nothing happens", 100.0 * idle);

        std::puts ("Started once more, with another file");
        Program again (exe, second.wstring());
        check (again.ends (10.0) && again.exitCode() == 0 && app.runs(), "goes over to the one that runs");
        check (until ([&] { return recordingIn (kept) != recording; }, 20.0), "which opens the file");
        std::printf ("  its window is %s\n", GetForegroundWindow() == app.window() ? "in front" : "not in front");
        Sleep (2500);
        before = pictureOf (app.window());
        if (! picture.empty())
            savePicture (before, picture);
        check (difference (one, before) > 0.01, "and shows it (%.0f %% of its picture is different)", 100.0 * difference (one, before));
        check (std::abs (before.width * 764 - before.height * 1100) <= 1100, "the case fills the window, %d x %d", before.width, before.height);

        const double closed = now();
        PostMessageW (app.window(), WM_CLOSE, 0, 0);
        checkTime ([&] { return app.ends (10.0) && app.exitCode() == 0; }, closed, "closes in %.2f s");
    }

    std::puts ("The next start");
    {
        Program app (exe);
        checkTime ([&] { return app.shows(); }, app.started, "its window is there after %.2f s");
        Sleep (4000);
        const Picture after = pictureOf (app.window());
        const double other = difference (before, after);
        check (other < 0.001, "with the same take to see (%.2f %% of its picture is different)", 100.0 * other);
        if (other >= 0.001 && ! picture.empty())
            savePicture (after, picture + ".again.bmp");

        const bool hasInput = waveInGetNumDevs() > 0;
        const fs::path recording = recordingIn (kept);
        app.press ('R');
        Sleep (1500);
        const Picture third = pictureOf (app.window());
        if (! picture.empty())
            savePicture (third, picture + ".record.bmp");
        app.press (VK_SPACE);
        if (hasInput)
            check (difference (after, third) > 0.01 && until ([&] { return recordingIn (kept) != recording; }, 10.0), "R records, and the space bar ends it");
        else
            check (app.runs() && recordingIn (kept) == recording, "R changes nothing without a sound card");
        Sleep (500);
        app.press (VK_SPACE);
        Sleep (1000);
        check (app.runs(), "the space bar plays, or says why not");

        DWORD_PTR may = 0;
        const double closed = now();
        SendMessageTimeoutW (app.window(), WM_QUERYENDSESSION, 0, 0, SMTO_NORMAL, 10000, &may);
        checkTime ([&] { return may == 1 && app.ends (10.0) && app.exitCode() == 0; }, closed, "makes way when Windows shuts down, in %.2f s");
    }
    check (fs::exists (state) && ! recordingIn (kept).empty(), "and the take is still kept");

    fs::remove_all (folder);
    fs::remove_all (temp);
    std::printf ("%d failed\n", failures);
    return failures > 0 ? 1 : 0;
}
