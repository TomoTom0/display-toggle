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
    // Canvas composition (the floating-screens design): the
    // window ground is a gradient between these two, the floating
    // surfaces (profile rail, toolbar, chips) are glass, and each
    // monitor tile is a screen in a bezel of this colour.
    COLORREF stageTop;
    COLORREF stageBottom;
    COLORREF glass;
    COLORREF bezel;
};

// One display's screen gradient in the canvas design, chosen by
// the display's slot (index in the arrangement; cycles).
struct TileGradient {
    COLORREF top;
    COLORREF bottom;
};
const TileGradient& ThemeGetTileGradient(int slot);

// Get current theme colors
const ThemeColors& ThemeGetColors();

// Get themed background brush (cached, do not DeleteObject)
HBRUSH ThemeGetBgBrush();
HBRUSH ThemeGetControlBgBrush();
HBRUSH ThemeGetStatusBgBrush();
HBRUSH ThemeGetGlassBrush();

// Cleanup cached brushes
void ThemeCleanup();
