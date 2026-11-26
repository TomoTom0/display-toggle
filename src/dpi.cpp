#define _WIN32_WINNT 0x0A00
#include "dpi.h"

float g_dpiScale = 1.0f;

void DpiInit(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    g_dpiScale = dpi / 96.0f;
}

void DpiUpdate(WPARAM wParam) {
    UINT dpi = LOWORD(wParam);
    g_dpiScale = dpi / 96.0f;
}

HFONT DpiCreateFont(int basePointSize, int weight) {
    int scaledHeight = -(int)(basePointSize * g_dpiScale);
    return CreateFontW(scaledHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
        L"Segoe UI Variable Text");
}
