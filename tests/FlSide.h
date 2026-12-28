/*
  ==============================================================================
    Julienne - FlSide.h

    What the stand-ins for FL Studio have in common: a host that answers nothing,
    FL's window loop, a project file in memory, and a picture of the window.
    Include it in one file per program.
  ==============================================================================
*/
#pragma once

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

#include <cstring>
#include <fstream>
#include <functional>
#include <vector>

namespace julienne::tests
{

/** Everything that a plugin rarely asks for. */
struct QuietHost : TFruityPlugHost
{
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
inline void pump (int milliseconds)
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

inline bool waitFor (const std::function<bool()>& done)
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

#ifdef _WIN32
inline void savePicture (HWND window, const char* path)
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
#endif

} // namespace julienne::tests
