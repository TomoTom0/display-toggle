#pragma once
#include <windows.h>

enum class AppTheme { Light, Dark };

// Current active theme
extern AppTheme g_theme;

// Initialize theme detection (from registry)
void ThemeInit();

// Check if system theme changed (call from WM_SETTINGCHANGE)
bool ThemeHandleSettingChange(LPARAM lParam);

// Apply dark title bar to a window
void ThemeApplyDarkTitleBar(HWND hwnd);

// Themed color palette
struct ThemeColors {
    COLORREF bg;
    COLORREF text;
    COLORREF textDim;
    COLORREF border;
    COLORREF controlBg;
    COLORREF controlBorder;
    COLORREF accent;
    COLORREF monitorActive;
    COLORREF monitorActiveBorder;
    COLORREF monitorPrimary;
    COLORREF monitorPrimaryBorder;
    COLORREF monitorDragged;
    COLORREF monitorDraggedBorder;
    COLORREF monitorInactive;
    COLORREF monitorInactiveBorder;
    COLORREF statusBg;
    COLORREF statusBorder;
    COLORREF statusText;
};

// Get current theme colors
const ThemeColors& ThemeGetColors();

// Per-display tile colours, by display number (slot cycles every
// six). Deep, slightly muted tones made for white text - the
// modern calendar/widget register - rather than pale pastels:
// each display keeps its own colour identity, and the pair is
// fill + its deeper border/chip tone.
struct TileColor {
    COLORREF fill;
    COLORREF border;
};
TileColor ThemeGetTileColor(int slot);

// Get themed background brush (cached, do not DeleteObject)
HBRUSH ThemeGetBgBrush();
HBRUSH ThemeGetControlBgBrush();
HBRUSH ThemeGetStatusBgBrush();

// Cleanup cached brushes
void ThemeCleanup();
