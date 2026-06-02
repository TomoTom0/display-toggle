#pragma once
#include <windows.h>

// Current DPI scale factor (96 DPI = 1.0)
extern float g_dpiScale;

// Scale a pixel value by current DPI
inline int Dpi(int pixels) {
    return (int)(pixels * g_dpiScale);
}

// Initialize DPI from a window handle
void DpiInit(HWND hwnd);

// Update DPI scale from WM_DPICHANGED wParam
void DpiUpdate(WPARAM wParam);

// Create a DPI-aware font
HFONT DpiCreateFont(int basePointSize, int weight);
