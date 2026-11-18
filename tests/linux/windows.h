#pragma once
// Minimal Win32 type shim so the platform-independent parts of the code
// (coord_util) and their tests build and run on Linux. This is NOT a
// Windows API implementation: only the plain types used by coord_util.h
// are provided. wchar_t is 4 bytes here (2 on Windows), so tests that
// depend on the on-disk profile format must not use this shim.
#include <cstdint>
#include <cstddef>
typedef long LONG;
typedef uint32_t UINT32;
typedef uint32_t DWORD;
typedef int BOOL;
struct POINT { LONG x; LONG y; };
struct RECT { LONG left; LONG top; LONG right; LONG bottom; };
