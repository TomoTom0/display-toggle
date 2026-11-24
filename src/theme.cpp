#include "theme.h"
#include <dwmapi.h>
#include <cstdio>

// Minimum Windows 10 1809 (build 17763)
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

AppTheme g_theme = AppTheme::Light;

// Cached brushes (created on demand, cleaned up by ThemeCleanup)
static HBRUSH s_bgBrush = NULL;
static HBRUSH s_controlBgBrush = NULL;
static HBRUSH s_statusBgBrush = NULL;

// Light theme colors
static const ThemeColors LIGHT = {
    /* bg */                  RGB(243, 243, 246),
    /* text */                RGB(30, 30, 30),
    /* textDim */             RGB(120, 120, 120),
    /* border */              RGB(200, 200, 200),
    /* controlBg */           RGB(255, 255, 255),
    /* controlBorder */       RGB(200, 200, 200),
    /* accent */              RGB(0, 90, 200),
    /* monitorActive */       RGB(185, 204, 242),
    /* monitorActiveBorder */ RGB(74, 125, 212),
    /* monitorPrimary */      RGB(168, 221, 181),
    /* monitorPrimaryBorder */RGB(43, 158, 91),
    /* monitorDragged */      RGB(255, 230, 180),
    /* monitorDraggedBorder */RGB(220, 150, 50),
    /* monitorInactive */     RGB(220, 220, 220),
    /* monitorInactiveBorder*/RGB(150, 150, 150),
    /* statusBg */            RGB(243, 243, 246),
    /* statusBorder */        RGB(210, 210, 210),
    /* statusText */          RGB(60, 60, 60),
};

// Dark theme colors
static const ThemeColors DARK = {
    /* bg */                  RGB(32, 32, 32),
    /* text */                RGB(220, 220, 220),
    /* textDim */             RGB(140, 140, 140),
    /* border */              RGB(60, 60, 60),
    /* controlBg */           RGB(47, 47, 51),
    /* controlBorder */       RGB(70, 70, 70),
    /* accent */              RGB(100, 160, 255),
    /* monitorActive */       RGB(46, 68, 104),
    /* monitorActiveBorder */ RGB(96, 144, 224),
    /* monitorPrimary */      RGB(32, 80, 58),
    /* monitorPrimaryBorder */RGB(64, 172, 116),
    /* monitorDragged */      RGB(80, 60, 30),
    /* monitorDraggedBorder */RGB(200, 150, 60),
    /* monitorInactive */     RGB(50, 50, 50),
    /* monitorInactiveBorder*/RGB(80, 80, 80),
    /* statusBg */            RGB(32, 32, 32),
    /* statusBorder */        RGB(60, 60, 60),
    /* statusText */          RGB(180, 180, 180),
};

// Per-display tile palettes (see theme.h). Light: deep tones on a
// white panel. Dark: the same hues lowered, with borders lifted
// so the edges still read on a dark panel.
static const TileColor LIGHT_TILES[6] = {
    { RGB(47, 168, 79),   RGB(33, 128, 60) },    // green
    { RGB(46, 107, 230),  RGB(33, 82, 184) },    // blue
    { RGB(122, 90, 248),  RGB(95, 66, 214) },    // violet
    { RGB(224, 122, 10),  RGB(190, 100, 4) },    // amber
    { RGB(222, 75, 122),  RGB(192, 50, 96) },    // rose
    { RGB(12, 166, 160),  RGB(8, 128, 124) },    // teal
};
static const TileColor DARK_TILES[6] = {
    { RGB(38, 128, 64),   RGB(56, 168, 92) },
    { RGB(52, 96, 178),   RGB(84, 132, 224) },
    { RGB(106, 80, 200),  RGB(140, 112, 238) },
    { RGB(178, 102, 10),  RGB(216, 140, 40) },
    { RGB(172, 58, 96),   RGB(214, 92, 132) },
    { RGB(10, 128, 122),  RGB(32, 168, 160) },
};

TileColor ThemeGetTileColor(int slot) {
    int s = slot % 6;
    if (s < 0) s += 6;
    return (g_theme == AppTheme::Dark ? DARK_TILES : LIGHT_TILES)[s];
}

static void InvalidateBrushes() {
    if (s_bgBrush) { DeleteObject(s_bgBrush); s_bgBrush = NULL; }
    if (s_controlBgBrush) { DeleteObject(s_controlBgBrush); s_controlBgBrush = NULL; }
    if (s_statusBgBrush) { DeleteObject(s_statusBgBrush); s_statusBgBrush = NULL; }
}

void ThemeInit() {
    HKEY hKey;
    DWORD value = 1;
    LSTATUS openResult = RegOpenKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        0, KEY_READ, &hKey);
    LSTATUS queryResult = -1;
    DWORD type = 0;
    if (openResult == ERROR_SUCCESS) {
        DWORD size = sizeof(DWORD);
        queryResult = RegQueryValueExW(hKey, L"AppsUseLightTheme", NULL, &type,
                         (LPBYTE)&value, &size);
        RegCloseKey(hKey);
    }
    g_theme = (value == 0) ? AppTheme::Dark : AppTheme::Light;

    InvalidateBrushes();
}

bool ThemeHandleSettingChange(LPARAM lParam) {
    const wchar_t* section = (const wchar_t*)lParam;
    if (section && wcscmp(section, L"ImmersiveColorSet") == 0) {
        ThemeInit();
        return true;
    }
    return false;
}

void ThemeApplyDarkTitleBar(HWND hwnd) {
    if (g_theme == AppTheme::Dark) {
        BOOL value = TRUE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &value, sizeof(value));
    } else {
        BOOL value = FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &value, sizeof(value));
    }
}

const ThemeColors& ThemeGetColors() {
    return (g_theme == AppTheme::Dark) ? DARK : LIGHT;
}

HBRUSH ThemeGetBgBrush() {
    if (!s_bgBrush) {
        s_bgBrush = CreateSolidBrush(ThemeGetColors().bg);
    }
    return s_bgBrush;
}

HBRUSH ThemeGetControlBgBrush() {
    if (!s_controlBgBrush) {
        s_controlBgBrush = CreateSolidBrush(ThemeGetColors().controlBg);
    }
    return s_controlBgBrush;
}

HBRUSH ThemeGetStatusBgBrush() {
    if (!s_statusBgBrush) {
        s_statusBgBrush = CreateSolidBrush(ThemeGetColors().statusBg);
    }
    return s_statusBgBrush;
}

void ThemeCleanup() {
    InvalidateBrushes();
}
