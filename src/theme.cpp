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
    /* stageTop */            RGB(176, 192, 242),
    /* stageBottom */         RGB(251, 213, 186),
    /* glass */               RGB(238, 241, 251),
    /* bezel */               RGB(24, 24, 30),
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
    /* stageTop */            RGB(23, 25, 43),
    /* stageBottom */         RGB(44, 33, 41),
    /* glass */               RGB(37, 37, 43),
    /* bezel */               RGB(6, 6, 8),
};

// Per-display screen gradients for the canvas design: aurora-like
// pairs (indigo, teal-to-pink, peach-to-violet, mint-to-blue,
// rose-to-purple, sky-to-green). The dark set is the same hues
// lowered. A display's slot is its index in the arrangement.
static const TileGradient TILE_GRADIENTS_LIGHT[] = {
    { RGB(106, 123, 240), RGB(74, 63, 184) },
    { RGB(31, 158, 143),  RGB(217, 139, 184) },
    { RGB(242, 165, 107), RGB(143, 111, 216) },
    { RGB(87, 201, 163),  RGB(125, 155, 224) },
    { RGB(224, 104, 138), RGB(122, 79, 208) },
    { RGB(63, 143, 210),  RGB(53, 181, 138) },
};
static const TileGradient TILE_GRADIENTS_DARK[] = {
    { RGB(76, 88, 172),  RGB(53, 45, 132) },
    { RGB(22, 114, 103), RGB(156, 100, 132) },
    { RGB(174, 119, 77), RGB(103, 80, 156) },
    { RGB(63, 145, 117), RGB(90, 112, 161) },
    { RGB(161, 75, 99),  RGB(88, 57, 150) },
    { RGB(45, 103, 151), RGB(38, 130, 99) },
};

const TileGradient& ThemeGetTileGradient(int slot) {
    const int n = (int)(sizeof(TILE_GRADIENTS_LIGHT) / sizeof(TILE_GRADIENTS_LIGHT[0]));
    int i = slot % n;
    if (i < 0) i += n;
    return (g_theme == AppTheme::Dark) ? TILE_GRADIENTS_DARK[i]
                                       : TILE_GRADIENTS_LIGHT[i];
}

static HBRUSH s_glassBrush = NULL;

static void InvalidateBrushes() {
    if (s_bgBrush) { DeleteObject(s_bgBrush); s_bgBrush = NULL; }
    if (s_controlBgBrush) { DeleteObject(s_controlBgBrush); s_controlBgBrush = NULL; }
    if (s_statusBgBrush) { DeleteObject(s_statusBgBrush); s_statusBgBrush = NULL; }
    if (s_glassBrush) { DeleteObject(s_glassBrush); s_glassBrush = NULL; }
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

HBRUSH ThemeGetGlassBrush() {
    if (!s_glassBrush) {
        s_glassBrush = CreateSolidBrush(ThemeGetColors().glass);
    }
    return s_glassBrush;
}

void ThemeCleanup() {
    InvalidateBrushes();
}
