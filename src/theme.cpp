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
    /* bg */                  RGB(255, 255, 255),
    /* text */                RGB(30, 30, 30),
    /* textDim */             RGB(120, 120, 120),
    /* border */              RGB(200, 200, 200),
    /* controlBg */           RGB(255, 255, 255),
    /* controlBorder */       RGB(200, 200, 200),
    /* accent */              RGB(0, 90, 200),
    /* monitorActive */       RGB(200, 220, 255),
    /* monitorActiveBorder */ RGB(80, 120, 200),
    /* monitorPrimary */      RGB(180, 230, 200),
    /* monitorPrimaryBorder */RGB(50, 150, 100),
    /* monitorDragged */      RGB(255, 230, 180),
    /* monitorDraggedBorder */RGB(220, 150, 50),
    /* monitorInactive */     RGB(220, 220, 220),
    /* monitorInactiveBorder*/RGB(150, 150, 150),
    /* statusBg */            RGB(240, 240, 240),
    /* statusBorder */        RGB(210, 210, 210),
    /* statusText */          RGB(60, 60, 60),
};

// Dark theme colors
static const ThemeColors DARK = {
    /* bg */                  RGB(32, 32, 32),
    /* text */                RGB(220, 220, 220),
    /* textDim */             RGB(140, 140, 140),
    /* border */              RGB(60, 60, 60),
    /* controlBg */           RGB(32, 32, 32),
    /* controlBorder */       RGB(70, 70, 70),
    /* accent */              RGB(100, 160, 255),
    /* monitorActive */       RGB(40, 60, 90),
    /* monitorActiveBorder */ RGB(80, 130, 210),
    /* monitorPrimary */      RGB(30, 70, 55),
    /* monitorPrimaryBorder */RGB(60, 160, 110),
    /* monitorDragged */      RGB(80, 60, 30),
    /* monitorDraggedBorder */RGB(200, 150, 60),
    /* monitorInactive */     RGB(50, 50, 50),
    /* monitorInactiveBorder*/RGB(80, 80, 80),
    /* statusBg */            RGB(32, 32, 32),
    /* statusBorder */        RGB(60, 60, 60),
    /* statusText */          RGB(180, 180, 180),
};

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

    // Debug: write detection result to tmp/theme_debug.txt
    {
        char buf[512];
        int len = snprintf(buf, sizeof(buf),
            "openResult=%ld queryResult=%ld type=%lu value=%lu g_theme=%d\n",
            (long)openResult, (long)queryResult,
            (unsigned long)type, (unsigned long)value,
            (int)g_theme);
        FILE* f = fopen("tmp/theme_debug.txt", "w");
        if (f) { fwrite(buf, 1, len, f); fclose(f); }
    }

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
