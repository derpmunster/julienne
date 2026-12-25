/*
  ==============================================================================
    Julienne - Check.h

    The little that the test programs need instead of a framework. Include it in
    one file per program: it replaces operator new, to count allocations.
  ==============================================================================
*/
#pragma once

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <new>

// Counts every allocation in the program, so that the audio path can prove it makes none.
static std::atomic<long> allocations { 0 };

// Inlined into a caller, one half of a pair may look to the compiler like a mix-up with malloc.
#if defined (_MSC_VER)
 #define KEEP_AS_CALL __declspec (noinline)
#else
 #define KEEP_AS_CALL __attribute__ ((noinline))
#endif

KEEP_AS_CALL void* operator new (std::size_t size)
{
    ++allocations;
    if (void* p = std::malloc (size > 0 ? size : 1))
        return p;
    throw std::bad_alloc();
}

KEEP_AS_CALL void operator delete (void* p) noexcept { std::free (p); }
KEEP_AS_CALL void operator delete (void* p, std::size_t) noexcept { std::free (p); }

namespace julienne::tests
{

inline int failures = 0;

inline void check (bool ok, const char* format, ...)
{
    char text[400];
    va_list args;
    va_start (args, format);
    std::vsnprintf (text, sizeof text, format, args);
    va_end (args);
    std::printf ("  %s  %s\n", ok ? "pass" : "FAIL", text);
    failures += ok ? 0 : 1;
}

} // namespace julienne::tests
