/*
  ==============================================================================
    Julienne - Picture.h

    What a window looks like on Windows, and as a BMP. Include <windows.h>
    before it.
  ==============================================================================
*/
#pragma once

#ifdef _WIN32

#include <fstream>
#include <string>
#include <vector>

namespace julienne::tests
{

struct Picture
{
    int width = 0, height = 0;
    std::vector<DWORD> pixels;                                  // 0x00rrggbb, from the top left
};

inline Picture pictureOf (HWND window)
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
    Picture p { (int) r.right, (int) r.bottom, {} };
    if (bits != nullptr)
        p.pixels.assign (static_cast<const DWORD*> (bits), static_cast<const DWORD*> (bits) + (size_t) p.width * (size_t) p.height);
    DeleteDC (memory);
    DeleteObject (bitmap);
    ReleaseDC (window, screen);
    return p;
}

inline void savePicture (const Picture& p, const std::string& path)
{
    const DWORD size = (DWORD) (p.pixels.size() * 4);
    const BITMAPFILEHEADER header { 0x4d42, 54 + size, 0, 0, 54 };
    const BITMAPINFOHEADER info { sizeof (BITMAPINFOHEADER), p.width, -p.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    std::ofstream out (path, std::ios::binary);
    out.write ((const char*) &header, 14);
    out.write ((const char*) &info, 40);
    out.write ((const char*) p.pixels.data(), size);
}

inline void savePicture (HWND window, const std::string& path) { savePicture (pictureOf (window), path); }

} // namespace julienne::tests

#endif
