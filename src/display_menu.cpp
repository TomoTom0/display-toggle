#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <map>
#include <memory>
#include <thread>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include "display_toggle_core.h"
#include "history.h"
#include "coord_util.h"
#include "dpi.h"
#include "theme.h"
#include "app_update.h"

#pragma comment(lib, "User32.lib")
#pragma comment(lib, "Comctl32.lib")

// --- Resource ID ---
#define IDI_APP 101

// --- Control IDs ---
#define IDC_LIST_PROFILES     1001
#define IDC_STATUS_TEXT       1002
#define IDC_LAYOUT            1003
#define IDC_LBL_DETAILS       1005
#define IDC_DETAILS_LIST      1006
#define IDC_TAB_MAIN          1007
#define IDC_EDIT_PROFILE_NAME 1010
#define IDC_BTN_SAVE          1011
#define IDC_BTN_LOAD          1012
#define IDC_BTN_EDIT          1013
#define IDC_BTN_REFRESH       1014
#define IDC_BTN_ADV           1015
#define IDC_TITLE             1016
#define IDC_BTN_MIN           1017
#define IDC_BTN_MAX           1018
#define IDC_BTN_CLOSE         1019

// Menu IDs
#define IDM_EDIT_OVERWRITE    2011
#define IDM_EDIT_SAVE_NEW     2012
#define IDM_EDIT_LOAD_IGNORE  2013
#define IDM_EDIT_LAYOUT       2014
#define IDM_EDIT_COPY         2005
#define IDM_EDIT_RENAME       2006
#define IDM_EDIT_DELETE       2007
#define IDM_ADV_HISTORY       2010
#define IDM_ADV_CHECK_UPDATE  2015
#define IDM_APP_VERSION       2016

// Editor IDs
#define IDC_EDITOR_APPLY      5001
#define IDC_EDITOR_SAVE       5002
#define IDC_EDITOR_CANCEL     5003
#define IDC_EDITOR_SET_MAIN   5004

// Dialog IDs
#define IDC_EDIT_NAME         3001
#define IDC_BTN_OK            3002

// History dialog IDs
#define IDC_HIST_LIST         4001
#define IDC_HIST_PREVIEW      4002
#define IDC_HIST_RESTORE      4003

// Update dialog IDs and worker-thread completion messages
#define IDC_UPDATE_TEXT       6001
#define IDC_UPDATE_APPLY      6002
#define IDC_UPDATE_RELEASES   6003
#define WM_UPDATE_CHECK_DONE  (WM_APP + 41)
#define WM_UPDATE_APPLY_DONE  (WM_APP + 42)
#define WM_STARTUP_UPDATE_DONE (WM_APP + 43)

static HINSTANCE g_hInst;
static HWND g_hMainWnd;

static HWND g_hProfileList;
static HWND g_hLayout;
static HWND g_hTab;
static HWND g_hDetailsList;
static HWND g_hEditProfileName;
static HWND g_hBtnSave;
static HWND g_hBtnLoad;
static HWND g_hBtnEdit;
static HWND g_hBtnAdv;
// Set by the background update check that runs after startup when
// the .appinstaller source has a newer package: the menu button
// then carries a badge dot, and its popup's Check updates item is
// tinted. Nothing about the check ever puts a window in front of
// the launch.
static bool g_updateBadge = false;
static HWND g_hBtnMin;
static HWND g_hBtnMax;
static HWND g_hBtnClose;
static HWND g_hTooltip;
// The glass surfaces of the canvas design, set by WM_SIZE and
// painted (or shadowed) in WM_PAINT: the header bar across the
// top, the profile rail, and the details bar.
static RECT g_panelRect = {};
static RECT g_fieldRect = {};
static RECT g_headerRect = {};

static RECT g_railRect = {};
static RECT g_detailRect = {};
// The profile list's original window proc, replaced by
// ProfileListProc so the rail surface paints as glass.
static WNDPROC g_profileListOldProc = nullptr;
// Profile-card row height (already DPI-scaled), fitted by WM_SIZE
// so the cards fill the left column like the design sample's do.
static int g_cardItemHeight = 66;

// --- The rail's own scrollbar -------------------------------------
// The rail used to rely on the stock listbox's WS_VSCROLL bar: an
// OS-drawn flat #F0F0F0 slab with square corners running the full
// height of a frosted-glass, rounded-corner surface, its idle
// thumb a 3 px grey hairline - and, because the bar came and went
// with the profile count, the cards and names changed width by
// the bar's 21 px whenever it appeared. The user rejected that
// bar outright, so the list is now created WITHOUT WS_VSCROLL
// (its scrolling - top index, keyboard, drag-select - does not
// depend on the bar) and ProfileListProc draws and operates a
// glass-matched bar itself: a translucent groove and thumb inset
// inside the rail's rounded outline, widening and taking the
// accent colour while hovered or dragged. A strip at the right
// of the client area is reserved for the bar at all times, so a
// card's width - and the name's - is the same whether the bar is
// showing or not.
static int RailBarReserve() { return Dpi(16); }

static bool g_railBarHover = false;
static bool g_railBarDrag = false;
static int g_railBarGrabDy = 0;    // pointer y minus thumb top, at grab
static int g_railBarWheelRem = 0;  // sub-notch wheel delta carried over

struct RailBarMetrics {
    bool active = false;  // the content overflows the client height
    RECT strip = {};      // the reserved zone at the client's right
    RECT track = {};      // the groove the thumb travels in
    RECT thumb = {};      // the thumb's current rectangle
    int itemH = 0;
    int maxTop = 0;       // largest top index that fills the rail
    int page = 1;         // items per page step (track click)
};

// Fills m from the list's current state. Returns false when the
// list is not ready (no items yet); m.active says whether a bar
// is needed at all.
static bool RailBarCompute(HWND hwnd, RailBarMetrics& m) {
    m = RailBarMetrics{};
    if (!hwnd) return false;
    RECT crc;
    GetClientRect(hwnd, &crc);
    int count = (int)SendMessageW(hwnd, LB_GETCOUNT, 0, 0);
    if (count <= 0) return false;
    int itemH = (int)SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
    if (itemH <= 0) itemH = g_cardItemHeight;
    if (itemH <= 0) return false;
    m.itemH = itemH;
    m.strip = { crc.right - RailBarReserve(), crc.top, crc.right,
                crc.bottom };
    int contentH = count * itemH;
    int viewH = crc.bottom - crc.top;
    m.page = viewH / itemH;
    if (m.page < 1) m.page = 1;
    if (contentH <= viewH) return true;  // no bar; the strip stays empty
    m.active = true;
    int maxOffset = contentH - viewH;
    m.maxTop = (maxOffset + itemH - 1) / itemH;
    int cx = (m.strip.left + m.strip.right) / 2;
    int trackW = Dpi(6);
    m.track = { cx - trackW / 2, crc.top + Dpi(10),
                cx - trackW / 2 + trackW, crc.bottom - Dpi(10) };
    int trackH = m.track.bottom - m.track.top;
    int thumbH = trackH * viewH / contentH;
    if (thumbH < Dpi(24)) thumbH = Dpi(24);
    if (thumbH > trackH) thumbH = trackH;
    int top = (int)SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0);
    int offset = top * itemH;
    if (offset > maxOffset) offset = maxOffset;
    int thumbTop = m.track.top;
    if (maxOffset > 0 && trackH > thumbH)
        thumbTop += (int)((long long)(trackH - thumbH) * offset / maxOffset);
    int thumbW = (g_railBarDrag || g_railBarHover) ? Dpi(12) : Dpi(8);
    m.thumb = { cx - thumbW / 2, thumbTop, cx - thumbW / 2 + thumbW,
                thumbTop + thumbH };
    return true;
}

// Invalidates only the bar's strip; the cards redraw their glass
// themselves, so a hover change costs one narrow repaint.
static void RailBarInvalidate(HWND hwnd) {
    RailBarMetrics m;
    if (!RailBarCompute(hwnd, m)) return;
    InvalidateRect(hwnd, &m.strip, FALSE);
}
static HFONT g_hFont;
static HFONT g_hFontBold;
static bool g_nameEditFocused = false;

// One profile-list entry as drawn data: the profile's own saved
// arrangement (for the card's miniature diagram) and, per display,
// whether it is available in the current setup. The list shows the
// arrangement itself instead of spelling the counts out in text.
struct ProfileCardData {
    std::wstring name;
    bool isPresent = false;
    std::vector<DisplayInfo> displays;
    std::vector<char> available;
};
static std::vector<ProfileCardData> g_profileCards;
// The largest arrangement extent across all cards: card thumbnails
// share one scale (set in RefreshProfileList), so a single-display
// profile does not balloon to fill its card.
static LONG g_cardGlyphMaxW = 0;
static LONG g_cardGlyphMaxH = 0;
static HICON g_hIconApp;
static HICON g_hIconSm;

static std::vector<DisplayInfo> g_currentDisplays;
static std::vector<DisplayInfo> g_presentDisplays;
static std::wstring g_selectedProfile;
static bool g_isPresentSelected = true;

// --- Font helpers ---

static void CreateFonts() {
    HFONT hNew = DpiCreateFont(14, FW_NORMAL);
    HFONT hNewBold = DpiCreateFont(14, FW_BOLD);
    if (g_hFont) DeleteObject(g_hFont);
    if (g_hFontBold) DeleteObject(g_hFontBold);
    g_hFont = hNew;
    g_hFontBold = hNewBold;
}

static void SetFont(HWND hwnd) {
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_hFont, TRUE);
}

static void SetFontBold(HWND hwnd) {
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
}

// Re-apply font to all known child controls of main window
static void ReapplyFonts() {
    if (g_hProfileList) SendMessageW(g_hProfileList, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hDetailsList) SendMessageW(g_hDetailsList, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hEditProfileName) SendMessageW(g_hEditProfileName, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnSave) SendMessageW(g_hBtnSave, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnLoad) SendMessageW(g_hBtnLoad, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnEdit) SendMessageW(g_hBtnEdit, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnAdv) SendMessageW(g_hBtnAdv, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnMin) SendMessageW(g_hBtnMin, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnMax) SendMessageW(g_hBtnMax, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hBtnClose) SendMessageW(g_hBtnClose, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    if (g_hTab) SendMessageW(g_hTab, WM_SETFONT, (WPARAM)g_hFont, TRUE);
}

// --- Control helpers ---

static HWND CreateBtn(HWND parent, const wchar_t* text, int id, int x, int y, int w, int h) {
    HWND btn = CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(btn);
    return btn;
}

// Owner-drawn flat button used by the main window: a rounded
// surface with an icon glyph and a label, no classic bevel. The
// glyph is chosen by control id in ButtonGlyph().
static HWND CreateIconBtn(HWND parent, const wchar_t* text, int id, int x, int y, int w, int h) {
    HWND btn = CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(btn);
    return btn;
}

static const wchar_t* ButtonGlyph(int id) {
    switch (id) {
    case IDC_BTN_SAVE:    return L"\uE74E";  // Save
    case IDC_BTN_LOAD:    return L"\uE8B5";  // Import: an arrow brought in,
                                             // not down - the E896 download
                                             // arrow read as a file download,
                                             // not as loading a profile.
    case IDC_BTN_EDIT:    return L"\uE70F";  // Edit
    case IDC_BTN_ADV:     return L"\uE700";  // GlobalNavButton (opens the app menu)
    case IDC_BTN_MIN:     return L"\uE921";  // ChromeMinimize
    case IDC_BTN_MAX:     return L"\uE922";  // ChromeMaximize
    case IDC_BTN_CLOSE:   return L"\uE8BB";  // ChromeClose
    default:              return nullptr;
    }
}

static COLORREF BlendColor(COLORREF a, COLORREF b, double t) {
    return RGB((int)(GetRValue(a) * (1 - t) + GetRValue(b) * t),
               (int)(GetGValue(a) * (1 - t) + GetGValue(b) * t),
               (int)(GetBValue(a) * (1 - t) + GetBValue(b) * t));
}

// The name field's ground: the toolbar panel is frosted glass
// (a gradient of the theme glass tinted toward the stage
// colours), so a flat control-white field inside it read as a
// second, foreign rectangle. The field instead sits in the
// glass: the glass tinted further toward the stage's mid tone,
// deep enough against the panel's gradient to read as an inset.
// One cached brush, recreated when the colour changes (theme
// switches change it).
static COLORREF FieldColor() {
    const auto& colors = ThemeGetColors();
    COLORREF stageMid = BlendColor(colors.stageTop, colors.stageBottom, 0.5);
    return BlendColor(colors.glass, stageMid, 0.42);
}

static HBRUSH FieldBrush() {
    static HBRUSH br = NULL;
    static COLORREF brColor = (COLORREF)-1;
    COLORREF want = FieldColor();
    if (!br || brColor != want) {
        if (br) DeleteObject(br);
        br = CreateSolidBrush(want);
        brColor = want;
    }
    return br;
}

// --- Direct2D / DirectWrite rendering foundation ---
// The main window's own surfaces (the panel, the profile cards,
// the layout tiles, the owner-drawn buttons, the header title,
// the status line) render through Direct2D and DirectWrite
// rather than GDI: geometry is anti-aliased, shadows are
// alpha-blended layers, and text is DirectWrite's, in Segoe UI
// Variable. The standard controls (details list, tab control,
// dialogs, the editor's own frame) keep their native rendering.
// Coordinates are physical pixels throughout the app's layout,
// so the render target is held at 96 DPI: one unit is one pixel.

static ID2D1Factory* g_d2dFactory = nullptr;
static IDWriteFactory* g_dwFactory = nullptr;
static ID2D1DCRenderTarget* g_dcRT = nullptr;
// Ellipsis trimming signs, one per font family. The sign's glyph
// is rendered in the family of the format it was created from, so
// a single shared sign is a poisoned cache: whichever family is
// formatted first (in practice a Segoe Fluent Icons format, for a
// toolbar glyph) lends its font to every later text, and Fluent
// Icons has no U+2026 - every trimmed name then ended in the
// .notdef box instead of an ellipsis (rail names, stage tile
// names; measured on soyo, 2026-12-19, with a standalone
// DirectWrite probe: a Fluent-created sign reproduces the box on
// Variable Text, a Variable-created sign renders "..." fine).
static std::map<std::wstring, IDWriteInlineObject*> g_ellipsisSigns;

static bool D2DEnsure() {
    if (g_dcRT) return true;
    if (!g_d2dFactory &&
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2dFactory)))
        return false;
    if (!g_dwFactory &&
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
               __uuidof(IDWriteFactory),
               reinterpret_cast<IUnknown**>(&g_dwFactory))))
        return false;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                          D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE,
        D2D1_FEATURE_LEVEL_DEFAULT);
    if (FAILED(g_d2dFactory->CreateDCRenderTarget(&props, &g_dcRT)))
        return false;
    return true;
}

// Binds the shared DC render target to hdc and begins a drawing
// batch. bindRect must be anchored at (0,0) and cover the area
// being drawn; drawing coordinates are the DC's own. Returns
// nullptr when Direct2D is unavailable - callers then skip their
// custom painting (the surfaces are decorative, never fatal).
static ID2D1RenderTarget* D2DBegin(HDC hdc, const RECT& bindRect) {
    if (!D2DEnsure()) return nullptr;
    if (FAILED(g_dcRT->BindDC(hdc, &bindRect))) return nullptr;
    g_dcRT->BeginDraw();
    g_dcRT->SetTransform(D2D1::Matrix3x2F::Identity());
    return g_dcRT;
}

static void D2DEnd() {
    if (g_dcRT) g_dcRT->EndDraw();
}

static inline D2D1_RECT_F D2DRect(const RECT& rc) {
    return D2D1::RectF((float)rc.left, (float)rc.top,
                       (float)rc.right, (float)rc.bottom);
}

static inline D2D1_COLOR_F D2DColor(COLORREF c, float alpha = 1.0f) {
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f,
                        GetBValue(c) / 255.0f, alpha);
}

static ID2D1SolidColorBrush* D2DBrush(ID2D1RenderTarget* rt, COLORREF c,
                                      float a = 1.0f) {
    ID2D1SolidColorBrush* br = nullptr;
    rt->CreateSolidColorBrush(D2DColor(c, a), &br);
    return br;
}

static void D2DFillRounded(ID2D1RenderTarget* rt, const RECT& rc, float radius,
                           COLORREF c, float a = 1.0f) {
    ID2D1SolidColorBrush* br = D2DBrush(rt, c, a);
    if (!br) return;
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2DRect(rc), radius, radius), br);
    br->Release();
}

static void D2DStrokeRounded(ID2D1RenderTarget* rt, const RECT& rc, float radius,
                             COLORREF c, float width, float a = 1.0f,
                             ID2D1StrokeStyle* style = nullptr) {
    ID2D1SolidColorBrush* br = D2DBrush(rt, c, a);
    if (!br) return;
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2DRect(rc), radius, radius),
                             br, width, style);
    br->Release();
}

static void D2DFillRectC(ID2D1RenderTarget* rt, const RECT& rc, COLORREF c,
                         float a = 1.0f) {
    ID2D1SolidColorBrush* br = D2DBrush(rt, c, a);
    if (!br) return;
    rt->FillRectangle(D2DRect(rc), br);
    br->Release();
}

static void D2DFillEllipse(ID2D1RenderTarget* rt, const RECT& rc, COLORREF c,
                           float a = 1.0f) {
    ID2D1SolidColorBrush* br = D2DBrush(rt, c, a);
    if (!br) return;
    D2D1_ELLIPSE el = D2D1::Ellipse(
        D2D1::Point2F((rc.left + rc.right) / 2.0f, (rc.top + rc.bottom) / 2.0f),
        (rc.right - rc.left) / 2.0f, (rc.bottom - rc.top) / 2.0f);
    rt->FillEllipse(el, br);
    br->Release();
}

// A soft shadow: alpha-black silhouettes at growing offsets.
// Over any ground colour the layers accumulate into a blurred
// falloff - the thing GDI's hard-edged shade steps could not do.
static void D2DShadow(ID2D1RenderTarget* rt, const RECT& rc, float radius) {
    for (int i = 6; i >= 1; i--) {
        RECT sr = rc;
        OffsetRect(&sr, 0, Dpi(i));
        D2DFillRounded(rt, sr, radius, RGB(0, 0, 0), 0.028f);
    }
}

// A vertical two-stop gradient inside a rounded rectangle - the
// screen surface of a tile in the canvas design.
static void D2DFillGradientRounded(ID2D1RenderTarget* rt, const RECT& rc,
                                   float radius, COLORREF top, COLORREF bottom) {
    ID2D1GradientStopCollection* stops = nullptr;
    D2D1_GRADIENT_STOP gs[2] = {
        { 0.0f, D2DColor(top) },
        { 1.0f, D2DColor(bottom) },
    };
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops)) || !stops)
        return;
    ID2D1LinearGradientBrush* br = nullptr;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props = D2D1::LinearGradientBrushProperties(
        D2D1::Point2F((float)rc.left, (float)rc.top),
        D2D1::Point2F((float)rc.right, (float)rc.bottom));
    if (SUCCEEDED(rt->CreateLinearGradientBrush(props, stops, &br)) && br) {
        rt->FillRoundedRectangle(
            D2D1::RoundedRect(D2DRect(rc), radius, radius), br);
        br->Release();
    }
    stops->Release();
}

// A soft radial glow: a colour cloud that fades to nothing.
// The aurora ground of the chosen design is painterly - clouds
// of colour over a ramp - not a flat two-stop gradient.
static void D2DGlow(ID2D1RenderTarget* rt, float cx, float cy, float r,
                    COLORREF c, float peak) {
    D2D1_COLOR_F c0 = D2DColor(c);
    c0.a = peak;
    D2D1_COLOR_F c1 = D2DColor(c);
    c1.a = 0.0f;
    D2D1_GRADIENT_STOP gs[2] = { { 0.0f, c0 }, { 1.0f, c1 } };
    ID2D1GradientStopCollection* stops = nullptr;
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops)) || !stops)
        return;
    ID2D1RadialGradientBrush* br = nullptr;
    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES props =
        D2D1::RadialGradientBrushProperties(
            D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), r, r);
    if (SUCCEEDED(rt->CreateRadialGradientBrush(props, stops, &br)) && br) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), br);
        br->Release();
    }
    stops->Release();
}

// The stage: the canvas design's window ground - a diagonal
// ramp through violet and pink with soft colour clouds over it.
// The caller passes its own offset within the main window and
// the main window's size, so the main window and the layout pane
// (a child) paint one continuous ground with no seam at the
// pane's edge.
static void D2DFillStage(ID2D1RenderTarget* rt, const RECT& rc,
                         int originX, int originY, int fullW, int fullH) {
    const auto& colors = ThemeGetColors();
    COLORREF mid1 = BlendColor(colors.stageTop, RGB(169, 152, 226), 0.55f);
    COLORREF mid2 = BlendColor(RGB(241, 181, 208), colors.stageBottom, 0.45f);
    ID2D1GradientStopCollection* stops = nullptr;
    D2D1_GRADIENT_STOP gs[4] = {
        { 0.0f, D2DColor(colors.stageTop) },
        { 0.38f, D2DColor(mid1) },
        { 0.72f, D2DColor(mid2) },
        { 1.0f, D2DColor(colors.stageBottom) },
    };
    if (FAILED(rt->CreateGradientStopCollection(gs, 4, &stops)) || !stops)
        return;
    ID2D1LinearGradientBrush* br = nullptr;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props = D2D1::LinearGradientBrushProperties(
        D2D1::Point2F((float)-originX, (float)-originY),
        D2D1::Point2F((float)(fullW - originX), (float)(fullH - originY)));
    if (SUCCEEDED(rt->CreateLinearGradientBrush(props, stops, &br)) && br) {
        rt->FillRectangle(D2DRect(rc), br);
        br->Release();
    }
    stops->Release();
    // Colour clouds, positioned in full-window coordinates.
    float glowScale = (GetRValue(colors.stageTop) > 128) ? 1.0f : 0.35f;
    float W = (float)fullW, H = (float)fullH;
    D2DGlow(rt, W * 0.14f - originX, H * 1.04f - originY, W * 0.55f,
            RGB(243, 164, 193), 0.50f * glowScale);
    D2DGlow(rt, W * 0.88f - originX, H * 1.06f - originY, W * 0.50f,
            RGB(250, 190, 140), 0.42f * glowScale);
    D2DGlow(rt, W * 0.92f - originX, -H * 0.10f - originY, W * 0.46f,
            RGB(158, 158, 235), 0.38f * glowScale);
}

// Clips a child window to a rounded-rectangle shape, so a floating
// surface has no square corners for the stage to show through.
static void SetRoundedRegion(HWND hwnd, int w, int h, int radiusPx) {
    if (!hwnd || w <= 0 || h <= 0) return;
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1,
                                  radiusPx * 2, radiusPx * 2);
    if (rgn) SetWindowRgn(hwnd, rgn, TRUE);
}

// A DirectWrite text format. Sizes are pixels (the render target
// runs at 96 DPI). Names get character ellipsis trimming, the
// DirectWrite counterpart of the GDI DT_END_ELLIPSIS the layout
// was built around. The caller releases the format.
//
// Formats are cached by (family, size, weight): creating one per
// paint per item was a measurable part of the rail's repaint cost
// (the profile rail alone made two per row). The cache keeps its
// own reference and each call hands out one more, so the caller's
// Release() is unchanged. Alignment is reset to the fresh-format
// defaults on the way out because D2DDrawText sets it on the
// shared object right before drawing.
static IDWriteTextFormat* D2DTextFormat(
        float sizePx, DWRITE_FONT_WEIGHT weight,
        const wchar_t* family = L"Segoe UI Variable Text") {
    if (!D2DEnsure()) return nullptr;
    struct FormatKey {
        std::wstring family;
        int sizeQ;  // size in quarter pixels
        int weight;
        bool operator<(const FormatKey& o) const {
            if (family != o.family) return family < o.family;
            if (sizeQ != o.sizeQ) return sizeQ < o.sizeQ;
            return weight < o.weight;
        }
    };
    static std::map<FormatKey, IDWriteTextFormat*> cache;
    FormatKey key{ family, (int)(sizePx * 4.0f + 0.5f), (int)weight };
    auto it = cache.find(key);
    IDWriteTextFormat* fmt = nullptr;
    if (it != cache.end()) {
        fmt = it->second;
    } else {
        if (FAILED(g_dwFactory->CreateTextFormat(family, nullptr, weight,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                sizePx, L"", &fmt)))
            return nullptr;
        IDWriteInlineObject* sign = nullptr;
        auto signIt = g_ellipsisSigns.find(family);
        if (signIt != g_ellipsisSigns.end()) {
            sign = signIt->second;
        } else if (SUCCEEDED(g_dwFactory->CreateEllipsisTrimmingSign(fmt, &sign)) &&
                   sign) {
            g_ellipsisSigns[family] = sign;
        }
        if (sign) {
            DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            fmt->SetTrimming(&trim, sign);
        }
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        cache[key] = fmt;
    }
    fmt->AddRef();
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return fmt;
}

static void D2DDrawText(ID2D1RenderTarget* rt, const std::wstring& text,
                        const RECT& rc, IDWriteTextFormat* fmt, COLORREF c,
                        DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                        float a = 1.0f) {
    if (!fmt) return;
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(valign);
    ID2D1SolidColorBrush* br = D2DBrush(rt, c, a);
    if (!br) return;
    rt->DrawText(text.c_str(), (UINT32)text.size(), fmt, D2DRect(rc), br,
                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
    br->Release();
}

// A text renderer that paints nothing and only records where the
// layout engine used glyph index 0 (.notdef - the hollow box shown
// for a character no font in the fallback chain can render).
class NotdefProbe : public IDWriteTextRenderer {
public:
    std::vector<UINT32> badPositions;  // text positions, in WCHARs
    ULONG refs = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) ||
            riid == __uuidof(IDWritePixelSnapping) ||
            riid == __uuidof(IDWriteTextRenderer)) {
            *ppv = static_cast<IDWriteTextRenderer*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --refs;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* isDisabled) override {
        *isDisabled = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override {
        *m = DWRITE_MATRIX{ 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* ppd) override {
        *ppd = 1.0f;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT, FLOAT,
            DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* run,
            const DWRITE_GLYPH_RUN_DESCRIPTION* desc, IUnknown*) override {
        if (!run || !desc || !run->glyphIndices) return S_OK;
        for (UINT32 g = 0; g < run->glyphCount; g++) {
            if (run->glyphIndices[g] != 0) continue;
            UINT32 rel = desc->clusterMap ? desc->clusterMap[g] : 0;
            badPositions.push_back(desc->textPosition + rel);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT,
            const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT,
            const DWRITE_STRIKETHROUGH*, IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT,
            IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return S_OK; }
};

// A profile name is a filename, and a filename can carry characters
// no font here can render (an emoji or a private-use codepoint that
// ended up in the name). DrawText paints those as the hollow
// .notdef box - a mystery square after the name that reads as part
// of the UI. For display only, drop every character the layout
// engine itself would paint as .notdef, measured with the same
// engine and the same font the card paints with. The stored name
// (and the profile file) is untouched.
static std::wstring SanitizeDisplayName(const std::wstring& name) {
    if (name.empty() || !D2DEnsure()) return name;
    static std::map<std::wstring, std::wstring> cache;
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    std::wstring out = name;
    IDWriteTextFormat* fmt = D2DTextFormat((float)Dpi(13),
        DWRITE_FONT_WEIGHT_NORMAL);
    IDWriteTextLayout* layout = nullptr;
    if (fmt && SUCCEEDED(g_dwFactory->CreateTextLayout(
                name.c_str(), (UINT32)name.size(), fmt,
                100000.0f, 100000.0f, &layout)) && layout) {
        NotdefProbe* probe = new NotdefProbe();
        layout->Draw(nullptr, probe, 0.0f, 0.0f);
        if (!probe->badPositions.empty()) {
            std::vector<bool> badStart(name.size(), false);
            for (UINT32 p : probe->badPositions) {
                if (p >= name.size()) continue;
                // A flagged low surrogate belongs to the codepoint
                // that starts at its high surrogate.
                if (IS_LOW_SURROGATE(name[p]) && p > 0) p--;
                badStart[p] = true;
            }
            std::wstring cleaned;
            cleaned.reserve(name.size());
            for (size_t i = 0; i < name.size();) {
                size_t len = (IS_HIGH_SURROGATE(name[i]) && i + 1 < name.size())
                             ? 2 : 1;
                if (!badStart[i]) cleaned.append(name, i, len);
                i += len;
            }
            if (!cleaned.empty()) out = cleaned;
        }
        probe->Release();
        layout->Release();
    }
    if (fmt) fmt->Release();
    cache[name] = out;
    return out;
}

static float D2DMeasureText(IDWriteTextFormat* fmt, const std::wstring& s) {
    if (!fmt || !g_dwFactory) return 0;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(g_dwFactory->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt,
                                             100000.0f, 100000.0f, &layout)))
        return 0;
    DWRITE_TEXT_METRICS m = {};
    layout->GetMetrics(&m);
    layout->Release();
    return m.width;
}

// Draws one owner-drawn main-window button into the DRAWITEMSTRUCT.
static void DrawIconButton(const DRAWITEMSTRUCT* dis) {
    const auto& colors = ThemeGetColors();
    RECT rc = dis->rcItem;
    ID2D1RenderTarget* rt = D2DBegin(dis->hDC, rc);
    if (!rt) return;
    int id = (int)dis->CtlID;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool focused = (dis->itemState & ODS_FOCUS) != 0;
    // All three action buttons are uniform white pills, as in
    // the chosen design - Save is not singled out in blue.
    bool accent = false;
    // Header chrome (gear and the window controls) sits directly
    // on the window ground: no box of its own, just the glyph.
    bool chrome = (id == IDC_BTN_ADV || id == IDC_BTN_MIN ||
                   id == IDC_BTN_MAX || id == IDC_BTN_CLOSE);

    COLORREF fill, txt, edge;
    if (disabled) {
        fill = colors.controlBg;
        txt = colors.textDim;
        edge = colors.controlBorder;
    } else if (chrome) {
        // Floating glass chips on the stage.
        fill = pressed ? (id == IDC_BTN_CLOSE ? RGB(232, 17, 35)
                                              : BlendColor(colors.glass, colors.accent, 0.25))
                       : colors.glass;
        txt = (pressed && id == IDC_BTN_CLOSE) ? RGB(255, 255, 255) : colors.text;
        edge = BlendColor(colors.controlBorder, colors.glass, 0.4);
    } else if (accent) {
        // The canvas design's Save is a solid accent block with
        // white text.
        fill = pressed ? BlendColor(colors.accent, RGB(0, 0, 0), 0.18)
                       : colors.accent;
        txt = RGB(255, 255, 255);
        edge = fill;
    } else {
        fill = pressed ? BlendColor(colors.controlBg, colors.accent, 0.25)
                       : colors.controlBg;
        txt = colors.text;
        edge = colors.controlBorder;
    }
    float radius = chrome ? (float)Dpi(8) : (float)Dpi(10);
    // Paint the whole button rectangle with the surface it sits
    // on first. Only the rounded shape was painted before, so the
    // rectangle's corners kept whatever was underneath showing
    // through - a rectangular ghost around every button. (The
    // buttons also carry rounded window regions now, so the
    // corners outside the shape are not part of the window.)
    D2DFillRectC(rt, rc, colors.glass);
    if (!chrome) D2DShadow(rt, rc, radius);
    D2DFillRounded(rt, rc, radius, fill);
    if (!chrome) D2DStrokeRounded(rt, rc, radius, edge, 1.0f);
    if (focused && !disabled) {
        RECT frc = rc;
        InflateRect(&frc, -Dpi(2), -Dpi(2));
        ID2D1StrokeStyle* dash = nullptr;
        g_d2dFactory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.0f,
                D2D1_DASH_STYLE_DASH, 0.0f),
            nullptr, 0, &dash);
        D2DStrokeRounded(rt, frc, radius, txt, 1.0f, 1.0f, dash);
        if (dash) dash->Release();
    }

    // Label text from the window caption; the glyph and label are
    // measured with DirectWrite and centred as one group.
    wchar_t label[64] = {};
    GetWindowTextW(dis->hwndItem, label, 64);
    bool hasLabel = label[0] != L'\0';
    bool chevron = (id == IDC_BTN_EDIT);
    // The toolbar's three action buttons are icon-only: the
    // caption stays on the window (it is the accessible name and
    // the tooltip text) but is not painted. The Edit button keeps
    // its dropdown chevron - that is part of the icon, not a label.
    if (id == IDC_BTN_SAVE || id == IDC_BTN_LOAD || id == IDC_BTN_EDIT)
        hasLabel = false;

    const wchar_t* glyph = ButtonGlyph(id);
    if (id == IDC_BTN_MAX && g_hMainWnd && IsZoomed(g_hMainWnd))
        glyph = L"\uE923";  // ChromeRestore
    IDWriteTextFormat* iconFmt = D2DTextFormat((float)Dpi(12),
        DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
    IDWriteTextFormat* labelFmt = D2DTextFormat((float)Dpi(13),
        DWRITE_FONT_WEIGHT_NORMAL);
    float glyphW = glyph ? D2DMeasureText(iconFmt, std::wstring(glyph, 1)) : 0;
    float textW = hasLabel ? D2DMeasureText(labelFmt, label) : 0;
    float chevW = chevron ? (float)Dpi(12) : 0;
    float gap = (glyph && hasLabel) ? (float)Dpi(5) : 0;
    float totalW = glyphW + gap + textW + chevW;
    float x = rc.left + ((rc.right - rc.left) - totalW) / 2.0f;
    if (glyph) {
        RECT grc = { (LONG)x, rc.top, (LONG)(x + glyphW + Dpi(2)), rc.bottom };
        D2DDrawText(rt, std::wstring(glyph, 1), grc, iconFmt, txt,
                    DWRITE_TEXT_ALIGNMENT_LEADING);
        x += glyphW + gap;
    }
    if (hasLabel) {
        RECT trc = { (LONG)x, rc.top, (LONG)(x + textW + Dpi(2)), rc.bottom };
        D2DDrawText(rt, label, trc, labelFmt, txt, DWRITE_TEXT_ALIGNMENT_LEADING);
        x += textW;
    }
    if (chevron) {
        RECT crc = { (LONG)(x + Dpi(2)), rc.top, rc.right, rc.bottom };
        D2DDrawText(rt, L"\uE70D", crc, iconFmt, txt,
                    DWRITE_TEXT_ALIGNMENT_LEADING);
    }
    if (id == IDC_BTN_ADV && g_updateBadge) {
        // Update-available badge: a small accent dot riding the
        // menu button's top-right corner. It is the whole launch
        // surface of the update feature - no window, no prompt.
        RECT dot = { rc.right - Dpi(12), rc.top + Dpi(4),
                     rc.right - Dpi(4), rc.top + Dpi(12) };
        D2DFillEllipse(rt, dot, colors.accent);
    }
    if (iconFmt) iconFmt->Release();
    if (labelFmt) labelFmt->Release();
    D2DEnd();
}

static HWND CreateEdit(HWND parent, int id, int x, int y, int w, int h) {
    HWND edit = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(edit);
    return edit;
}

static HWND CreateListBox(HWND parent, int id, int x, int y, int w, int h) {
    HWND lb = CreateWindowExW(0, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | LBS_NOTIFY | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(lb);
    return lb;
}

static HWND CreateLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    HWND label = CreateWindowExW(0, L"STATIC", text,
        WS_CHILD | WS_VISIBLE,
        x, y, w, h, parent, NULL, g_hInst, NULL);
    SetFont(label);
    return label;
}

static HWND CreateBoldLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    HWND label = CreateWindowExW(0, L"STATIC", text,
        WS_CHILD | WS_VISIBLE,
        x, y, w, h, parent, NULL, g_hInst, NULL);
    SetFontBold(label);
    return label;
}

static HWND CreateMultiLineEdit(HWND parent, int id, int x, int y, int w, int h) {
    HWND edit = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_BORDER,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(edit);
    return edit;
}

// The details list's colours are assigned explicitly (it does not
// inherit them through WM_CTLCOLOR*), so they must be reapplied
// whenever the theme changes, not only at creation.
static void ApplyDetailsListColors(HWND lv) {
    const auto& colors = ThemeGetColors();
    ListView_SetBkColor(lv, colors.glass);
    ListView_SetTextBkColor(lv, colors.glass);
    ListView_SetTextColor(lv, colors.text);
}

// Details as a report list with real columns (# / Name / Resolution /
// Position), replacing the multiline text box that dumped formatted
// strings. Column widths other than Name are fixed; Name stretches
// with the window (see the WM_SIZE handler).
static HWND CreateDetailsList(HWND parent, int id, int x, int y, int w, int h) {
    HWND lv = CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP |
        LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER | LVS_SHOWSELALWAYS,
        x, y, w, h, parent, (HMENU)(intptr_t)id, g_hInst, NULL);
    SetFont(lv);
    ApplyDetailsListColors(lv);
    struct { const wchar_t* title; int width; } cols[] = {
        { L"#", 30 }, { L"Name", 150 }, { L"Resolution", 85 }, { L"Position", 85 },
    };
    for (int i = 0; i < 4; i++) {
        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = (LPWSTR)cols[i].title;
        col.cx = Dpi(cols[i].width);
        SendMessageW(lv, LVM_INSERTCOLUMNW, i, (LPARAM)&col);
    }
    return lv;
}

// --- Status bar ---

// --- Editor ---

// Forward declarations for functions used by EditorWndProc
static void SetStatus(const std::wstring& text);
static void RefreshPresent();
static void RefreshProfileList();
static void SelectProfile(const std::wstring& name);

struct EditorState {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    std::vector<std::wstring> names;
    std::wstring profileName;
    // The # identifier shown for each path, taken from the main
    // window's numbering of the same targets (see IDM_EDIT_LAYOUT).
    // The editor enumerates in target-key order and also keeps
    // inactive monitors, so its own loop index would number the
    // same monitor differently from the main view.
    std::vector<int> displayIndices;

    // per-monitor display rects
    struct MonitorRect {
        LONG x, y, width, height;
        bool isActive;
    };
    std::vector<MonitorRect> monitorRects;

    // display coord bounds (active monitors only)
    LONG minX = 0, minY = 0;
    LONG totalW = 0, totalH = 0;

    // scale info (updated during drawing)
    double scale = 1.0;
    int offsetX = 0, offsetY = 0;

    // drag state
    int dragIndex = -1;
    int selectedIndex = -1;
    int dragOffsetX = 0;
    int dragOffsetY = 0;
    // While dragging, the tile is tracked in UI coordinates and
    // painted there; the display coordinates are committed once,
    // on release. Routing every mouse move through display space
    // and back (two truncating conversions at editor scale, where
    // one UI pixel spans several display pixels) made the tile
    // hesitate and jump instead of following the cursor.
    bool dragHasUiPos = false;
    int dragUiX = 0;
    int dragUiY = 0;
    RECT dragPrevRect = { 0, 0, 0, 0 };  // last painted drag rect
};

static void CalcEditorBounds(EditorState& state) {
    auto oldRects = state.monitorRects;
    state.monitorRects.clear();

    // First pass: populate rects from paths/modes
    for (size_t i = 0; i < state.paths.size(); i++) {
        EditorState::MonitorRect mr = {};
        mr.isActive = (state.paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;

        // Try source mode for position and resolution
        if (state.paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            state.paths[i].sourceInfo.modeInfoIdx < state.modes.size()) {
            auto& mode = state.modes[state.paths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                mr.x = mode.sourceMode.position.x;
                mr.y = mode.sourceMode.position.y;
                mr.width = mode.sourceMode.width;
                mr.height = mode.sourceMode.height;
            }
        }

        // For inactive without source mode, get resolution from target mode
        if (!mr.isActive && (mr.width == 0 || mr.height == 0)) {
            if (state.paths[i].targetInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                state.paths[i].targetInfo.modeInfoIdx < state.modes.size()) {
                auto& mode = state.modes[state.paths[i].targetInfo.modeInfoIdx];
                if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
                    mr.width = mode.targetMode.targetVideoSignalInfo.activeSize.cx;
                    mr.height = mode.targetMode.targetVideoSignalInfo.activeSize.cy;
                }
            }
            if (mr.width == 0 || mr.height == 0) {
                mr.width = 1920;
                mr.height = 1080;
            }
        }

        // Restore position from old rect for inactive monitors without source mode
        if (!mr.isActive && i < oldRects.size() && oldRects[i].width > 0) {
            bool hasSourceMode =
                state.paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                state.paths[i].sourceInfo.modeInfoIdx < state.modes.size();
            if (!hasSourceMode) {
                mr.x = oldRects[i].x;
                mr.y = oldRects[i].y;
            }
        }

        state.monitorRects.push_back(mr);
    }

    // Calculate active-only bounds for placing unpositioned inactive monitors
    LONG activeMinX = 0, activeMinY = 0, activeMaxX = 0, activeMaxY = 0;
    bool hasActive = false;
    for (size_t i = 0; i < state.monitorRects.size(); i++) {
        auto& mr = state.monitorRects[i];
        if (mr.isActive && mr.width > 0 && mr.height > 0) {
            hasActive = true;
            if (mr.x < activeMinX) activeMinX = mr.x;
            if (mr.y < activeMinY) activeMinY = mr.y;
            if (mr.x + mr.width > activeMaxX) activeMaxX = mr.x + mr.width;
            if (mr.y + mr.height > activeMaxY) activeMaxY = mr.y + mr.height;
        }
    }

    // Place all inactive monitors below active group
    if (hasActive) {
        LONG inactiveY = activeMaxY + 100;
        LONG inactiveX = activeMinX;
        for (size_t i = 0; i < state.monitorRects.size(); i++) {
            auto& mr = state.monitorRects[i];
            if (mr.isActive) continue;
            mr.x = inactiveX;
            mr.y = inactiveY;
            inactiveX += mr.width + 50;
        }
    }

    // Calculate overall bounds (all monitors)
    state.minX = 0; state.minY = 0;
    LONG maxX = 0, maxY = 0;
    for (size_t i = 0; i < state.monitorRects.size(); i++) {
        auto& mr = state.monitorRects[i];
        if (mr.width > 0 && mr.height > 0) {
            if (mr.x < state.minX) state.minX = mr.x;
            if (mr.y < state.minY) state.minY = mr.y;
            if (mr.x + mr.width > maxX) maxX = mr.x + mr.width;
            if (mr.y + mr.height > maxY) maxY = mr.y + mr.height;
        }
    }
    state.totalW = maxX - state.minX;
    state.totalH = maxY - state.minY;
}

static POINT DisplayToUI(const EditorState& state, LONG dx, LONG dy) {
    return CoordDisplayToUI(state.scale, state.offsetX, state.offsetY, state.minX, state.minY, dx, dy);
}

static POINT UIToDisplay(const EditorState& state, int ux, int uy) {
    return CoordUIToDisplay(state.scale, state.offsetX, state.offsetY, state.minX, state.minY, ux, uy);
}

// Star badge marking the primary display, drawn as a shape in the
// box's top-left corner - not as a "(main)" text suffix.
static void DrawPrimaryBadge(ID2D1RenderTarget* rt, const RECT& box) {
    const auto& colors = ThemeGetColors();
    int d = Dpi(16);
    RECT badge = { box.left + Dpi(4), box.top + Dpi(4),
                   box.left + Dpi(4) + d, box.top + Dpi(4) + d };
    D2DFillEllipse(rt, badge, colors.monitorPrimaryBorder);
    ID2D1PathGeometry* geo = nullptr;
    if (!g_d2dFactory || FAILED(g_d2dFactory->CreatePathGeometry(&geo)) || !geo)
        return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geo->Open(&sink)) && sink) {
        double cx = (badge.left + badge.right) / 2.0;
        double cy = (badge.top + badge.bottom) / 2.0;
        double rO = d * 0.36, rI = d * 0.16;
        for (int k = 0; k < 10; k++) {
            double ang = -1.5707963267948966 + k * 0.6283185307179586;
            double r = (k % 2 == 0) ? rO : rI;
            D2D1_POINT_2F p = D2D1::Point2F((float)(cx + r * std::cos(ang)),
                                            (float)(cy + r * std::sin(ang)));
            if (k == 0) sink->BeginFigure(p, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(p);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        sink->Release();
        ID2D1SolidColorBrush* br = D2DBrush(rt, RGB(255, 255, 255));
        if (br) {
            rt->FillGeometry(geo, br);
            br->Release();
        }
    }
    geo->Release();
}

// Index badge: the display's number as a small filled chip in the
// tile's top-right corner (the primary star sits top-left). The
// number is part of the tile's furniture, not of the name line, so
// the name is typeset on its own and the number never competes with
// it for the line's width.
static void DrawIndexBadge(ID2D1RenderTarget* rt, const RECT& box, int index,
                           COLORREF chipColor) {
    std::wstring num = std::to_wstring(index);
    IDWriteTextFormat* fmt = D2DTextFormat((float)Dpi(10),
                                           DWRITE_FONT_WEIGHT_BOLD);
    float tw = D2DMeasureText(fmt, num);
    int chipH = Dpi(16);
    int chipW = (int)(tw + 0.5f) + Dpi(9);
    if (chipW < chipH) chipW = chipH;
    RECT chip = { box.right - Dpi(4) - chipW, box.top + Dpi(4),
                  box.right - Dpi(4), box.top + Dpi(4) + chipH };
    D2DFillRounded(rt, chip, (float)Dpi(6), chipColor);
    D2DDrawText(rt, num, chip, fmt, RGB(255, 255, 255));
    if (fmt) fmt->Release();
}

// A star centred at (cx, cy) with outer radius r, filled in c on
// a disc of discColor - the primary marker of the canvas design,
// a gold rosette sitting on the tile's top-right corner.
static void DrawScreenStar(ID2D1RenderTarget* rt, float cx, float cy,
                           float r, COLORREF discColor) {
    RECT disc = { (LONG)(cx - r), (LONG)(cy - r), (LONG)(cx + r), (LONG)(cy + r) };
    D2DFillEllipse(rt, disc, discColor);
    ID2D1PathGeometry* geo = nullptr;
    if (!g_d2dFactory || FAILED(g_d2dFactory->CreatePathGeometry(&geo)) || !geo)
        return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geo->Open(&sink)) && sink) {
        double rO = r * 0.62, rI = r * 0.28;
        for (int k = 0; k < 10; k++) {
            double ang = -1.5707963267948966 + k * 0.6283185307179586;
            double rr = (k % 2 == 0) ? rO : rI;
            D2D1_POINT_2F p = D2D1::Point2F((float)(cx + rr * std::cos(ang)),
                                            (float)(cy + rr * std::sin(ang)));
            if (k == 0) sink->BeginFigure(p, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(p);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        sink->Release();
        ID2D1SolidColorBrush* br = D2DBrush(rt, RGB(255, 255, 255));
        if (br) {
            rt->FillGeometry(geo, br);
            br->Release();
        }
    }
    geo->Release();
}

// One monitor tile: a bezel in the frame colour around a screen
// area, with the name and resolution typeset inside the screen -
// the name on the main line, the resolution beneath it in a
// smaller, dimmer face. The text occupies fixed lines inside fixed
// geometry, so a longer or shorter name changes nothing outside its
// own line (it ellipsizes in place). The index rides in a corner
// badge, and the primary display takes the primary palette and a
// star badge - shapes, not text suffixes.
// The canvas tile's name size for a tile of this inner height:
// the compact tier for short tiles, a sixth of the height (capped)
// for tall ones, the base size between. One arrangement shares
// one size (see DrawMonitorLayout); this is the per-tile fallback
// and the tier the shared size is derived from.
static float TileNameSizeForInnerH(int innerH) {
    if (innerH < Dpi(56)) return (float)Dpi(10);
    if (innerH >= Dpi(80)) {
        int sz = innerH / 6;
        if (sz > Dpi(18)) sz = Dpi(18);
        return (float)sz;
    }
    return (float)Dpi(13);
}

static void DrawMonitorTile(ID2D1RenderTarget* rt, const RECT& box, int index,
                            const std::wstring& name, LONG width, LONG height,
                            COLORREF screenColor, COLORREF frameColor,
                            int frameWidth, bool dashed, bool isPrimary,
                            COLORREF textColor, COLORREF dimColor,
                            float nameSizeOverride = 0.0f,
                            bool unavailable = false) {
    float radius = (float)Dpi(13);
    RECT scr = box;
    if (frameWidth == 0) {
        // Canvas design: the tile is a physical screen - a thin
        // dark bezel around a gradient display surface in this
        // display's own colour pair. The name and resolution sit
        // at the screen's top-left in white, the display's
        // number chip at its bottom-right, and the primary's
        // gold star inside its top-right corner. Tiles still share edges exactly (the
        // layout computes them from cumulative coordinates); the
        // bezel is what keeps neighbours distinct where they meet.
        const auto& tcols = ThemeGetColors();
        const TileGradient& grad = ThemeGetTileGradient(index);
        float brad = (float)Dpi(7);
        // A soft shadow under the monitor, then the monitor
        // itself: a thin dark bezel with a slightly deeper chin
        // at the bottom, like the physical screens in the chosen
        // design. The outer box is still the exact cumulative
        // tile, so neighbours share edges exactly; the bezel and
        // chin are inside it.
        RECT shadow = box;
        OffsetRect(&shadow, 0, Dpi(4));
        D2DFillRounded(rt, shadow, brad, RGB(30, 27, 46), 0.16f);
        D2DFillRounded(rt, box, brad, tcols.bezel);
        RECT inner = box;
        int bez = Dpi(3);
        inner.left += bez;
        inner.top += bez;
        inner.right -= bez;
        inner.bottom -= Dpi(8);
        D2DFillGradientRounded(rt, inner, (float)Dpi(5), grad.top, grad.bottom);
        if (unavailable) {
            // This display is in the profile but not connected, so
            // the profile cannot load as-is - and the stage has to
            // say that on the display itself, not only through the
            // Load button being disabled. Frost the screen with the
            // stage's ground colour so its own colours wash out,
            // and mark it again after the text is on (below).
            D2DFillRounded(rt, inner, (float)Dpi(5),
                BlendColor(tcols.stageTop, tcols.stageBottom, 0.5), 0.55f);
        }

        int innerH = inner.bottom - inner.top;
        // The name and the resolution identify the display, so
        // both lines always show. Short tiles use a compact
        // tier instead of dropping the resolution (a tile with
        // no resolution read as if its size were unknown), and
        // the number chip sits at the bottom-right so the two
        // lines at the top-left never collide with it.
        bool compact = innerH < Dpi(56);
        float nameSize = TileNameSizeForInnerH(innerH);
        if (nameSizeOverride > 0.0f) {
            // One size for the whole arrangement, chosen by the
            // caller from the median tile, so neighbouring tiles
            // stop mixing sizes (a row of 1440p/1080p/720p tiles
            // previously drew its names at 18, 13 and 10 in the
            // same view). The compact tier follows the shared
            // size, not this tile's own height.
            nameSize = nameSizeOverride;
            compact = nameSizeOverride < (float)Dpi(13);
        }
        IDWriteTextFormat* nameFmt = D2DTextFormat(nameSize,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, L"Segoe UI Variable Display");
        IDWriteTextFormat* resFmt = D2DTextFormat(
            (float)(compact ? Dpi(9) : Dpi(11)),
            DWRITE_FONT_WEIGHT_NORMAL);
        RECT nameRc = inner;
        nameRc.left += Dpi(12);
        nameRc.right -= isPrimary ? Dpi(30) : Dpi(12);
        nameRc.top += compact ? Dpi(6) : Dpi(10);
        nameRc.bottom = nameRc.top + (int)nameSize + (compact ? Dpi(2) : Dpi(3));
        D2DDrawText(rt, name, nameRc, nameFmt, RGB(255, 255, 255),
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                    unavailable ? 0.8f : 1.0f);
        {
            std::wstring res = std::to_wstring(width) + L"x" +
                               std::to_wstring(height);
            RECT resRc = inner;
            resRc.left += Dpi(12);
            resRc.right -= Dpi(12);
            resRc.top = nameRc.bottom;
            resRc.bottom = resRc.top + (compact ? Dpi(11) : Dpi(15));
            D2DDrawText(rt, res, resRc, resFmt, RGB(255, 255, 255),
                        DWRITE_TEXT_ALIGNMENT_LEADING,
                        DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                        unavailable ? 0.6f : 0.85f);
        }
        if (nameFmt) nameFmt->Release();
        if (resFmt) resFmt->Release();

        // Number chip, bottom-right of the screen: the display's
        // number, so a tile can be told from another that shares
        // its name and matched to the display it shows.
        std::wstring num = std::to_wstring(index);
        IDWriteTextFormat* chipFmt = D2DTextFormat((float)Dpi(11),
            DWRITE_FONT_WEIGHT_BOLD);
        float tw = D2DMeasureText(chipFmt, num);
        int chipH = Dpi(17);
        int chipW = (int)(tw + 0.5f) + Dpi(10);
        if (chipW < chipH) chipW = chipH;
        RECT chip = { inner.right - Dpi(10) - chipW,
                      inner.bottom - Dpi(9) - chipH,
                      inner.right - Dpi(10),
                      inner.bottom - Dpi(9) };
        D2DFillRounded(rt, chip, (float)Dpi(6), RGB(255, 255, 255), 0.30f);
        D2DDrawText(rt, num, chip, chipFmt, RGB(255, 255, 255));
        if (chipFmt) chipFmt->Release();

        if (isPrimary) {
            // The gold star sits wholly inside the monitor's
            // top-right corner: on a corner shared with the
            // neighbouring tile it read as belonging to either.
            DrawScreenStar(rt, (float)(box.right - Dpi(15)),
                           (float)(box.top + Dpi(15)), (float)Dpi(12),
                           RGB(245, 183, 49));
        }
        if (unavailable) {
            // A dashed outline over the bezel and, on tiles big
            // enough to carry it, a centred disconnect medallion:
            // the DisconnectDisplay glyph on a dark disc. The
            // frost alone could still be read as a colour variant
            // of a live display. An earlier version spelled the
            // state out in a "Not connected" text pill; the icon
            // says the same thing without words, at a size set by
            // the tile rather than by the wording, and matches
            // the rail row's disconnect icon.
            ID2D1StrokeStyle* dash = nullptr;
            if (g_d2dFactory) {
                g_d2dFactory->CreateStrokeStyle(
                    D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT,
                        D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                        D2D1_LINE_JOIN_MITER, 10.0f,
                        D2D1_DASH_STYLE_DASH, 0.0f),
                    nullptr, 0, &dash);
            }
            D2DStrokeRounded(rt, box, brad, RGB(255, 255, 255), 1.5f,
                             0.9f, dash);
            if (dash) dash->Release();
            if ((box.right - box.left) >= Dpi(80) &&
                (box.bottom - box.top) >= Dpi(48)) {
                int cx = (inner.left + inner.right) / 2;
                int cy = (inner.top + inner.bottom) / 2;
                int disc = innerH / 3;
                if (disc > Dpi(46)) disc = Dpi(46);
                if (disc < Dpi(30)) disc = Dpi(30);
                RECT discRc = { cx - disc / 2, cy - disc / 2,
                                cx - disc / 2 + disc, cy - disc / 2 + disc };
                D2DFillRounded(rt, discRc, (float)(disc / 2),
                               RGB(24, 24, 30), 0.55f);
                IDWriteTextFormat* ncFmt = D2DTextFormat(
                    (float)(disc * 58 / 100),
                    DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
                D2DDrawText(rt, L"\uEA14", discRc, ncFmt,
                            RGB(255, 255, 255), DWRITE_TEXT_ALIGNMENT_CENTER,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, 0.95f);
                if (ncFmt) ncFmt->Release();
            }
        }
        return;
    } else {
        // The editor's bezel tile: frame-colour body, screen inset.
        D2DFillRounded(rt, box, radius, frameColor);
        if (dashed) {
            ID2D1StrokeStyle* dash = nullptr;
            g_d2dFactory->CreateStrokeStyle(
                D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT,
                    D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                    D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_DASH, 0.0f),
                nullptr, 0, &dash);
            RECT ir = box;
            InflateRect(&ir, -1, -1);
            D2DStrokeRounded(rt, ir, radius, frameColor, 1.0f, 1.0f, dash);
            if (dash) dash->Release();
        }
        int bezel = frameWidth + Dpi(1);
        InflateRect(&scr, -bezel, -bezel);
        D2DFillRounded(rt, scr, radius, screenColor);
    }

    const std::wstring& label = name;
    int innerH = scr.bottom - scr.top;
    // On a large tile the name grows with the tile, as in the
    // sample; the standard font would look lost on it. The name
    // face is the Display variant of the UI family.
    float nameSize = (float)Dpi(14);
    if (innerH >= Dpi(90)) {
        int sz = innerH / 6;
        if (sz > Dpi(18)) sz = Dpi(18);  // same cap as the main stage
        nameSize = (float)sz;
    }
    IDWriteTextFormat* nameFmt = D2DTextFormat(nameSize,
        DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display");
    IDWriteTextFormat* resFmt = D2DTextFormat((float)Dpi(10),
        DWRITE_FONT_WEIGHT_NORMAL);
    if (innerH >= Dpi(40)) {
        RECT nameRc = scr;
        nameRc.left += Dpi(6);
        nameRc.right -= Dpi(6);
        nameRc.top += innerH / 6;
        nameRc.bottom = nameRc.top + (innerH / 3 > Dpi(16) ? innerH / 3 : Dpi(16));
        // The corner badges are painted after the text. When the
        // name line passes through a badge's vertical span, keep
        // the line's ends clear of it so the badge never covers
        // the identifying text on narrow tiles.
        if (nameRc.top < box.top + Dpi(20)) {
            if (isPrimary && nameRc.left < box.left + Dpi(22))
                nameRc.left = box.left + Dpi(22);
            if (nameRc.right > box.right - Dpi(26))
                nameRc.right = box.right - Dpi(26);
        }
        D2DDrawText(rt, label, nameRc, nameFmt, textColor);

        std::wstring res = std::to_wstring(width) + L"x" + std::to_wstring(height);
        RECT resRc = scr;
        resRc.left += Dpi(6);
        resRc.right -= Dpi(6);
        resRc.top = nameRc.bottom;
        resRc.bottom = resRc.top + (innerH / 4 > Dpi(12) ? innerH / 4 : Dpi(12));
        D2DDrawText(rt, res, resRc, resFmt, dimColor);
    } else {
        // Too short for two lines: the name line alone, centred.
        // The line spans the badges' vertical span, so keep its
        // ends clear of them as in the two-line case.
        RECT oneRc = scr;
        oneRc.left += Dpi(6);
        oneRc.right -= Dpi(6);
        if (isPrimary && oneRc.left < box.left + Dpi(22))
            oneRc.left = box.left + Dpi(22);
        if (oneRc.right > box.right - Dpi(26))
            oneRc.right = box.right - Dpi(26);
        D2DDrawText(rt, label, oneRc, nameFmt, textColor);
    }
    if (nameFmt) nameFmt->Release();
    if (resFmt) resFmt->Release();

    if (isPrimary) DrawPrimaryBadge(rt, box);
    DrawIndexBadge(rt, box, index, frameColor);
}

static void DrawEditorLayout(HWND hwnd, HDC hdc, EditorState& state) {
    RECT rc;
    GetClientRect(hwnd, &rc);

    const auto& colors = ThemeGetColors();
    FillRect(hdc, &rc, ThemeGetBgBrush());

    if (state.monitorRects.empty()) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, colors.textDim);
        SelectObject(hdc, g_hFont);
        RECT textRc = rc;
        DrawTextW(hdc, L"No display information", -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    int pad = Dpi(20);
    int drawW = rc.right - pad * 2;
    int drawH = rc.bottom - pad * 2 - Dpi(60);

    // Calculate scale from active monitors only
    if (state.totalW > 0 && state.totalH > 0) {
        double scaleX = (double)drawW / state.totalW;
        double scaleY = (double)drawH / state.totalH;
        state.scale = (scaleX < scaleY) ? scaleX : scaleY;
    } else {
        state.scale = 1.0;
    }

    state.offsetX = pad + (int)((drawW - state.totalW * state.scale) / 2);
    state.offsetY = pad + (int)((drawH - state.totalH * state.scale) / 2);

    // The tiles render through Direct2D (see DrawMonitorTile);
    // the editor's own background and hint text stay GDI.
    ID2D1RenderTarget* rt = D2DBegin(hdc, rc);

    // Draw inactive monitors first (behind active)
    for (size_t i = 0; i < state.monitorRects.size(); i++) {
        auto& mr = state.monitorRects[i];
        if (mr.isActive) continue;

        POINT tl = DisplayToUI(state, mr.x, mr.y);
        int mw = (int)(mr.width * state.scale);
        int mh = (int)(mr.height * state.scale);

        RECT boxRc = { tl.x, tl.y, tl.x + mw, tl.y + mh };
        std::wstring tileName = (i < state.names.size()) ? state.names[i] : L"Unknown";
        int dispIdx = (i < state.displayIndices.size() && state.displayIndices[i] >= 0)
                      ? state.displayIndices[i] : (int)i;
        if (rt) DrawMonitorTile(rt, boxRc, dispIdx, tileName, mr.width, mr.height,
                        colors.monitorInactive, colors.monitorInactiveBorder,
                        1, true, false, colors.textDim, colors.textDim);
    }

    // Draw active monitors on top
    for (size_t i = 0; i < state.monitorRects.size(); i++) {
        auto& mr = state.monitorRects[i];
        if (!mr.isActive) continue;

        POINT tl = DisplayToUI(state, mr.x, mr.y);
        int mw = (int)(mr.width * state.scale);
        int mh = (int)(mr.height * state.scale);

        bool isDragged = (state.dragIndex == (int)i);
        if (isDragged && state.dragHasUiPos) {
            // Mid-drag the tile lives at the cursor, in UI space;
            // its display coordinates are committed on release.
            tl.x = state.dragUiX;
            tl.y = state.dragUiY;
            state.dragPrevRect = { tl.x, tl.y, tl.x + mw, tl.y + mh };
        }
        bool isSelected = (state.selectedIndex == (int)i);
        bool isPrimary = (mr.x == 0 && mr.y == 0);
        COLORREF bgColor, borderColor;
        int borderWidth;
        if (isDragged || isSelected) {
            bgColor = colors.monitorDragged;
            borderColor = colors.monitorDraggedBorder;
            borderWidth = Dpi(3);
        } else if (isPrimary) {
            bgColor = colors.monitorPrimary;
            borderColor = colors.monitorPrimaryBorder;
            borderWidth = Dpi(2);
        } else {
            bgColor = colors.monitorActive;
            borderColor = colors.monitorActiveBorder;
            borderWidth = Dpi(2);
        }

        RECT boxRc = { tl.x, tl.y, tl.x + mw, tl.y + mh };
        std::wstring tileName = (i < state.names.size()) ? state.names[i] : L"Unknown";
        int dispIdx = (i < state.displayIndices.size() && state.displayIndices[i] >= 0)
                      ? state.displayIndices[i] : (int)i;
        if (rt) DrawMonitorTile(rt, boxRc, dispIdx, tileName, mr.width, mr.height,
                        bgColor, borderColor, borderWidth, false, isPrimary,
                        colors.text, colors.textDim);
    }
    if (rt) D2DEnd();

    // Draw hint text
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, colors.textDim);
    SelectObject(hdc, g_hFont);
    std::wstring hint = L"Double-click a display to toggle on/off";
    if (state.selectedIndex >= 0 &&
        state.selectedIndex < (int)state.monitorRects.size()) {
        size_t si = (size_t)state.selectedIndex;
        auto& smr = state.monitorRects[si];
        std::wstring selName = (si < state.names.size()) ? state.names[si] : L"Unknown";
        int dispIdx = (si < state.displayIndices.size() && state.displayIndices[si] >= 0)
                      ? state.displayIndices[si] : (int)si;
        hint = L"#" + std::to_wstring(dispIdx) + L" " + selName + L"  " +
               std::to_wstring(smr.width) + L"x" + std::to_wstring(smr.height) +
               L"  -  " + hint;
    }
    RECT hintRc = { pad, rc.bottom - Dpi(55), rc.right - pad, rc.bottom - Dpi(40) };
    DrawTextW(hdc, hint.c_str(), -1, &hintRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void SnapMonitor(EditorState& state, int movedIndex) {
    const int SNAP_THRESHOLD = Dpi(10); // UI pixels
    auto& mr = state.monitorRects[movedIndex];

    POINT movedTL = DisplayToUI(state, mr.x, mr.y);
    POINT movedBR = DisplayToUI(state, mr.x + mr.width, mr.y + mr.height);

    LONG bestDx = 0, bestDy = 0;
    int bestDistX = SNAP_THRESHOLD + 1;
    int bestDistY = SNAP_THRESHOLD + 1;

    for (size_t i = 0; i < state.monitorRects.size(); i++) {
        if ((int)i == movedIndex) continue;
        auto& other = state.monitorRects[i];
        if (!other.isActive) continue;

        POINT otherTL = DisplayToUI(state, other.x, other.y);
        POINT otherBR = DisplayToUI(state, other.x + other.width, other.y + other.height);

        // Check vertical edges (snap moved's left/right to other's left/right)
        struct EdgePair { int moved; int other; };
        EdgePair hEdges[] = {
            { movedTL.x, otherTL.x }, { movedTL.x, otherBR.x },
            { movedBR.x, otherTL.x }, { movedBR.x, otherBR.x }
        };
        for (auto& ep : hEdges) {
            int dist = abs(ep.moved + bestDx - ep.other);
            if (dist <= SNAP_THRESHOLD && dist < bestDistX) {
                bestDx = ep.other - ep.moved;
                bestDistX = dist;
            }
        }

        // Check horizontal edges (snap moved's top/bottom to other's top/bottom)
        EdgePair vEdges[] = {
            { movedTL.y, otherTL.y }, { movedTL.y, otherBR.y },
            { movedBR.y, otherTL.y }, { movedBR.y, otherBR.y }
        };
        for (auto& ep : vEdges) {
            int dist = abs(ep.moved + bestDy - ep.other);
            if (dist <= SNAP_THRESHOLD && dist < bestDistY) {
                bestDy = ep.other - ep.moved;
                bestDistY = dist;
            }
        }
    }

    if (bestDx != 0 || bestDy != 0) {
        POINT delta = UIToDisplay(state, movedTL.x + bestDx, movedTL.y + bestDy);
        mr.x = delta.x;
        mr.y = delta.y;
    }
}

static void SaveEditorPositionsToModes(EditorState& state) {
    for (size_t i = 0; i < state.paths.size(); i++) {
        if (i >= state.monitorRects.size()) break;

        // Update position for monitors with valid source mode
        if (state.paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            state.paths[i].sourceInfo.modeInfoIdx < state.modes.size()) {
            auto& mode = state.modes[state.paths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                mode.sourceMode.position.x = state.monitorRects[i].x;
                mode.sourceMode.position.y = state.monitorRects[i].y;
            }
        }
    }
}

static void ToggleDisplay(EditorState& state, int index) {
    if (index < 0 || index >= (int)state.paths.size()) return;
    auto& path = state.paths[index];
    auto& mr = state.monitorRects[index];

    if (mr.isActive) {
        // Count active monitors - must keep at least 1
        int activeCount = 0;
        for (auto& m : state.monitorRects) {
            if (m.isActive) activeCount++;
        }
        if (activeCount <= 1) return;

        // Disable
        path.flags &= ~DISPLAYCONFIG_PATH_ACTIVE;
        // Keep sourceInfo.modeInfoIdx to preserve position in editor
        mr.isActive = false;
    } else {
        // Enable: find position to the right of rightmost active monitor
        LONG maxX = 0;
        for (auto& m : state.monitorRects) {
            if (m.isActive && m.x + m.width > maxX) {
                maxX = m.x + m.width;
            }
        }
        mr.x = maxX;
        mr.y = 0;
        mr.isActive = true;

        path.flags |= DISPLAYCONFIG_PATH_ACTIVE;

        // Create/update source mode for this path
        // Find existing source mode or add new one
        UINT32 sourceIdx = path.sourceInfo.modeInfoIdx;
        if (sourceIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID || sourceIdx >= state.modes.size()) {
            // Add a new source mode
            DISPLAYCONFIG_MODE_INFO newMode = {};
            newMode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
            newMode.adapterId = path.sourceInfo.adapterId;
            newMode.id = path.sourceInfo.id;
            newMode.sourceMode.width = (UINT32)mr.width;
            newMode.sourceMode.height = (UINT32)mr.height;
            newMode.sourceMode.position.x = mr.x;
            newMode.sourceMode.position.y = mr.y;

            sourceIdx = (UINT32)state.modes.size();
            state.modes.push_back(newMode);
            path.sourceInfo.modeInfoIdx = sourceIdx;
        } else {
            auto& mode = state.modes[sourceIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                mode.sourceMode.position.x = mr.x;
                mode.sourceMode.position.y = mr.y;
                mode.sourceMode.width = (UINT32)mr.width;
                mode.sourceMode.height = (UINT32)mr.height;
            }
        }
    }

    // Recalculate bounds
    CalcEditorBounds(state);
}

static LRESULT CALLBACK EditorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    EditorState* state = (EditorState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        EditorState* es = (EditorState*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)es);

        ThemeApplyDarkTitleBar(hwnd);

        CalcEditorBounds(*es);

        // Create buttons
        CreateBtn(hwnd, L"Apply", IDC_EDITOR_APPLY, 0, 0, Dpi(80), Dpi(28));
        CreateBtn(hwnd, L"Save", IDC_EDITOR_SAVE, 0, 0, Dpi(80), Dpi(28));
        CreateBtn(hwnd, L"Set main", IDC_EDITOR_SET_MAIN, 0, 0, Dpi(80), Dpi(28));
        CreateBtn(hwnd, L"Cancel", IDC_EDITOR_CANCEL, 0, 0, Dpi(80), Dpi(28));
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = Dpi(400);
        mmi->ptMinTrackSize.y = Dpi(300);
        return 0;
    }
    case WM_SIZE: {
        int W = LOWORD(lParam);
        int H = HIWORD(lParam);
        if (W <= 0 || H <= 0) return 0;

        int btnW = Dpi(80);
        int btnH = Dpi(28);
        int gap = Dpi(8);
        int totalBtnW = btnW * 4 + gap * 3;
        int startX = (W - totalBtnW) / 2;
        int btnY = H - Dpi(38);

        MoveWindow(GetDlgItem(hwnd, IDC_EDITOR_APPLY), startX, btnY, btnW, btnH, TRUE);
        MoveWindow(GetDlgItem(hwnd, IDC_EDITOR_SAVE), startX + btnW + gap, btnY, btnW, btnH, TRUE);
        MoveWindow(GetDlgItem(hwnd, IDC_EDITOR_SET_MAIN), startX + (btnW + gap) * 2, btnY, btnW, btnH, TRUE);
        MoveWindow(GetDlgItem(hwnd, IDC_EDITOR_CANCEL), startX + (btnW + gap) * 3, btnY, btnW, btnH, TRUE);

        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        DrawEditorLayout(hwnd, hdc, *state);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!state) break;
        int mx = (int)(short)LOWORD(lParam);
        int my = (int)(short)HIWORD(lParam);

        // Don't start drag on button area
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (my > rc.bottom - Dpi(60)) return 0;

        // Check active monitors for drag (reverse order to prioritize topmost drawn monitor)
        for (int i = (int)state->monitorRects.size() - 1; i >= 0; i--) {
            auto& mr = state->monitorRects[i];
            if (!mr.isActive) continue;

            POINT tl = DisplayToUI(*state, mr.x, mr.y);
            int mw = (int)(mr.width * state->scale);
            int mh = (int)(mr.height * state->scale);

            if (mx >= tl.x && mx <= tl.x + mw && my >= tl.y && my <= tl.y + mh) {
                state->dragIndex = i;
                state->selectedIndex = i;
                state->dragHasUiPos = true;
                state->dragUiX = tl.x;
                state->dragUiY = tl.y;
                state->dragPrevRect = { tl.x, tl.y, tl.x + mw, tl.y + mh };
                state->dragOffsetX = mx - tl.x;
                state->dragOffsetY = my - tl.y;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, TRUE);
                break;
            }
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (!state) break;
        int mx = (int)(short)LOWORD(lParam);
        int my = (int)(short)HIWORD(lParam);

        // Check all monitors (active and inactive) in reverse order to prioritize topmost
        for (int i = (int)state->monitorRects.size() - 1; i >= 0; i--) {
            auto& mr = state->monitorRects[i];

            POINT tl = DisplayToUI(*state, mr.x, mr.y);
            int mw = (int)(mr.width * state->scale);
            int mh = (int)(mr.height * state->scale);

            if (mx >= tl.x && mx <= tl.x + mw && my >= tl.y && my <= tl.y + mh) {
                ToggleDisplay(*state, (int)i);
                InvalidateRect(hwnd, NULL, TRUE);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!state || state->dragIndex < 0) break;
        int mx = (int)(short)LOWORD(lParam);
        int my = (int)(short)HIWORD(lParam);

        // Track the cursor in UI space only. The display position
        // is committed on release; converting on every move (and
        // repainting the whole window each time) is what made the
        // drag trail behind the cursor and advance in jumps.
        state->dragUiX = mx - state->dragOffsetX;
        state->dragUiY = my - state->dragOffsetY;
        state->dragHasUiPos = true;

        auto& mr = state->monitorRects[state->dragIndex];
        int mw = (int)(mr.width * state->scale);
        int mh = (int)(mr.height * state->scale);
        RECT next = { state->dragUiX, state->dragUiY,
                      state->dragUiX + mw, state->dragUiY + mh };
        RECT dirty = state->dragPrevRect;
        UnionRect(&dirty, &dirty, &next);
        InflateRect(&dirty, Dpi(8), Dpi(8));
        InvalidateRect(hwnd, &dirty, TRUE);
        return 0;
    }
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE: {
        if (state) {
            state->dragIndex = -1;
            state->dragHasUiPos = false;
        }
        break;
    }
    case WM_LBUTTONUP: {
        if (!state || state->dragIndex < 0) break;

        // Commit the drop position to display coordinates, once.
        if (state->dragHasUiPos) {
            POINT disp = UIToDisplay(*state, state->dragUiX, state->dragUiY);
            state->monitorRects[state->dragIndex].x = disp.x;
            state->monitorRects[state->dragIndex].y = disp.y;
        }
        state->dragHasUiPos = false;

        SnapMonitor(*state, state->dragIndex);

        // A drop that leaves the tile detached from every other
        // monitor commits a position the OS silently re-anchors when
        // the layout is applied (measured on soyo, 2026-12-19, via
        // both editor Apply and profile Load: dropped/stored at
        // (6498,1054), applied at (6160,1047)), so the editor would
        // show and save a layout Load can never reproduce. Slide the
        // tile into edge contact instead, so the model only holds
        // positions that apply as shown.
        {
            std::vector<MonitorPos> pos;
            std::vector<int> posIndex;
            for (int i = 0; i < (int)state->monitorRects.size(); i++) {
                auto& r = state->monitorRects[i];
                if (!r.isActive) continue;
                pos.push_back({ r.x, r.y, r.width, r.height });
                posIndex.push_back(i);
            }
            for (int i = 0; i < (int)posIndex.size(); i++) {
                if (posIndex[i] == state->dragIndex) {
                    EnsureConnectedToGroup(pos, (size_t)i);
                    state->monitorRects[state->dragIndex].x = pos[i].x;
                    state->monitorRects[state->dragIndex].y = pos[i].y;
                    break;
                }
            }
        }

        state->dragIndex = -1;
        ReleaseCapture();
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_EDITOR_SET_MAIN: {
            if (!state || state->selectedIndex < 0 ||
                state->selectedIndex >= (int)state->monitorRects.size()) break;
            if (!state->monitorRects[state->selectedIndex].isActive) break;
            std::vector<MonitorPos> positions;
            for (auto& mr : state->monitorRects)
                positions.push_back({ mr.x, mr.y, mr.width, mr.height });
            MakePrimaryDisplay(positions, (size_t)state->selectedIndex);
            for (size_t i = 0; i < positions.size(); i++) {
                state->monitorRects[i].x = positions[i].x;
                state->monitorRects[i].y = positions[i].y;
            }
            // CalcEditorBounds rebuilds monitorRects from paths/modes, so
            // commit the shifted rects to the modes first or the shift is
            // discarded.
            SaveEditorPositionsToModes(*state);
            CalcEditorBounds(*state);
            InvalidateRect(hwnd, NULL, TRUE);
            break;
        }
        case IDC_EDITOR_APPLY: {
            if (!state) break;
            SaveEditorPositionsToModes(*state);

            // SetDisplayConfig requires INVALID modeInfoIdx for inactive paths
            // Save originals and restore after call
            std::vector<UINT32> origSourceIdx;
            for (auto& p : state->paths) {
                origSourceIdx.push_back(p.sourceInfo.modeInfoIdx);
                if (!(p.flags & DISPLAYCONFIG_PATH_ACTIVE)) {
                    p.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                }
            }

            LONG result = SetDisplayConfig(
                static_cast<UINT32>(state->paths.size()), state->paths.data(),
                static_cast<UINT32>(state->modes.size()), state->modes.data(),
                SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE
            );

            // Restore original modeInfoIdx values
            for (size_t i = 0; i < state->paths.size(); i++) {
                state->paths[i].sourceInfo.modeInfoIdx = origSourceIdx[i];
            }

            if (result == ERROR_SUCCESS) {
                SetStatus(L"Applied layout to display");
                RefreshPresent();
                RefreshProfileList();
            } else {
                std::wstring msg = L"Apply failed. Error: " + std::to_wstring(result);
                MessageBoxW(hwnd, msg.c_str(), L"Error", MB_OK);
            }
            return 0;
        }
        case IDC_EDITOR_SAVE: {
            if (!state) break;
            SaveEditorPositionsToModes(*state);

            // History snapshot before overwrite
            std::vector<unsigned char> data;
            if (ReadProfileBinary(state->profileName, data)) {
                HistorySaveSnapshot(state->profileName, HistoryAction::Overwrite, data);
            }

            // SetDisplayConfig requires INVALID modeInfoIdx for inactive paths
            std::vector<UINT32> origSourceIdx;
            for (auto& p : state->paths) {
                origSourceIdx.push_back(p.sourceInfo.modeInfoIdx);
                if (!(p.flags & DISPLAYCONFIG_PATH_ACTIVE)) {
                    p.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                }
            }

            int r = SaveModifiedProfile(state->profileName, state->paths, state->modes, state->names);

            // Restore original modeInfoIdx values
            for (size_t i = 0; i < state->paths.size(); i++) {
                state->paths[i].sourceInfo.modeInfoIdx = origSourceIdx[i];
            }
            if (r == 0) {
                SetStatus(L"Saved layout: " + state->profileName);
                RefreshProfileList();
                if (!g_selectedProfile.empty() && g_selectedProfile == state->profileName) {
                    SelectProfile(state->profileName);
                }
                EnableWindow(g_hMainWnd, TRUE);
                DestroyWindow(hwnd);
            } else {
                MessageBoxW(hwnd, L"Save failed.", L"Error", MB_OK);
            }
            return 0;
        }
        case IDC_EDITOR_CANCEL: {
            EnableWindow(g_hMainWnd, TRUE);
            DestroyWindow(hwnd);
            return 0;
        }
        }
        break;
    case WM_DESTROY: {
        delete state;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        EnableWindow(g_hMainWnd, TRUE);
        SetForegroundWindow(g_hMainWnd);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Status bar (original) ---

// There is no status line. State is conveyed by the controls
// themselves - Load enables only when a profile is selected,
// and every action's result is visible in the list or on the
// stage - so transient confirmations are not displayed
// anywhere. Failures go through ReportError instead, so they
// cannot be missed.
static void SetStatus(const std::wstring&) {}

static void ReportError(const std::wstring& text) {
    MessageBoxW(g_hMainWnd, text.c_str(), L"Display Toggle",
                MB_OK | MB_ICONERROR);
}

static void SetIdleStatus() {
    SetStatus(L"Ready");
}

// --- Loadability check ---

static std::vector<DisplayId> ToDisplayIds(const std::vector<DisplayInfo>& infos) {
    std::vector<DisplayId> ids;
    for (auto& di : infos) {
        DisplayId id;
        id.friendlyName = di.friendlyName;
        id.x = di.x;
        id.y = di.y;
        id.width = di.width;
        id.height = di.height;
        ids.push_back(id);
    }
    return ids;
}

static bool IsProfileLoadable(const std::vector<DisplayInfo>& profileDisplays) {
    return ::IsProfileLoadable(ToDisplayIds(profileDisplays), ToDisplayIds(g_presentDisplays));
}

// --- Present / Profile list ---

static void RefreshPresent() {
    g_presentDisplays = GetCurrentDisplayList();
}

// Per-display availability with the same matching rule as
// CountAvailableDisplays (friendly name, then size), so the card's
// miniature can show which of a profile's displays are missing.
static std::vector<char> PerDisplayAvailable(const std::vector<DisplayInfo>& prof,
                                             const std::vector<DisplayInfo>& cur) {
    std::vector<char> avail(prof.size(), 0);
    std::vector<bool> used(cur.size(), false);
    for (size_t i = 0; i < prof.size(); i++) {
        for (size_t k = 0; k < cur.size(); k++) {
            if (used[k]) continue;
            if (cur[k].friendlyName != prof[i].friendlyName) continue;
            if (cur[k].width > 0 && cur[k].height > 0 &&
                (cur[k].width != prof[i].width || cur[k].height != prof[i].height)) continue;
            used[k] = true;
            avail[i] = 1;
            break;
        }
    }
    return avail;
}

// A miniature of an arrangement: the same cumulative-edge geometry
// as the main layout at thumbnail size. Available displays are
// filled (the primary in the primary palette); a display that is
// not currently connected is drawn hollow, so a profile's state
// reads from the picture instead of from a "(2 of 4 ...)" caption.
static void DrawArrangementGlyph(ID2D1RenderTarget* rt, const RECT& area,
                                 const std::vector<DisplayInfo>& displays,
                                 const std::vector<char>& avail) {
    if (displays.empty()) return;
    const auto& colors = ThemeGetColors();
    LONG minX = 0, minY = 0, maxX = 0, maxY = 0;
    for (auto& d : displays) {
        if (d.x < minX) minX = d.x;
        if (d.y < minY) minY = d.y;
        if (d.x + d.width > maxX) maxX = d.x + d.width;
        if (d.y + d.height > maxY) maxY = d.y + d.height;
    }
    LONG totalW = maxX - minX, totalH = maxY - minY;
    if (totalW <= 0 || totalH <= 0) return;
    int aw = area.right - area.left, ah = area.bottom - area.top;
    double scale = (std::min)((double)aw / totalW, (double)ah / totalH);
    if (g_cardGlyphMaxW > 0 && g_cardGlyphMaxH > 0) {
        double cap = (std::min)((double)aw / g_cardGlyphMaxW,
                                (double)ah / g_cardGlyphMaxH);
        if (cap < scale) scale = cap;
    }
    int gw = (int)std::lround(totalW * scale), gh = (int)std::lround(totalH * scale);
    int ox = area.left + (aw - gw) / 2, oy = area.top + (ah - gh) / 2;
    for (size_t i = 0; i < displays.size(); i++) {
        auto& d = displays[i];
        RECT tr;
        tr.left = ox + (int)std::lround((d.x - minX) * scale);
        tr.top = oy + (int)std::lround((d.y - minY) * scale);
        tr.right = ox + (int)std::lround((d.x + d.width - minX) * scale);
        tr.bottom = oy + (int)std::lround((d.y + d.height - minY) * scale);
        if (tr.right - tr.left < 2) tr.right = tr.left + 2;
        if (tr.bottom - tr.top < 2) tr.bottom = tr.top + 2;
        bool isAvail = i < avail.size() && avail[i];
        if (isAvail) {
            // Each miniature carries its display's own gradient
            // colour - the same identity the main tiles use - with
            // the bezel outline, so adjacent miniatures never merge
            // into one blob and the arrangement keeps reading.
            D2DFillRounded(rt, tr, (float)Dpi(3),
                           ThemeGetTileGradient((int)i).top);
            D2DStrokeRounded(rt, tr, (float)Dpi(3), colors.bezel, 1.0f);
        } else {
            // Not connected: a hollow outline, drawn at full text
            // strength and a heavier weight than before - the old
            // 1px stroke in the pale inactive-border colour all but
            // vanished on the glass, so a missing display read as a
            // stray faint box instead of as a display that is not
            // there. The card's disconnect icon flags the state;
            // this keeps the picture legible.
            D2DStrokeRounded(rt, tr, (float)Dpi(3),
                             colors.textDim, 1.5f);
        }
    }
}

// A rounded-rectangle path geometry, for clipping fills to a
// floating surface's shape.
static ID2D1PathGeometry* RoundedRectGeometry(const RECT& rc, float radius) {
    if (!g_d2dFactory) return nullptr;
    ID2D1PathGeometry* geo = nullptr;
    if (FAILED(g_d2dFactory->CreatePathGeometry(&geo)) || !geo)
        return nullptr;
    ID2D1GeometrySink* sink = nullptr;
    if (FAILED(geo->Open(&sink)) || !sink) {
        geo->Release();
        return nullptr;
    }
    float l = (float)rc.left, t = (float)rc.top;
    float r = (float)rc.right, b = (float)rc.bottom;
    auto arc = [&](float x, float y) {
        D2D1_ARC_SEGMENT seg = D2D1::ArcSegment(
            D2D1::Point2F(x, y), D2D1::SizeF(radius, radius), 0.0f,
            D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL);
        sink->AddArc(seg);
    };
    sink->BeginFigure(D2D1::Point2F(l + radius, t),
                      D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(r - radius, t));
    arc(r, t + radius);
    sink->AddLine(D2D1::Point2F(r, b - radius));
    arc(r - radius, b);
    sink->AddLine(D2D1::Point2F(l + radius, b));
    arc(l, b - radius);
    sink->AddLine(D2D1::Point2F(l, t + radius));
    arc(l + radius, t);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    sink->Release();
    return geo;
}

// The rail's glass: not a flat fill. A vertical gradient that
// tints the theme glass toward the stage colours, so the surface
// reads as frosted glass over the gradient ground instead of a
// slab of flat white. spanH is the full height of the surface
// (the list's client height): every painter of the surface - the
// row painter here, the background erase in ProfileListProc -
// uses the same span, so the gradient runs continuously across
// rows and any background the rows do not cover. The fill is
// clipped to the surface's rounded shape (the list's client rect
// at radius Dpi(16)): the window region alone did not keep the
// corners clean - the rendered frame still showed square glass
// corners - so the painters themselves stay inside the arc and
// leave the corner squares to the stage beneath.
static void FillRailGlass(ID2D1RenderTarget* rt, const RECT& rc, int spanH) {
    const auto& colors = ThemeGetColors();
    COLORREF top = BlendColor(colors.glass, colors.stageTop, 0.28);
    COLORREF bottom = BlendColor(colors.glass, colors.stageBottom, 0.28);
    if (spanH <= 0) spanH = 1;
    D2D1_GRADIENT_STOP gs[2] = {
        { 0.0f, D2DColor(top) },
        { 1.0f, D2DColor(bottom) },
    };
    ID2D1GradientStopCollection* stops = nullptr;
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops)) || !stops) {
        D2DFillRectC(rt, rc, colors.glass);
        return;
    }
    ID2D1LinearGradientBrush* br = nullptr;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props =
        D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0.0f, 0.0f),
            D2D1::Point2F(0.0f, (float)spanH));
    if (FAILED(rt->CreateLinearGradientBrush(props, stops, &br)) || !br) {
        stops->Release();
        D2DFillRectC(rt, rc, colors.glass);
        return;
    }
    // Fill rc, clipped to the rounded surface shape: intersect
    // the surface's rounded rect (the whole list client, whose
    // size is the render target's) with rc and fill the result.
    RECT surfRc = { 0, 0, 0, spanH };
    D2D1_SIZE_F rtSize = rt->GetSize();
    surfRc.right = (LONG)(rtSize.width + 0.5f);
    ID2D1PathGeometry* surf = RoundedRectGeometry(surfRc, (float)Dpi(16));
    ID2D1RectangleGeometry* rectGeo = nullptr;
    if (surf && g_d2dFactory &&
        SUCCEEDED(g_d2dFactory->CreateRectangleGeometry(D2DRect(rc), &rectGeo)) &&
        rectGeo) {
        ID2D1PathGeometry* inter = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(g_d2dFactory->CreatePathGeometry(&inter)) && inter &&
            SUCCEEDED(inter->Open(&sink)) && sink) {
            D2D1_MATRIX_3X2_F identity = D2D1::IdentityMatrix();
            HRESULT hr = surf->CombineWithGeometry(
                rectGeo, D2D1_COMBINE_MODE_INTERSECT, &identity, sink);
            sink->Close();
            sink->Release();
            if (SUCCEEDED(hr)) {
                rt->FillGeometry(inter, br);
            } else {
                rt->FillRectangle(D2DRect(rc), br);
            }
            inter->Release();
        } else {
            if (inter) inter->Release();
            rt->FillRectangle(D2DRect(rc), br);
        }
        rectGeo->Release();
    } else {
        rt->FillRectangle(D2DRect(rc), br);
    }
    if (surf) surf->Release();
    br->Release();
    stops->Release();
}

// The rail glass rendered once into a bitmap, blitted per row.
// FillRailGlass rebuilds the whole surface recipe on every call -
// gradient stops, a gradient brush, three geometries and a
// boolean intersection - and DrawProfileCard called it for every
// row of every repaint: one full rail repaint measured ~68 ms
// on soyo (31 rows, 158x318 rail), which is what made scrolling
// the rail feel broken. The glass depends only on the surface
// size and the three theme colours, so it is rendered once into
// a compatible bitmap and each row blits its own slice; the
// cache rebuilds when any of those inputs change (or the render
// target is recreated).
static ID2D1Bitmap* g_railGlassBmp = nullptr;
static ID2D1RenderTarget* g_railGlassRT = nullptr;
static float g_railGlassW = 0, g_railGlassH = 0;
static COLORREF g_railGlassGlass = 0, g_railGlassTop = 0,
                g_railGlassBottom = 0;

static void FillRailGlassCached(ID2D1RenderTarget* rt, const RECT& rc,
                                int spanH) {
    const auto& colors = ThemeGetColors();
    if (spanH <= 0) spanH = 1;
    float surfW = rt->GetSize().width;
    bool stale = !g_railGlassBmp || g_railGlassRT != rt ||
        g_railGlassW != surfW || g_railGlassH != (float)spanH ||
        g_railGlassGlass != colors.glass ||
        g_railGlassTop != colors.stageTop ||
        g_railGlassBottom != colors.stageBottom;
    if (stale) {
        if (g_railGlassBmp) {
            g_railGlassBmp->Release();
            g_railGlassBmp = nullptr;
        }
        ID2D1BitmapRenderTarget* brt = nullptr;
        if (SUCCEEDED(rt->CreateCompatibleRenderTarget(
                D2D1::SizeF(surfW, (float)spanH), &brt)) && brt) {
            brt->BeginDraw();
            RECT full = { 0, 0, (LONG)(surfW + 0.5f), spanH };
            FillRailGlass(brt, full, spanH);
            brt->EndDraw();
            brt->GetBitmap(&g_railGlassBmp);
            brt->Release();
        }
        g_railGlassRT = rt;
        g_railGlassW = surfW;
        g_railGlassH = (float)spanH;
        g_railGlassGlass = colors.glass;
        g_railGlassTop = colors.stageTop;
        g_railGlassBottom = colors.stageBottom;
    }
    if (!g_railGlassBmp) {
        FillRailGlass(rt, rc, spanH);
        return;
    }
    // A row can hang past the surface edge (the partially visible
    // row at the rail's bottom, or at its top mid-scroll): clamp
    // the source rectangle to the bitmap and shift the destination
    // by the same amount, keeping the 1:1 mapping.
    D2D1_RECT_F src = D2DRect(rc), dst = src;
    if (src.left < 0) { dst.left -= src.left; src.left = 0; }
    if (src.top < 0) { dst.top -= src.top; src.top = 0; }
    if (src.right > g_railGlassW) {
        dst.right -= (src.right - g_railGlassW);
        src.right = g_railGlassW;
    }
    if (src.bottom > g_railGlassH) {
        dst.bottom -= (src.bottom - g_railGlassH);
        src.bottom = g_railGlassH;
    }
    if (src.right > src.left && src.bottom > src.top)
        rt->DrawBitmap(g_railGlassBmp, dst, 1.0f,
                       D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, src);
}

// The bottom toolbar's glass: the same recipe as the rail's -
// the theme glass tinted toward the stage colours in a vertical
// gradient - so the bar reads as the same frosted material
// floating on the ground, not a flat slab of the glass colour.
// The gradient spans the panel's own height and the fill is the
// panel's rounded shape itself (radius Dpi(16), as the rail).
static void FillPanelGlass(ID2D1RenderTarget* rt, const RECT& rc) {
    const auto& colors = ThemeGetColors();
    COLORREF top = BlendColor(colors.glass, colors.stageTop, 0.28);
    COLORREF bottom = BlendColor(colors.glass, colors.stageBottom, 0.28);
    D2D1_GRADIENT_STOP gs[2] = {
        { 0.0f, D2DColor(top) },
        { 1.0f, D2DColor(bottom) },
    };
    ID2D1GradientStopCollection* stops = nullptr;
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops)) || !stops) {
        D2DFillRounded(rt, rc, (float)Dpi(16), colors.glass);
        return;
    }
    ID2D1LinearGradientBrush* br = nullptr;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props =
        D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(0.0f, (float)rc.top),
            D2D1::Point2F(0.0f, (float)rc.bottom));
    if (FAILED(rt->CreateLinearGradientBrush(props, stops, &br)) || !br) {
        stops->Release();
        D2DFillRounded(rt, rc, (float)Dpi(16), colors.glass);
        return;
    }
    ID2D1PathGeometry* geo = RoundedRectGeometry(rc, (float)Dpi(16));
    if (geo) {
        rt->FillGeometry(geo, br);
        geo->Release();
    } else {
        D2DFillRounded(rt, rc, (float)Dpi(16), top);
    }
    br->Release();
    stops->Release();
}

// Draws one profile card (owner-drawn listbox item): the profile's
// arrangement as a miniature, its name beside it, and, when some
// of its displays are not connected, a disconnect icon in a fixed
// slot at the row's right end.
// One Begin/End pair for a whole listbox paint. The measured
// breakdown of a card's repaint cost (soyo, 2026-12-20) put
// ~2.3 ms in D2DBegin (BindDC) and ~1.5 ms in D2DEnd (the flush)
// per row - more than everything the row actually draws. All
// items of one listbox paint share the same DC and coordinate
// space, so while the list's window proc has a paint bracketed
// (g_cardBatchArmed), the first card binds the render target and
// the rest draw into the open batch. The batch is closed from
// the main window's WM_DRAWITEM handler, right after the last
// card of the paint (see CloseCardBatchIfLast): the stock
// listbox releases the paint DC in its EndPaint, and an EndDraw
// after that fails with E_HANDLE and loses the whole batch -
// closing late is not an option, which is also why the surface
// outline is stroked into the batch at close time rather than
// in a post-paint pass. Outside a bracketed paint each card
// begins and ends its own batch, exactly as before.
static ID2D1RenderTarget* g_cardBatchRT = nullptr;
static HDC g_cardBatchDC = nullptr;
static bool g_cardBatchArmed = false;
static bool g_cardBatchWasOpen = false;

static void DrawProfileCard(const DRAWITEMSTRUCT* dis) {
    RECT rc = dis->rcItem;
    const auto& colors = ThemeGetColors();
    RECT listRc;
    GetClientRect(dis->hwndItem, &listRc);
    ID2D1RenderTarget* rt = nullptr;
    bool ownBatch = true;
    if (g_cardBatchArmed && g_cardBatchRT && g_cardBatchDC == dis->hDC) {
        rt = g_cardBatchRT;
        ownBatch = false;
    } else {
        rt = D2DBegin(dis->hDC, listRc);
        if (!rt) return;
        if (g_cardBatchArmed) {
            g_cardBatchRT = rt;
            g_cardBatchDC = dis->hDC;
            g_cardBatchWasOpen = true;
            ownBatch = false;
        }
    }
    // The rail is one glass surface: rows paint on the frosted
    // glass, and the selected row is a tinted rounded highlight
    // over it.
    FillRailGlassCached(rt, rc, listRc.bottom);
    int idx = (int)dis->itemID;
    if (idx < 0 || idx >= (int)g_profileCards.size()) {
        if (ownBatch) D2DEnd();
        return;
    }
    const auto& card = g_profileCards[idx];
    bool selected = (dis->itemState & ODS_SELECTED) != 0;

    // The card's content stops at the scrollbar's reserved strip:
    // the strip is the bar's zone whether the bar is showing or
    // not, so the highlight, miniature and name keep exactly the
    // same width in both states. (The glass fill above still spans
    // the full client width - the bar sits on the glass.)
    RECT rowRc = rc;
    int contentRight = listRc.right - RailBarReserve();
    if (rowRc.right > contentRight) rowRc.right = contentRight;
    InflateRect(&rowRc, -Dpi(5), -Dpi(3));
    if (selected) {
        D2DFillRounded(rt, rowRc, (float)Dpi(10),
                       BlendColor(colors.accent, colors.glass, 0.84));
        D2DStrokeRounded(rt, rowRc, (float)Dpi(10),
                         BlendColor(colors.accent, colors.glass, 0.35), 1.0f);
    } else if (card.isPresent) {
        // The present row is not a saved profile - it is the
        // live arrangement - and it used to be drawn exactly
        // like one, so its special role was invisible. It now
        // carries a permanent faint accent tint (weaker than
        // the selection fill, so selection still reads on top
        // of it) plus the live dot beside its name below.
        D2DFillRounded(rt, rowRc, (float)Dpi(10),
                       BlendColor(colors.accent, colors.glass, 0.92));
    }

    // A rail row: the profile's arrangement miniature on the left,
    // its name beside it, a disconnect icon at the right end
    // when some of its displays are not connected.
    int rowMidY = (rowRc.top + rowRc.bottom) / 2;
    RECT glyphRc = { rowRc.left + Dpi(7), rowMidY - Dpi(20),
                     rowRc.left + Dpi(7) + Dpi(48), rowMidY + Dpi(20) };
    DrawArrangementGlyph(rt, glyphRc, card.displays, card.available);

    int availCount = 0;
    for (char a : card.available) if (a) availCount++;
    bool allAvailable = availCount == (int)card.displays.size() &&
                        !card.displays.empty();

    IDWriteTextFormat* nameFmt = D2DTextFormat((float)Dpi(13),
        (selected || card.isPresent) ? DWRITE_FONT_WEIGHT_SEMI_BOLD
                                     : DWRITE_FONT_WEIGHT_NORMAL);
    // The name shares the miniature's vertical box, nudged up a
    // touch: DirectWrite centres the line box, and the ink sits
    // below the line box's centre, so an unnudged name reads low
    // next to the miniature.
    RECT nameRc = { glyphRc.right + Dpi(8), rowMidY - Dpi(20) - Dpi(2),
                    rowRc.right - Dpi(10), rowMidY + Dpi(20) - Dpi(2) };
    if (card.isPresent) {
        // The live dot: a filled accent disc at the name's left,
        // the "this is the current arrangement" marker. The name
        // shifts right to make room; nothing else about the row
        // moves.
        RECT dotRc = { nameRc.left, rowMidY - Dpi(4),
                       nameRc.left + Dpi(8), rowMidY + Dpi(4) };
        D2DFillEllipse(rt, dotRc, colors.accent);
        nameRc.left += Dpi(14);
    }
    // A profile that cannot fully load carries an icon in a
    // fixed slot at the row's right end: the DisconnectDisplay
    // glyph in the warning colour. An earlier version spelled
    // the state out in words ("N not connected"), but a text
    // badge is as wide as its wording - at the default window
    // size it ellipsised itself and crushed the name beside it
    // to "p...". The icon slot is always the same Dpi(24) wide,
    // so the name keeps the rest of the row, and the state
    // reads at a glance. The dimming stays as a second cue, and
    // the miniature shows which displays are the missing ones.
    int missing = (int)card.displays.size() - availCount;
    bool showMissingIcon = !card.isPresent && missing > 0;
    if (showMissingIcon)
        nameRc.right = rowRc.right - Dpi(10) - Dpi(24) - Dpi(6);
    D2DDrawText(rt, SanitizeDisplayName(card.name), nameRc, nameFmt,
                allAvailable ? colors.text : colors.textDim,
                DWRITE_TEXT_ALIGNMENT_LEADING);
    if (nameFmt) nameFmt->Release();
    if (showMissingIcon) {
        IDWriteTextFormat* iconFmt = D2DTextFormat((float)Dpi(16),
            DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
        RECT iconRc = { rowRc.right - Dpi(10) - Dpi(24),
                        rowMidY - Dpi(12),
                        rowRc.right - Dpi(10),
                        rowMidY + Dpi(12) };
        D2DDrawText(rt, L"\uEA14", iconRc, iconFmt,
                    colors.monitorDraggedBorder);
        if (iconFmt) iconFmt->Release();
    }
    if (ownBatch) D2DEnd();
}

// Draws the rail's own scrollbar into an already-open render
// target, over the cards: a translucent groove inset inside the
// rail's rounded outline, and a thumb that sits in the glass -
// a translucent shade of the text colour - firms up on hover,
// and takes the accent colour while it is being dragged. When
// the content fits, nothing is drawn: the reserved strip just
// stays glass, which is what keeps the card widths constant.
static void DrawRailScrollBar(ID2D1RenderTarget* rt, HWND hwnd) {
    RailBarMetrics m;
    if (!RailBarCompute(hwnd, m) || !m.active) return;
    const auto& colors = ThemeGetColors();
    float trackR = (m.track.right - m.track.left) / 2.0f;
    D2DFillRounded(rt, m.track, trackR, colors.text, 0.10f);
    float thumbR = (m.thumb.right - m.thumb.left) / 2.0f;
    if (g_railBarDrag)
        D2DFillRounded(rt, m.thumb, thumbR, colors.accent, 0.92f);
    else if (g_railBarHover)
        D2DFillRounded(rt, m.thumb, thumbR, colors.text, 0.52f);
    else
        D2DFillRounded(rt, m.thumb, thumbR, colors.text, 0.34f);
}

// Closes the shared card batch when the card just drawn is the
// last one this paint will draw, and strokes the rail's rounded
// outline into the batch (its place in the old post-paint pass).
// "Last" is decided against the paint DC's clip box: the listbox
// draws, in order, the visible items that intersect it, so when
// no later visible item intersects it, no more cards are coming.
// Runs inside the paint, while the DC is alive - see the batch
// comment above for why the close cannot wait until after the
// listbox's window proc returns.
static void CloseCardBatchIfLast(const DRAWITEMSTRUCT* dis) {
    if (!g_cardBatchRT) return;
    RECT clip;
    int cb = GetClipBox(dis->hDC, &clip);
    if (cb == ERROR) return;  // cannot decide; the post-paint pass retries
    HWND hList = dis->hwndItem;
    RECT listRc;
    GetClientRect(hList, &listRc);
    if (cb != NULLREGION) {
        int count = (int)SendMessageW(hList, LB_GETCOUNT, 0, 0);
        for (int j = (int)dis->itemID + 1; j < count; j++) {
            RECT ir;
            if (SendMessageW(hList, LB_GETITEMRECT, j, (LPARAM)&ir) == LB_ERR)
                break;
            if (ir.top >= listRc.bottom) break;
            RECT hit;
            if (IntersectRect(&hit, &ir, &clip)) return;  // more cards coming
        }
    }
    const auto& colors = ThemeGetColors();
    D2DStrokeRounded(g_cardBatchRT, listRc, (float)Dpi(16),
        BlendColor(colors.controlBorder, colors.glass, 0.45), 1.0f);
    // The scrollbar goes into the batch too, while it is open:
    // drawing it in a separate pass after the paint would cost
    // a second full-surface Begin/End on every scroll step.
    DrawRailScrollBar(g_cardBatchRT, dis->hwndItem);
    D2DEnd();
    g_cardBatchRT = nullptr;
    g_cardBatchDC = nullptr;
}

// The profile list's own window proc. The stock listbox erases
// its background with the flat brush the parent hands it in
// WM_CTLCOLORLISTBOX - a solid slab, and a mismatched band
// wherever the rows do not cover the client area. The subclass
// erases with the same frosted gradient the rows paint, and after
// each paint strokes the surface's rounded outline: the parent
// can only lay the rail's shadow, because the list window itself
// is the surface.
static LRESULT CALLBACK ProfileListProc(HWND hwnd, UINT msg,
                                        WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) {
        // While a card batch is open on this DC the surface is
        // being painted by the cards themselves (each starts with
        // the glass); a second bind here would fight the batch.
        // In the normal flow the erase precedes the items, so
        // this only guards a re-entrant erase.
        if (g_cardBatchRT && g_cardBatchDC == (HDC)wParam) return 1;
        HDC hdc = (HDC)wParam;
        RECT crc;
        GetClientRect(hwnd, &crc);
        if (ID2D1RenderTarget* rt = D2DBegin(hdc, crc)) {
            FillRailGlassCached(rt, crc, crc.bottom);
            D2DEnd();
        } else {
            FillRect(hdc, &crc, ThemeGetGlassBrush());
        }
        return 1;
    }
    if (msg == WM_PAINT) {
        // Bracket the stock paint so the cards share one
        // Begin/End pair (see g_cardBatchArmed). The batch is
        // normally closed by the main window's WM_DRAWITEM
        // handler while the paint is still in flight; this pass
        // only handles the leftovers: a batch somehow still open
        // (closed here as a best effort), or a paint that drew no
        // cards at all, which still needs the surface outline -
        // drawn in its own small pass, as before the batching.
        g_cardBatchArmed = true;
        g_cardBatchWasOpen = false;
        LRESULT r = CallWindowProcW(g_profileListOldProc, hwnd, msg,
                                    wParam, lParam);
        g_cardBatchArmed = false;
        RECT crc;
        GetClientRect(hwnd, &crc);
        const auto& colors = ThemeGetColors();
        if (g_cardBatchRT) {
            D2DStrokeRounded(g_cardBatchRT, crc, (float)Dpi(16),
                BlendColor(colors.controlBorder, colors.glass, 0.45),
                1.0f);
            DrawRailScrollBar(g_cardBatchRT, hwnd);
            D2DEnd();
            g_cardBatchRT = nullptr;
            g_cardBatchDC = nullptr;
        } else if (!g_cardBatchWasOpen) {
            // No card was drawn this paint (an empty stretch of
            // surface): the outline and the bar need their own
            // small pass. When a batch was opened and closed by
            // CloseCardBatchIfLast, both already went into it.
            HDC hdc = GetDC(hwnd);
            if (ID2D1RenderTarget* rt = D2DBegin(hdc, crc)) {
                D2DStrokeRounded(rt, crc, (float)Dpi(16),
                    BlendColor(colors.controlBorder, colors.glass,
                               0.45),
                    1.0f);
                DrawRailScrollBar(rt, hwnd);
                D2DEnd();
            }
            ReleaseDC(hwnd, hdc);
        }
        return r;
    }
    if (msg == WM_MOUSEWHEEL) {
        // The list no longer has the native bar's style, so its
        // scrolling is done here: honour the system wheel-lines
        // setting (or a page at a time), and carry sub-notch
        // deltas over between events so high-resolution wheels
        // and trackpads still accumulate into motion.
        RailBarMetrics m;
        if (RailBarCompute(hwnd, m) && m.active) {
            g_railBarWheelRem += GET_WHEEL_DELTA_WPARAM(wParam);
            int notches = g_railBarWheelRem / WHEEL_DELTA;
            g_railBarWheelRem -= notches * WHEEL_DELTA;
            if (notches != 0) {
                UINT lines = 3;
                SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0,
                                      &lines, 0);
                int top = (int)SendMessageW(hwnd, LB_GETTOPINDEX,
                                            0, 0);
                int nt = (lines == WHEEL_PAGESCROLL)
                             ? top - notches * m.page
                             : top - notches * (int)lines;
                if (nt < 0) nt = 0;
                if (nt > m.maxTop) nt = m.maxTop;
                if (nt != top) {
                    SendMessageW(hwnd, LB_SETTOPINDEX, nt, 0);
                    RailBarInvalidate(hwnd);
                }
            }
        }
        return 0;
    }
    if (msg == WM_MOUSEMOVE) {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (g_railBarDrag) {
            // The grabbed point of the thumb stays under the
            // pointer; the resulting offset snaps to whole rows,
            // which is the list's own scrolling granularity.
            RailBarMetrics m;
            if (RailBarCompute(hwnd, m) && m.active) {
                int travel = (m.track.bottom - m.track.top) -
                             (m.thumb.bottom - m.thumb.top);
                RECT crc;
                GetClientRect(hwnd, &crc);
                int count = (int)SendMessageW(hwnd, LB_GETCOUNT,
                                              0, 0);
                int maxOffset = count * m.itemH -
                                (crc.bottom - crc.top);
                if (travel > 0 && maxOffset > 0) {
                    double frac = (double)(pt.y - g_railBarGrabDy -
                                           m.track.top) / travel;
                    if (frac < 0) frac = 0;
                    if (frac > 1) frac = 1;
                    int offset = (int)(frac * maxOffset + 0.5);
                    int nt = (offset + m.itemH / 2) / m.itemH;
                    // The ends of the travel are exact: a drag
                    // to the very bottom lands on maxTop (the
                    // last row fully in view), not on the row
                    // the rounded offset happens to name.
                    if (frac >= 1.0) nt = m.maxTop;
                    if (frac <= 0.0) nt = 0;
                    if (nt < 0) nt = 0;
                    if (nt > m.maxTop) nt = m.maxTop;
                    int top = (int)SendMessageW(hwnd,
                                                LB_GETTOPINDEX, 0, 0);
                    if (nt != top)
                        SendMessageW(hwnd, LB_SETTOPINDEX, nt, 0);
                }
                RailBarInvalidate(hwnd);
            }
            return 0;
        }
        RailBarMetrics m;
        bool over = RailBarCompute(hwnd, m) && m.active &&
                    PtInRect(&m.strip, pt);
        if (over) {
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
        }
        if (over != g_railBarHover) {
            g_railBarHover = over;
            RailBarInvalidate(hwnd);
        }
        // Fall through: the stock proc tracks drag-selection.
    }
    if (msg == WM_MOUSELEAVE) {
        if (g_railBarHover && !g_railBarDrag) {
            g_railBarHover = false;
            RailBarInvalidate(hwnd);
        }
        // Fall through.
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RailBarMetrics m;
        if (RailBarCompute(hwnd, m) && m.active &&
            PtInRect(&m.strip, pt)) {
            if (PtInRect(&m.thumb, pt)) {
                g_railBarDrag = true;
                g_railBarGrabDy = pt.y - m.thumb.top;
                SetCapture(hwnd);
                RailBarInvalidate(hwnd);
            } else {
                // Track click: page toward the pointer.
                int top = (int)SendMessageW(hwnd, LB_GETTOPINDEX,
                                            0, 0);
                int nt = (pt.y < m.thumb.top) ? top - m.page
                                             : top + m.page;
                if (nt < 0) nt = 0;
                if (nt > m.maxTop) nt = m.maxTop;
                if (nt != top) {
                    SendMessageW(hwnd, LB_SETTOPINDEX, nt, 0);
                    RailBarInvalidate(hwnd);
                }
            }
            return 0;  // the bar took it; no selection change
        }
    }
    if (msg == WM_LBUTTONUP && g_railBarDrag) {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        g_railBarDrag = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        RailBarMetrics m;
        g_railBarHover = RailBarCompute(hwnd, m) && m.active &&
                         PtInRect(&m.strip, pt);
        RailBarInvalidate(hwnd);
        return 0;
    }
    if (msg == WM_CAPTURECHANGED && g_railBarDrag) {
        g_railBarDrag = false;
        RailBarInvalidate(hwnd);
        // Fall through.
    }
    return CallWindowProcW(g_profileListOldProc, hwnd, msg,
                           wParam, lParam);
}

static void RefreshProfileList() {
    int count = (int)SendMessageW(g_hProfileList, LB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        std::wstring* p = (std::wstring*)SendMessageW(g_hProfileList, LB_GETITEMDATA, i, 0);
        delete p;
    }

    SendMessageW(g_hProfileList, LB_RESETCONTENT, 0, 0);
    g_profileCards.clear();

    // Add present as first entry. The items are owner-drawn cards;
    // the string is only the name (never shown as a text row), and
    // the item data keeps carrying the profile name ("" = present)
    // for the selection handler.
    {
        ProfileCardData card;
        card.name = L"present";
        card.isPresent = true;
        card.displays = g_presentDisplays;
        card.available.assign(g_presentDisplays.size(), 1);
        g_profileCards.push_back(std::move(card));
    }
    int idx = (int)SendMessageW(g_hProfileList, LB_ADDSTRING, 0, (LPARAM)L"present");
    SendMessageW(g_hProfileList, LB_SETITEMDATA, idx, (LPARAM)new std::wstring(L""));

    // Add saved profiles with their saved arrangements
    auto profiles = GetProfileList();
    for (auto& p : profiles) {
        ProfileCardData card;
        card.name = p.name;
        card.displays = GetProfileDisplayList(p.name);
        card.available = PerDisplayAvailable(card.displays, g_presentDisplays);
        g_profileCards.push_back(std::move(card));
        int idx2 = (int)SendMessageW(g_hProfileList, LB_ADDSTRING, 0, (LPARAM)p.name.c_str());
        SendMessageW(g_hProfileList, LB_SETITEMDATA, idx2, (LPARAM)new std::wstring(p.name));
    }

    // One shared thumbnail scale for all cards, from the largest
    // arrangement extent (see DrawArrangementGlyph).
    g_cardGlyphMaxW = 0;
    g_cardGlyphMaxH = 0;
    for (auto& c : g_profileCards) {
        LONG minX = 0, minY = 0, maxX = 0, maxY = 0;
        for (auto& d : c.displays) {
            if (d.x < minX) minX = d.x;
            if (d.y < minY) minY = d.y;
            if (d.x + d.width > maxX) maxX = d.x + d.width;
            if (d.y + d.height > maxY) maxY = d.y + d.height;
        }
        if (maxX - minX > g_cardGlyphMaxW) g_cardGlyphMaxW = maxX - minX;
        if (maxY - minY > g_cardGlyphMaxH) g_cardGlyphMaxH = maxY - minY;
    }

    // The rail is sized to its rows in WM_SIZE; when the row
    // count has just changed (a profile saved or deleted), re-run
    // the layout so the card grows or shrinks with its content
    // instead of leaving a one-row window scrolling.
    if (g_hMainWnd) {
        RECT rc;
        GetClientRect(g_hMainWnd, &rc);
        SendMessageW(g_hMainWnd, WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM(rc.right, rc.bottom));
    }

    // Re-select current item
    if (g_isPresentSelected) {
        SendMessageW(g_hProfileList, LB_SETCURSEL, 0, 0);
    } else if (!g_selectedProfile.empty()) {
        for (int i = 0; i < (int)SendMessageW(g_hProfileList, LB_GETCOUNT, 0, 0); i++) {
            std::wstring* p = (std::wstring*)SendMessageW(g_hProfileList, LB_GETITEMDATA, i, 0);
            if (p && *p == g_selectedProfile) {
                SendMessageW(g_hProfileList, LB_SETCURSEL, i, 0);
                return;
            }
        }
    }
}

static void CleanupProfileListData() {
    int count = (int)SendMessageW(g_hProfileList, LB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        std::wstring* p = (std::wstring*)SendMessageW(g_hProfileList, LB_GETITEMDATA, i, 0);
        delete p;
    }
}

// --- Update right pane ---

static void UpdateDetails() {
    if (!g_hDetailsList) return;
    ListView_DeleteAllItems(g_hDetailsList);
    for (size_t i = 0; i < g_currentDisplays.size(); i++) {
        auto& d = g_currentDisplays[i];
        std::wstring idx = std::to_wstring(i);
        std::wstring res = std::to_wstring(d.width) + L"x" + std::to_wstring(d.height);
        std::wstring pos = std::to_wstring(d.x) + L", " + std::to_wstring(d.y);
        LVITEMW item = {};
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = idx.data();
        SendMessageW(g_hDetailsList, LVM_INSERTITEMW, 0, (LPARAM)&item);
        auto setSub = [&](int col, LPWSTR text) {
            LVITEMW sub = {};
            sub.mask = LVIF_TEXT;
            sub.iItem = (int)i;
            sub.iSubItem = col;
            sub.pszText = text;
            SendMessageW(g_hDetailsList, LVM_SETITEMTEXTW, (WPARAM)i, (LPARAM)&sub);
        };
        setSub(1, d.friendlyName.data());
        setSub(2, res.data());
        setSub(3, pos.data());
    }
}

// Fits the profile cards to the list's height: the cards share
// the column evenly (never below the compact minimum), so the
// left column is filled the way the design sample fills it
// instead of stacking short rows at the top.
static void UpdateCardHeights() {
    if (!g_hProfileList) return;
    int count = (int)SendMessageW(g_hProfileList, LB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    // Rail rows are a fixed height in the canvas design; the rail
    // scrolls when the profiles outgrow it instead of stretching
    // the rows to fill the column.
    int h = Dpi(56);
    g_cardItemHeight = h;
    for (int i = 0; i < count; i++)
        SendMessageW(g_hProfileList, LB_SETITEMHEIGHT, i, h);
    InvalidateRect(g_hProfileList, NULL, TRUE);
}

static void GeneratePresentDefaultName() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf(buf, 64, L"%ddisplays_%04d%02d%02d_%02d%02d",
        (int)g_presentDisplays.size(),
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    SetWindowTextW(g_hEditProfileName, buf);
}

static void SelectPresent() {
    g_isPresentSelected = true;
    g_selectedProfile.clear();
    g_currentDisplays = g_presentDisplays;
    InvalidateRect(g_hLayout, NULL, TRUE);
    UpdateDetails();
    GeneratePresentDefaultName();
    EnableWindow(g_hBtnSave, TRUE);
    EnableWindow(g_hBtnLoad, FALSE);
    EnableWindow(g_hBtnEdit, FALSE);
}

static void SelectProfile(const std::wstring& name) {
    g_isPresentSelected = false;
    g_selectedProfile = name;
    g_currentDisplays = GetProfileDisplayList(name);
    InvalidateRect(g_hLayout, NULL, TRUE);
    UpdateDetails();
    SetWindowTextW(g_hEditProfileName, name.c_str());
    bool loadable = IsProfileLoadable(g_currentDisplays);
    EnableWindow(g_hBtnSave, TRUE);
    EnableWindow(g_hBtnLoad, loadable);
    EnableWindow(g_hBtnEdit, TRUE);
}

// --- Popup menu item glyphs ---
// A native popup item's icon is a bitmap (MENUITEMINFO hbmpItem).
// The bitmap is rendered from the same Segoe Fluent Icons glyph
// the owner-drawn buttons paint with: the glyph is drawn white on
// black with GDI (which never writes the DIB's alpha channel),
// then the luminance becomes the alpha and the colour is applied
// premultiplied - the form menu bitmaps are expected in. Sized to
// the menu's check area, so it scales with the menu's own DPI.

static HBITMAP CreateMenuGlyphBitmap(const wchar_t* glyph, COLORREF color) {
    if (!glyph || !glyph[0]) return nullptr;
    LONG packed = GetMenuCheckMarkDimensions();
    int w = LOWORD(packed), h = HIWORD(packed);
    if (w <= 0 || h <= 0) return nullptr;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(nullptr);
    if (!mem) return nullptr;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(mem);
        return nullptr;
    }
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, dib);
    HFONT font = CreateFontW(-h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
    HFONT oldFont = font ? (HFONT)SelectObject(mem, font) : nullptr;
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT rc = { 0, 0, w, h };
    DrawTextW(mem, glyph, 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (oldFont) SelectObject(mem, oldFont);
    if (font) DeleteObject(font);
    SelectObject(mem, oldBmp);
    DeleteDC(mem);
    // Luminance -> alpha, tint applied premultiplied.
    BYTE* px = (BYTE*)bits;
    int r = GetRValue(color), g = GetGValue(color), b = GetBValue(color);
    for (int i = 0; i < w * h; i++) {
        BYTE* p = px + i * 4;
        int a = p[0];
        if (p[1] > a) a = p[1];
        if (p[2] > a) a = p[2];
        p[0] = (BYTE)(b * a / 255);
        p[1] = (BYTE)(g * a / 255);
        p[2] = (BYTE)(r * a / 255);
        p[3] = (BYTE)a;
    }
    return dib;
}

// Appends one popup item carrying a glyph icon. The bitmap is
// collected in `bitmaps`; the caller deletes them once the menu
// is destroyed. A null glyph (or a failed render) leaves the item
// text-only rather than failing the menu.
static void AppendMenuItem(HMENU hMenu, UINT id, const wchar_t* text,
                           const wchar_t* glyph, bool grayed,
                           std::vector<HBITMAP>& bitmaps,
                           COLORREF tint = 0) {
    AppendMenuW(hMenu, MF_STRING | (grayed ? MF_GRAYED : 0), id, text);
    if (!glyph) return;
    HBITMAP bmp = CreateMenuGlyphBitmap(glyph,
        tint != 0 ? tint
                  : (grayed ? GetSysColor(COLOR_GRAYTEXT)
                            : GetSysColor(COLOR_MENUTEXT)));
    if (!bmp) return;
    MENUITEMINFOW mii = {};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_BITMAP;
    mii.hbmpItem = bmp;
    if (SetMenuItemInfoW(hMenu, id, FALSE, &mii)) {
        bitmaps.push_back(bmp);
    } else {
        DeleteObject(bmp);
    }
}

static void DeleteMenuBitmaps(std::vector<HBITMAP>& bitmaps) {
    for (HBITMAP b : bitmaps) DeleteObject(b);
    bitmaps.clear();
}

// --- Header popup (the former menu bar's commands) ---
// There is no menu bar: the window opens with its content. The
// commands the menu bar held live behind the header's menu button
// as a popup, under their existing command ids.

static void ShowHeaderPopup(HWND hwnd) {
    RECT rc;
    GetWindowRect(g_hBtnAdv, &rc);
    HMENU hPopup = CreatePopupMenu();
    std::vector<HBITMAP> bitmaps;
    AppendMenuItem(hPopup, IDC_BTN_REFRESH, L"Refresh", L"\uE72C", false, bitmaps);
    AppendMenuItem(hPopup, IDM_EDIT_SAVE_NEW, L"Save profile", L"\uE74E", false, bitmaps);
    AppendMenuW(hPopup, MF_SEPARATOR, 0, NULL);
    AppendMenuItem(hPopup, IDM_ADV_HISTORY, L"History", L"\uE81C", false, bitmaps);
    AppendMenuW(hPopup, MF_SEPARATOR, 0, NULL);
    // While the startup check has an update waiting, the item's
    // glyph is tinted with the accent colour - the menu-side half
    // of the badge on the button itself.
    AppendMenuItem(hPopup, IDM_ADV_CHECK_UPDATE, L"Check updates", L"\uE895",
                   false, bitmaps,
                   g_updateBadge ? ThemeGetColors().accent : 0);
    // The installed version sits greyed at the foot of the menu (the
    // usual About position). A loose (unpackaged) exe has no version
    // to state, so the item is omitted there.
    std::wstring version = GetInstalledAppVersion();
    if (!version.empty()) {
        AppendMenuItem(hPopup, IDM_APP_VERSION,
                       (L"Version " + version).c_str(), L"\uE946", true, bitmaps);
    }
    // Drop straight down from the button with the left edges aligned,
    // the same convention as the Edit split button's dropdown.
    TrackPopupMenu(hPopup, TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0, hwnd, NULL);
    DestroyMenu(hPopup);
    DeleteMenuBitmaps(bitmaps);
}

// --- Status bar window proc ---

// --- Layout visualization ---

static void DrawMonitorLayout(HWND hwnd, HDC hdc) {
    RECT rc;
    GetClientRect(hwnd, &rc);

    const auto& colors = ThemeGetColors();
    // The pane is a slice of the stage: it paints the same
    // diagonal gradient as the main window, mapped to main-window
    // coordinates, so the screens float on one continuous ground.
    ID2D1RenderTarget* rt = D2DBegin(hdc, rc);
    if (!rt) return;
    {
        RECT wr;
        GetWindowRect(hwnd, &wr);
        POINT origin = { wr.left, wr.top };
        if (g_hMainWnd) MapWindowPoints(NULL, g_hMainWnd, &origin, 1);
        RECT mrc = {};
        if (g_hMainWnd) GetClientRect(g_hMainWnd, &mrc);
        D2DFillStage(rt, rc, origin.x, origin.y,
                     mrc.right - mrc.left, mrc.bottom - mrc.top);
    }

    if (g_currentDisplays.empty()) {
        IDWriteTextFormat* fmt = D2DTextFormat((float)Dpi(14),
            DWRITE_FONT_WEIGHT_NORMAL);
        D2DDrawText(rt, L"No display information", rc, fmt, colors.textDim);
        if (fmt) fmt->Release();
        D2DEnd();
        return;
    }

    LONG minX = 0, minY = 0, maxX = 0, maxY = 0;
    for (auto& d : g_currentDisplays) {
        if (d.x < minX) minX = d.x;
        if (d.y < minY) minY = d.y;
        if (d.x + d.width > maxX) maxX = d.x + d.width;
        if (d.y + d.height > maxY) maxY = d.y + d.height;
    }
    LONG totalW = maxX - minX;
    LONG totalH = maxY - minY;
    if (totalW == 0 || totalH == 0) {
        D2DEnd();
        return;
    }

    int pad = Dpi(20);
    int drawW = rc.right - pad * 2;
    int drawH = rc.bottom - pad * 2;

    double scaleX = (double)drawW / totalW;
    double scaleY = (double)drawH / totalH;
    double scale = (scaleX < scaleY) ? scaleX : scaleY;

    int offX = pad + (int)((drawW - totalW * scale) / 2);
    int offY = pad + (int)((drawH - totalH * scale) / 2);

    // Tiles at each display's true aspect ratio: one uniform scale
    // for the whole arrangement, and every tile edge computed from
    // the arrangement's cumulative coordinates. Two displays that
    // share an edge in reality get the same pixel edge here, so
    // adjacent tiles touch exactly - no gap, no overlap - and every
    // tile keeps its display's shape. (An earlier version grew
    // tiles independently to fill the pane; that filled the space
    // but stretched a 16:9 display into a near-square, so the shape
    // stopped identifying the display.)
    // Tile boxes first, so the arrangement can pick ONE name size
    // for all its tiles: the tier of the median tile height. (Per-
    // tile sizing drew a mixed row at several sizes at once.)
    std::vector<RECT> boxes;
    boxes.reserve(g_currentDisplays.size());
    // When a saved profile is on the stage, mark the displays it
    // cannot reach: the same per-display matching the rail cards
    // use, so the stage and the rail never disagree about which
    // displays are missing.
    std::vector<char> stageAvail;
    if (!g_isPresentSelected)
        stageAvail = PerDisplayAvailable(g_currentDisplays, g_presentDisplays);

    for (auto& d : g_currentDisplays) {
        RECT boxRc;
        boxRc.left   = offX + (int)std::lround((d.x - minX) * scale);
        boxRc.right  = offX + (int)std::lround((d.x + d.width - minX) * scale);
        boxRc.top    = offY + (int)std::lround((d.y - minY) * scale);
        boxRc.bottom = offY + (int)std::lround((d.y + d.height - minY) * scale);
        if (boxRc.right - boxRc.left < 2) boxRc.right = boxRc.left + 2;
        if (boxRc.bottom - boxRc.top < 2) boxRc.bottom = boxRc.top + 2;
        boxes.push_back(boxRc);
    }
    float uniformNameSize = 0.0f;
    if (!boxes.empty()) {
        std::vector<int> innerHs;
        for (auto& b : boxes)
            innerHs.push_back((b.bottom - b.top) - Dpi(3) - Dpi(8));
        std::sort(innerHs.begin(), innerHs.end());
        uniformNameSize = TileNameSizeForInnerH(
            innerHs[innerHs.size() / 2]);
    }

    int index = 0;
    for (auto& d : g_currentDisplays) {
        RECT boxRc = boxes[index];
        bool isPrimary = (d.x == 0 && d.y == 0);
        bool unavailable = index < (int)stageAvail.size() && !stageAvail[index];
        D2DShadow(rt, boxRc, (float)Dpi(7));
        DrawMonitorTile(rt, boxRc, index, d.friendlyName, d.width, d.height,
                        isPrimary ? colors.monitorPrimary : colors.monitorActive,
                        isPrimary ? colors.monitorPrimaryBorder : colors.monitorActiveBorder,
                        0, false, isPrimary, colors.text, colors.textDim,
                        uniformNameSize, unavailable);
        index++;
    }
    D2DEnd();
}

static LRESULT CALLBACK LayoutProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        DrawMonitorLayout(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Save dialog ---

struct SaveDialogParams {
    std::wstring profileName;
    bool isOverwrite;
};

static LRESULT CALLBACK SaveDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        SaveDialogParams* params = (SaveDialogParams*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)params);

        ThemeApplyDarkTitleBar(hwnd);

        CreateLabel(hwnd, L"Profile name:", Dpi(10), Dpi(12), Dpi(120), Dpi(22));
        HWND hEdit = CreateEdit(hwnd, IDC_EDIT_NAME, Dpi(10), Dpi(38), Dpi(270), Dpi(26));

        if (params && params->isOverwrite) {
            SetWindowTextW(hEdit, params->profileName.c_str());
        }

        CreateBtn(hwnd, L"Save", IDC_BTN_OK, Dpi(100), Dpi(75), Dpi(90), Dpi(32));
        CreateBtn(hwnd, L"Cancel", IDCANCEL, Dpi(200), Dpi(75), Dpi(90), Dpi(32));
        SetFocus(hEdit);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.bg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetBgBrush();
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.controlBg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetControlBgBrush();
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_OK: {
            wchar_t buf[256] = {};
            GetDlgItemTextW(hwnd, IDC_EDIT_NAME, buf, 256);
            std::wstring name(buf);
            if (name.empty()) {
                MessageBoxW(hwnd, L"Enter a profile name.", L"Error", MB_OK);
                return 0;
            }
            if (!IsValidProfileName(name)) {
                MessageBoxW(hwnd, L"Invalid profile name. Names must not contain \\ / : * ? \" < > |, must not end with a dot or space, and must not be a reserved device name.", L"Error", MB_OK);
                return 0;
            }

            // Check if profile exists (for history snapshot)
            if (ProfileExists(name)) {
                std::vector<unsigned char> data;
                if (ReadProfileBinary(name, data)) {
                    HistorySaveSnapshot(name, HistoryAction::Overwrite, data);
                }
            }

            int r = SaveProfile(name);
            if (r == 0) {
                SetStatus(L"Saved: " + name);
                RefreshProfileList();
                SelectProfile(name);
                EnableWindow(g_hMainWnd, TRUE);
                DestroyWindow(hwnd);
            } else {
                MessageBoxW(hwnd, L"Save failed.", L"Error", MB_OK);
            }
            return 0;
        }
        case IDCANCEL:
            EnableWindow(g_hMainWnd, TRUE);
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_DESTROY:
        EnableWindow(g_hMainWnd, TRUE);
        SetForegroundWindow(g_hMainWnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- History dialog ---

static std::vector<HistoryEntry> g_historyEntries;
static int g_historySelIndex = -1;

static void RefreshHistoryList(HWND hList) {
    SendMessageW(hList, LB_RESETCONTENT, 0, 0);
    g_historyEntries = HistoryGetEntries();

    for (auto& e : g_historyEntries) {
        const wchar_t* actionStr = (e.action == HistoryAction::Overwrite) ? L"Overwrite" : L"Delete";
        std::wstring line = e.timestamp + L"  |  " + std::wstring(actionStr) + L"  |  " + e.profileName;
        SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)line.c_str());
    }
}

static void UpdateHistoryPreview(HWND hPreview, int selIndex) {
    if (selIndex < 0 || selIndex >= (int)g_historyEntries.size()) {
        SetWindowTextW(hPreview, L"");
        return;
    }

    auto& entry = g_historyEntries[selIndex];
    std::wstring text = L"Profile: " + entry.profileName + L"\r\n";
    text += L"Action: " + std::wstring((entry.action == HistoryAction::Overwrite) ? L"Overwrite" : L"Delete") + L"\r\n";
    text += L"Time: " + entry.timestamp + L"\r\n\r\n";

    // Parse the binary data to show display info
    std::vector<unsigned char> data;
    if (HistoryLoadEntry(entry.file, data)) {
        std::wstring tempPath = GetDataDir() + L"history\\temp_preview.bin";
        {
            std::ofstream f(tempPath.c_str(), std::ios::binary);
            if (f) {
                f.write(reinterpret_cast<const char*>(data.data()), data.size());
            }
        }

        std::vector<DISPLAYCONFIG_PATH_INFO> paths;
        std::vector<DISPLAYCONFIG_MODE_INFO> modes;
        std::vector<std::wstring> names;
        if (LoadSavedState(paths, modes, tempPath, &names)) {
            for (size_t i = 0; i < paths.size(); i++) {
                std::wstring fn = (i < names.size()) ? names[i] : L"Unknown";
                LONG x = 0, y = 0, w = 0, h = 0;
                if (paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                    paths[i].sourceInfo.modeInfoIdx < modes.size()) {
                    auto& mode = modes[paths[i].sourceInfo.modeInfoIdx];
                    if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                        x = mode.sourceMode.position.x;
                        y = mode.sourceMode.position.y;
                        w = mode.sourceMode.width;
                        h = mode.sourceMode.height;
                    }
                }
                text += L"- " + fn + L"  " + std::to_wstring(w) + L"x" + std::to_wstring(h) +
                    L"  (" + std::to_wstring(x) + L"," + std::to_wstring(y) + L")\r\n";
            }
        }
        DeleteFileW(tempPath.c_str());
    }

    SetWindowTextW(hPreview, text.c_str());
}

static LRESULT CALLBACK HistoryDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        ThemeApplyDarkTitleBar(hwnd);

        CreateLabel(hwnd, L"History (newest first):", Dpi(10), Dpi(10), Dpi(400), Dpi(20));

        HWND hList = CreateListBox(hwnd, IDC_HIST_LIST, Dpi(10), Dpi(34), Dpi(460), Dpi(150));

        CreateLabel(hwnd, L"Preview:", Dpi(10), Dpi(192), Dpi(100), Dpi(20));
        HWND hPreview = CreateMultiLineEdit(hwnd, IDC_HIST_PREVIEW, Dpi(10), Dpi(214), Dpi(460), Dpi(130));

        CreateBtn(hwnd, L"Restore", IDC_HIST_RESTORE, Dpi(300), Dpi(354), Dpi(90), Dpi(32));
        CreateBtn(hwnd, L"Close", IDCANCEL, Dpi(400), Dpi(354), Dpi(70), Dpi(32));

        RefreshHistoryList(hList);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.bg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetBgBrush();
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.controlBg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetControlBgBrush();
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_HIST_LIST:
            if (HIWORD(wParam) == LBN_SELCHANGE) {
                HWND hList = GetDlgItem(hwnd, IDC_HIST_LIST);
                int sel = (int)SendMessageW(hList, LB_GETCURSEL, 0, 0);
                g_historySelIndex = sel;
                UpdateHistoryPreview(GetDlgItem(hwnd, IDC_HIST_PREVIEW), sel);
            }
            return 0;
        case IDC_HIST_RESTORE: {
            if (g_historySelIndex < 0 || g_historySelIndex >= (int)g_historyEntries.size()) {
                MessageBoxW(hwnd, L"Select a history entry to restore.", L"Error", MB_OK);
                return 0;
            }
            auto& entry = g_historyEntries[g_historySelIndex];

            std::wstring msg = L"Restore profile \"" + entry.profileName + L"\" from history?\n";
            msg += L"This will overwrite the current profile if it exists.";

            if (MessageBoxW(hwnd, msg.c_str(), L"Confirm Restore", MB_YESNO) == IDYES) {
                if (ProfileExists(entry.profileName)) {
                    std::vector<unsigned char> currentData;
                    if (ReadProfileBinary(entry.profileName, currentData)) {
                        HistorySaveSnapshot(entry.profileName, HistoryAction::Overwrite, currentData);
                    }
                }

                if (HistoryRestore(entry.file, entry.profileName)) {
                    SetStatus(L"Restored: " + entry.profileName);
                    RefreshProfileList();
                    if (g_selectedProfile == entry.profileName) {
                        SelectProfile(entry.profileName);
                    }
                    MessageBoxW(hwnd, L"Profile restored.", L"Success", MB_OK);
                    RefreshHistoryList(GetDlgItem(hwnd, IDC_HIST_LIST));
                    SetWindowTextW(GetDlgItem(hwnd, IDC_HIST_PREVIEW), L"");
                    g_historySelIndex = -1;
                } else {
                    MessageBoxW(hwnd, L"Restore failed.", L"Error", MB_OK);
                }
            }
            return 0;
        }
        case IDCANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_DESTROY:
        EnableWindow(g_hMainWnd, TRUE);
        SetForegroundWindow(g_hMainWnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Name input dialog (for copy/rename) ---

struct NameDialogParams {
    const wchar_t* prompt;
    std::wstring defaultValue;
    std::wstring sourceName;
    bool isRename;
};

static LRESULT CALLBACK NameInputDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        NameDialogParams* params = (NameDialogParams*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)params);

        ThemeApplyDarkTitleBar(hwnd);

        CreateLabel(hwnd, params->prompt, Dpi(10), Dpi(12), Dpi(300), Dpi(22));
        HWND hEdit = CreateEdit(hwnd, IDC_EDIT_NAME, Dpi(10), Dpi(38), Dpi(300), Dpi(26));
        if (!params->defaultValue.empty()) {
            SetWindowTextW(hEdit, params->defaultValue.c_str());
        }
        CreateBtn(hwnd, L"OK", IDC_BTN_OK, Dpi(120), Dpi(75), Dpi(90), Dpi(32));
        CreateBtn(hwnd, L"Cancel", IDCANCEL, Dpi(220), Dpi(75), Dpi(90), Dpi(32));
        SetFocus(hEdit);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.bg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetBgBrush();
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.controlBg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetControlBgBrush();
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_OK: {
            wchar_t buf[256] = {};
            GetDlgItemTextW(hwnd, IDC_EDIT_NAME, buf, 256);
            std::wstring newName(buf);
            if (newName.empty()) {
                MessageBoxW(hwnd, L"Enter a name.", L"Error", MB_OK);
                return 0;
            }
            if (!IsValidProfileName(newName)) {
                MessageBoxW(hwnd, L"Invalid profile name. Names must not contain \\ / : * ? \" < > |, must not end with a dot or space, and must not be a reserved device name.", L"Error", MB_OK);
                return 0;
            }
            NameDialogParams* params = (NameDialogParams*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

            if (params->isRename) {
                if (ProfileExists(newName)) {
                    MessageBoxW(hwnd, L"A profile with that name already exists.", L"Error", MB_OK);
                    return 0;
                }
                int r = RenameProfile(params->sourceName, newName);
                if (r == 0) {
                    SetStatus(L"Renamed: " + params->sourceName + L" -> " + newName);
                    g_selectedProfile = newName;
                    RefreshProfileList();
                    SelectProfile(newName);
                    EnableWindow(g_hMainWnd, TRUE);
                    DestroyWindow(hwnd);
                } else {
                    MessageBoxW(hwnd, L"Rename failed.", L"Error", MB_OK);
                }
            } else {
                if (ProfileExists(newName)) {
                    MessageBoxW(hwnd, L"A profile with that name already exists.", L"Error", MB_OK);
                    return 0;
                }
                int r = CopyProfile(params->sourceName, newName);
                if (r == 0) {
                    SetStatus(L"Copied: " + params->sourceName + L" -> " + newName);
                    RefreshProfileList();
                    EnableWindow(g_hMainWnd, TRUE);
                    DestroyWindow(hwnd);
                } else {
                    MessageBoxW(hwnd, L"Copy failed.", L"Error", MB_OK);
                }
            }
            return 0;
        }
        case IDCANCEL:
            EnableWindow(g_hMainWnd, TRUE);
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_DESTROY:
        EnableWindow(g_hMainWnd, TRUE);
        SetForegroundWindow(g_hMainWnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Update dialog ---
// Shows the result of an update check and, when an update exists,
// offers the apply step as a second, explicit action in the same
// dialog (no native confirm box). The check and the apply run on
// worker threads; results come back as WM_UPDATE_*_DONE messages
// carrying a heap-allocated AppUpdateResult.

struct UpdateDialogState {
    HWND hText = nullptr;
    HWND hApply = nullptr;
    HWND hReleases = nullptr;
};

static void StartUpdateCheck(HWND hDlg) {
    std::thread([hDlg]() {
        auto* r = new AppUpdateResult(CheckForAppUpdate());
        if (!PostMessageW(hDlg, WM_UPDATE_CHECK_DONE, 0, (LPARAM)r)) delete r;
    }).detach();
}

static void StartUpdateApply(HWND hDlg) {
    std::thread([hDlg]() {
        // Non-interactive on purpose: the interactive variant hands
        // the screen to the App Installer window, which is exactly
        // the interruption this flow exists to avoid. The deployment
        // runs through the deployment service; this dialog reports
        // the states. (The process is normally terminated by the
        // deployment before the call returns - a returned result is
        // the exception, and is reported the same way.)
        auto* r = new AppUpdateResult(ApplyAppUpdate(false));
        if (!PostMessageW(hDlg, WM_UPDATE_APPLY_DONE, 0, (LPARAM)r)) delete r;
    }).detach();
}

static LRESULT CALLBACK UpdateDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* state = (UpdateDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        state = (UpdateDialogState*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)state);

        ThemeApplyDarkTitleBar(hwnd);

        state->hText = CreateWindowExW(0, L"STATIC", L"Checking for updates...",
            WS_CHILD | WS_VISIBLE, Dpi(12), Dpi(12), Dpi(380), Dpi(72),
            hwnd, (HMENU)(intptr_t)IDC_UPDATE_TEXT, g_hInst, NULL);
        SetFont(state->hText);
        state->hApply = CreateBtn(hwnd, L"Update now", IDC_UPDATE_APPLY,
                                  Dpi(170), Dpi(100), Dpi(110), Dpi(32));
        ShowWindow(state->hApply, SW_HIDE);
        // Shown when the in-app check cannot serve this installation
        // (no .appinstaller association, or the check failed): the
        // releases page is the update path there.
        state->hReleases = CreateBtn(hwnd, L"Releases page", IDC_UPDATE_RELEASES,
                                     Dpi(140), Dpi(100), Dpi(140), Dpi(32));
        ShowWindow(state->hReleases, SW_HIDE);
        CreateBtn(hwnd, L"Close", IDCANCEL, Dpi(292), Dpi(100), Dpi(100), Dpi(32));
        StartUpdateCheck(hwnd);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.bg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetBgBrush();
    }
    case WM_UPDATE_CHECK_DONE: {
        std::unique_ptr<AppUpdateResult> r((AppUpdateResult*)lParam);
        if (!state) return 0;
        std::wstring text;
        switch (r->outcome) {
        case UpdateCheckOutcome::UpToDate:
            text = L"No updates available. You are on version " +
                   r->currentVersion + L".";
            // A fresh check supersedes the startup check: if it
            // says up to date, the badge comes off.
            if (g_updateBadge) {
                g_updateBadge = false;
                if (g_hBtnAdv) InvalidateRect(g_hBtnAdv, NULL, FALSE);
            }
            break;
        case UpdateCheckOutcome::Available:
            text = L"A newer version is available. You are on version " +
                   r->currentVersion + L".";
            ShowWindow(state->hApply, SW_SHOW);
            EnableWindow(state->hApply, TRUE);
            break;
        case UpdateCheckOutcome::Required:
            text = L"A newer version is available and is required by the "
                   L"update policy. You are on version " +
                   r->currentVersion + L".";
            ShowWindow(state->hApply, SW_SHOW);
            EnableWindow(state->hApply, TRUE);
            break;
        case UpdateCheckOutcome::NotPackaged:
            text = L"Update checks are not available for this installation "
                   L"(it was not installed from the .appinstaller file). "
                   L"The latest version is on the releases page.";
            ShowWindow(state->hReleases, SW_SHOW);
            EnableWindow(state->hReleases, TRUE);
            break;
        case UpdateCheckOutcome::Failed:
            text = L"Update check failed: " + r->message +
                   L" You can also check the releases page.";
            ShowWindow(state->hReleases, SW_SHOW);
            EnableWindow(state->hReleases, TRUE);
            break;
        }
        SetWindowTextW(state->hText, text.c_str());
        return 0;
    }
    case WM_UPDATE_APPLY_DONE: {
        std::unique_ptr<AppUpdateResult> r((AppUpdateResult*)lParam);
        if (!state) return 0;
        ShowWindow(state->hApply, SW_HIDE);
        if (r->applied) {
            SetWindowTextW(state->hText,
                           L"Update applied. Restart the app to run the new version.");
        } else {
            // A failed update must never fail silently: the dialog
            // keeps the reason, with the hresult when there is one,
            // and the same result is in update-result.txt /
            // update-status.txt under the data directory.
            std::wstring text = L"Update failed: " + r->message;
            if (r->hresult != 0) {
                wchar_t hr[32];
                swprintf(hr, 32, L" (0x%08lX)", (unsigned long)r->hresult);
                text += hr;
            }
            SetWindowTextW(state->hText, text.c_str());
            ShowWindow(state->hReleases, SW_SHOW);
            EnableWindow(state->hReleases, TRUE);
        }
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_UPDATE_APPLY:
            if (state) {
                EnableWindow(state->hApply, FALSE);
                SetWindowTextW(state->hText,
                               L"Updating... The app closes while the update "
                               L"is applied; reopen it afterwards to run the "
                               L"new version.");
                StartUpdateApply(hwnd);
            }
            return 0;
        case IDC_UPDATE_RELEASES:
            ShellExecuteW(NULL, L"open",
                          L"https://github.com/TomoTom0/display-toggle/releases/latest",
                          NULL, NULL, SW_SHOWNORMAL);
            return 0;
        case IDCANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_DESTROY:
        EnableWindow(g_hMainWnd, TRUE);
        SetForegroundWindow(g_hMainWnd);
        return 0;
    case WM_NCDESTROY:
        delete state;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Overwrite confirmation helper ---

static void DoOverwrite(HWND hwnd) {
    if (g_isPresentSelected || g_selectedProfile.empty()) {
        MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
        return;
    }
    std::wstring msg = L"Overwrite layout of profile \"" + g_selectedProfile + L"\" with current display config?";
    if (MessageBoxW(hwnd, msg.c_str(), L"Confirm Overwrite", MB_YESNO) == IDYES) {
        std::vector<unsigned char> data;
        if (ReadProfileBinary(g_selectedProfile, data)) {
            HistorySaveSnapshot(g_selectedProfile, HistoryAction::Overwrite, data);
        }
        int r = SaveProfile(g_selectedProfile);
        if (r != 0) ReportError(L"Save failed");
        else SetStatus(L"Saved: " + g_selectedProfile);
        if (r == 0) {
            SelectProfile(g_selectedProfile);
        }
    }
}

// --- Main Window ---

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_hMainWnd = hwnd;
        DpiInit(hwnd);
        // Do not call ThemeInit() here: it invalidates the cached theme
        // brushes, which are still registered as the background brushes of
        // every window class. ThemeInit() already ran in WinMain before
        // class registration.
        CreateFonts();
        ThemeApplyDarkTitleBar(hwnd);
        {   // The window has no caption (see WM_NCCALCSIZE); keep
            // the drop shadow a framed window would have.
            MARGINS m = { 1, 1, 1, 1 };
            DwmExtendFrameIntoClientArea(hwnd, &m);
        }
        HistoryInit();

        // Header: the app title (painted in WM_PAINT, not a
        // control), a gear button holding the former menu bar's
        // commands, and the window controls - the caption is gone,
        // so they live in the header row. No menu bar, and no
        // section captions anywhere.
        g_hBtnAdv = CreateIconBtn(hwnd, L"", IDC_BTN_ADV, 0, 0, 30, 28);
        g_hBtnMin = CreateIconBtn(hwnd, L"", IDC_BTN_MIN, 0, 0, 30, 28);
        g_hBtnMax = CreateIconBtn(hwnd, L"", IDC_BTN_MAX, 0, 0, 30, 28);
        g_hBtnClose = CreateIconBtn(hwnd, L"", IDC_BTN_CLOSE, 0, 0, 30, 28);

        // Create all controls at dummy position; WM_SIZE will layout them
        // No WS_VSCROLL: the rail draws and operates its own
        // scrollbar (see RailBarCompute / ProfileListProc). The
        // stock bar was an OS-drawn flat slab on a glass surface,
        // and its coming and going changed the card widths.
        g_hProfileList = CreateWindowExW(0, L"LISTBOX", L"",
            WS_CHILD | WS_VISIBLE | LBS_NOTIFY | LBS_OWNERDRAWVARIABLE |
            LBS_HASSTRINGS | WS_TABSTOP,
            0, 0, 100, 100, hwnd, (HMENU)(intptr_t)IDC_LIST_PROFILES, g_hInst, NULL);
        SetFont(g_hProfileList);
        g_profileListOldProc = (WNDPROC)SetWindowLongPtrW(
            g_hProfileList, GWLP_WNDPROC, (LONG_PTR)ProfileListProc);

        // Tab switch for small windows (layout / details take turns
        // in the same area); created before the two panes so they
        // stay above it, and shown only in tabbed mode by WM_SIZE.
        g_hTab = CreateWindowExW(0, WC_TABCONTROLW, L"",
            WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP, 0, 0, 100, 100, hwnd,
            (HMENU)(intptr_t)IDC_TAB_MAIN, g_hInst, NULL);
        SetFont(g_hTab);
        {
            TCITEMW ti = {};
            ti.mask = TCIF_TEXT;
            ti.pszText = (LPWSTR)L"Layout";
            SendMessageW(g_hTab, TCM_INSERTITEMW, 0, (LPARAM)&ti);
            ti.pszText = (LPWSTR)L"Details";
            SendMessageW(g_hTab, TCM_INSERTITEMW, 1, (LPARAM)&ti);
        }

        g_hLayout = CreateWindowExW(0, L"DisplayMenuLayout", L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100, 100, hwnd, (HMENU)IDC_LAYOUT, g_hInst, NULL);

        // The name field is borderless; the main window paints a
        // rounded frame around it (see WM_PAINT).
        g_hEditProfileName = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 100, 26, hwnd, (HMENU)(intptr_t)IDC_EDIT_PROFILE_NAME, g_hInst, NULL);
        SetFont(g_hEditProfileName);
        // Text padding inside the pill frame.
        SendMessageW(g_hEditProfileName, EM_SETMARGINS,
                     EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(Dpi(10), Dpi(6)));
        g_hBtnSave = CreateIconBtn(hwnd, L"Save", IDC_BTN_SAVE, 0, 0, 60, 26);
        g_hBtnLoad = CreateIconBtn(hwnd, L"Load", IDC_BTN_LOAD, 0, 0, 60, 26);
        g_hBtnEdit = CreateIconBtn(hwnd, L"Edit", IDC_BTN_EDIT, 0, 0, 65, 26);

        // The three action buttons are icon-only, so their names
        // are carried by tooltips instead (the window captions,
        // which stay for accessibility, are the same words).
        // TTF_SUBCLASS lets the tooltip control hook each button's
        // mouse messages itself - no relaying in the main loop.
        g_hTooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            hwnd, NULL, g_hInst, NULL);
        if (g_hTooltip) {
            HWND tipBtns[3] = { g_hBtnSave, g_hBtnLoad, g_hBtnEdit };
            const wchar_t* tipText[3] = { L"Save", L"Load", L"Edit" };
            for (int i = 0; i < 3; i++) {
                TOOLINFOW ti = {};
                ti.cbSize = sizeof(TOOLINFOW);
                ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                ti.hwnd = hwnd;
                ti.uId = (UINT_PTR)tipBtns[i];
                ti.lpszText = (LPWSTR)tipText[i];
                SendMessageW(g_hTooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
            }
        }

        g_hDetailsList = CreateDetailsList(hwnd, IDC_DETAILS_LIST, 0, 0, 100, 100);

        // Initialize present state and profile list
        RefreshPresent();
        RefreshProfileList();
        SelectPresent();
        SetIdleStatus();

        // Trigger initial layout
        RECT rc;
        GetClientRect(hwnd, &rc);
        SendMessageW(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
        return 0;
    }
    case WM_DPICHANGED: {
        DpiUpdate(wParam);
        CreateFonts();
        ReapplyFonts();
        // Remeasure the profile rows at the new DPI here, not only
        // via the WM_SIZE the suggested rect usually triggers: if
        // the size happens not to change, no WM_SIZE follows.
        UpdateCardHeights();
        if (g_hEditProfileName)
            SendMessageW(g_hEditProfileName, EM_SETMARGINS,
                         EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELPARAM(Dpi(10), Dpi(6)));
        // Resize window using suggested rect
        RECT* rc = (RECT*)lParam;
        SetWindowPos(hwnd, NULL, rc->left, rc->top,
                     rc->right - rc->left, rc->bottom - rc->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DISPLAYCHANGE: {
        RefreshPresent();
        RefreshProfileList();
        SetIdleStatus();
        break;
    }
    case WM_SETTINGCHANGE: {
        if (ThemeHandleSettingChange(lParam)) {
            ThemeApplyDarkTitleBar(hwnd);
            if (g_hDetailsList) ApplyDetailsListColors(g_hDetailsList);
            InvalidateRect(hwnd, NULL, TRUE);
            // Invalidate child windows
            EnumChildWindows(hwnd, [](HWND child, LPARAM) -> BOOL {
                InvalidateRect(child, NULL, TRUE);
                return TRUE;
            }, 0);
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        SetBkColor(hdc, colors.bg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetBgBrush();
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        if ((HWND)lParam == g_hEditProfileName) {
            // The name field sits in the toolbar's frosted
            // glass, not on control white (see FieldColor).
            SetBkColor(hdc, FieldColor());
            SetTextColor(hdc, colors.text);
            return (LRESULT)FieldBrush();
        }
        SetBkColor(hdc, colors.controlBg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetControlBgBrush();
    }
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)wParam;
        const auto& colors = ThemeGetColors();
        if ((HWND)lParam == g_hProfileList) {
            // The profile rail is one glass surface.
            SetBkColor(hdc, colors.glass);
            SetTextColor(hdc, colors.text);
            return (LRESULT)ThemeGetGlassBrush();
        }
        SetBkColor(hdc, colors.controlBg);
        SetTextColor(hdc, colors.text);
        return (LRESULT)ThemeGetControlBgBrush();
    }
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, ThemeGetBgBrush());
        return 1;
    }
    case WM_LBUTTONDOWN: {
        // The name field's surface is taller than the edit
        // window centred in it (see WM_SIZE): a click on the
        // surface's top or bottom band lands here, not on the
        // edit - hand it the focus, as a click inside the
        // field should.
        POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
        if (g_hEditProfileName && PtInRect(&g_fieldRect, pt)) {
            SetFocus(g_hEditProfileName);
            return 0;
        }
        break;
    }
    case WM_NCCALCSIZE: {
        // Borderless: the client area takes the caption's place.
        // The client rect is computed from the proposed window
        // rect directly: inset by the sizing frame on the sides
        // and bottom (and on top only when maximized, where the
        // window overhangs the screen by the frame); the top of
        // the client is the window's top edge, and the header row
        // inside it carries the title and window controls.
        int fx = GetSystemMetrics(SM_CXSIZEFRAME) +
                 GetSystemMetrics(SM_CXPADDEDBORDER);
        int fy = GetSystemMetrics(SM_CYSIZEFRAME) +
                 GetSystemMetrics(SM_CXPADDEDBORDER);
        // At creation the message arrives with wParam FALSE and a
        // plain RECT; on later resizes it carries NCCALCSIZE_PARAMS.
        // Both get the same insets.
        RECT* rc = wParam ? &((NCCALCSIZE_PARAMS*)lParam)->rgrc[0]
                          : (RECT*)lParam;
        rc->left += fx;
        rc->right -= fx;
        rc->bottom -= fy;
        if (IsZoomed(hwnd)) rc->top += fy;
        return 0;
    }
    case WM_NCHITTEST: {
        // The top frame strip resizes, the rest of the header row
        // drags the window - together they replace the caption.
        LRESULT r = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (r == HTCLIENT && !IsZoomed(hwnd)) {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            int fy = GetSystemMetrics(SM_CYSIZEFRAME) +
                     GetSystemMetrics(SM_CXPADDEDBORDER);
            if (pt.y >= 0 && pt.y < fy) return HTTOP;
            if (pt.y >= 0 && pt.y < Dpi(40)) return HTCAPTION;
        }
        return r;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = Dpi(700);
        // 480 = the default height: below it the stacked layout
        // (layout pane + controls + details list + status bar)
        // no longer fits and panes overflow past the status bar.
        mmi->ptMinTrackSize.y = Dpi(480);
        return 0;
    }
    case WM_SIZE: {
        int W = LOWORD(lParam);
        int H = HIWORD(lParam);
        if (W <= 0 || H <= 0) return 0;

        const int PAD = Dpi(14);
        const int GAP = Dpi(6);
        const int BTN_H = Dpi(34);
        const int TOOL_H = Dpi(52);

        // Composition, as in the chosen design: a header bar
        // across the top with the title and the window controls;
        // a compact floating glass card on the left holding the
        // profiles, sized to its rows; the arrangement stage on
        // the right; and a floating glass toolbar pill along the
        // bottom holding the name field and the buttons.
        // The rail takes a share of the window, not a fixed
        // slice: a fixed 208px at the default size left the
        // stage cramped. 23% of the client width, floored so
        // the cards stay readable, capped at the original 208.
        int RAIL_W = (int)(W * 0.23f);
        if (RAIL_W < Dpi(148)) RAIL_W = Dpi(148);
        if (RAIL_W > Dpi(208)) RAIL_W = Dpi(208);
        const int HEADER_H = Dpi(46);
        int contentY = HEADER_H + Dpi(12);
        int contentBottom = H - Dpi(14);
        int rightX = PAD + RAIL_W + Dpi(16);
        int rightW = W - rightX - PAD;
        if (rightW < Dpi(200)) rightW = Dpi(200);
        (void)TOOL_H;

        // === Header bar and its controls ===
        g_headerRect = { 0, 0, W, HEADER_H };
        int capW = Dpi(38), capH = Dpi(30), capGap = Dpi(4);
        int capY = (HEADER_H - capH) / 2;
        int closeX = W - PAD - capW;
        MoveWindow(g_hBtnClose, closeX, capY, capW, capH, TRUE);
        MoveWindow(g_hBtnMax, closeX - capGap - capW, capY, capW, capH, TRUE);
        MoveWindow(g_hBtnMin, closeX - 2 * (capGap + capW), capY, capW, capH, TRUE);
        MoveWindow(g_hBtnAdv, closeX - 2 * (capGap + capW) - Dpi(8) - Dpi(32),
                   (HEADER_H - Dpi(28)) / 2, Dpi(32), Dpi(28), TRUE);
        SetRoundedRegion(g_hBtnClose, capW, capH, Dpi(8));
        SetRoundedRegion(g_hBtnMax, capW, capH, Dpi(8));
        SetRoundedRegion(g_hBtnMin, capW, capH, Dpi(8));
        SetRoundedRegion(g_hBtnAdv, Dpi(32), Dpi(28), Dpi(8));
        InvalidateRect(g_hBtnMax, NULL, TRUE);  // maximize/restore glyph

        // === The profile card: a compact floating glass card, ===
        // sized to its rows (fixed-height rows; the card scrolls
        // internally only when the profiles outgrow the window).
        int railTop = contentY + Dpi(18);
        int pillH = Dpi(52);
        int pillY = contentBottom - pillH;
        // Normalise the row heights first: the card is sized
        // from g_cardItemHeight, which starts at a larger
        // creation-time value - sizing from that would leave the
        // card believing it overflows, with a scrollbar showing.
        UpdateCardHeights();
        int count = (int)SendMessageW(g_hProfileList, LB_GETCOUNT, 0, 0);
        if (count <= 0) count = 1;
        // The card fits its rows exactly. Any slack below the last
        // row would show as an extra band of surface under the
        // bottom card, breaking the padding rhythm - the rows
        // already carry their own insets, Dpi(3) top and bottom.
        int listH = count * g_cardItemHeight;
        int listMax = pillY - Dpi(14) - railTop;
        if (listH > listMax) listH = listMax;
        if (listH < Dpi(28)) listH = Dpi(28);
        MoveWindow(g_hProfileList, PAD, railTop, RAIL_W, listH, TRUE);
        SetRoundedRegion(g_hProfileList, RAIL_W, listH, Dpi(16));
        g_railRect = { PAD, railTop, PAD + RAIL_W, railTop + listH };

        // === Stage: the arrangement, above the toolbar pill. ===
        g_detailRect = {};
        ShowWindow(g_hTab, SW_HIDE);
        ShowWindow(g_hDetailsList, SW_HIDE);
        ShowWindow(g_hLayout, SW_SHOW);
        int layoutH = pillY - Dpi(12) - contentY;
        if (layoutH < Dpi(80)) layoutH = Dpi(80);
        MoveWindow(g_hLayout, rightX, contentY, rightW, layoutH, TRUE);

        // === The toolbar pill along the bottom: the name ===
        // field, then Save / Load / Edit ending at the pill's
        // right end. No status slot: the buttons' own enabled
        // states carry the state. Floating on the ground with
        // the panel's shadow and glass (WM_PAINT).
        // The pill shares the window's margin lines exactly:
        // its left edge on PAD (the rail's left line), its
        // right edge on W - PAD (the header controls' right
        // line), its bottom on contentBottom (a PAD margin
        // below it, like the margins on the other sides) -
        // no extra overhang widening it past those lines or
        // thinning the margin under it.
        int pillX = PAD;
        int pillRight = W - PAD;
        g_panelRect = { pillX, pillY, pillRight, pillY + pillH };
        int btnRowY = pillY + (pillH - BTN_H) / 2;
        int btnGap = Dpi(6);
        // Icon-only buttons: a square-ish pill for Save / Load,
        // a wider one for Edit, which also carries its chevron.
        int btnW1 = Dpi(40);
        int btnW2 = Dpi(54);
        int buttonsW = btnW1 + btnGap + btnW1 + btnGap + btnW2;
        int buttonsX = pillRight - Dpi(12) - buttonsW;
        int fieldX = pillX + Dpi(12);
        int fieldW = buttonsX - btnGap - fieldX;
        if (fieldW < Dpi(60)) fieldW = Dpi(60);
        g_fieldRect = { fieldX, btnRowY, fieldX + fieldW, btnRowY + BTN_H };
        // The edit window itself is shorter than the field
        // and centred in it. A single-line EDIT draws its
        // text at a fixed offset from the window's top (and
        // ignores EM_SETRECT), so in a full-height window
        // the text rides high in the field - measured ~7px
        // above the row's centre at 125% DPI, while the
        // buttons' labels sit on the centre. The centred
        // shorter window puts the text on the centre line
        // too. The field's surface is painted by the parent
        // (WM_PAINT) in the same FieldColor the edit paints
        // its own background with, so the seam between the
        // window and the surface around it does not show.
        {
            int editH = BTN_H - Dpi(10);
            MoveWindow(g_hEditProfileName, fieldX, btnRowY + Dpi(5),
                       fieldW, editH, TRUE);
            SetRoundedRegion(g_hEditProfileName, fieldW, editH, Dpi(8));
        }
        MoveWindow(g_hBtnSave, buttonsX, btnRowY, btnW1, BTN_H, TRUE);
        MoveWindow(g_hBtnLoad, buttonsX + btnW1 + btnGap, btnRowY, btnW1, BTN_H, TRUE);
        MoveWindow(g_hBtnEdit, buttonsX + 2 * btnW1 + 2 * btnGap, btnRowY, btnW2, BTN_H, TRUE);
        SetRoundedRegion(g_hBtnSave, btnW1, BTN_H, Dpi(10));
        SetRoundedRegion(g_hBtnLoad, btnW1, BTN_H, Dpi(10));
        SetRoundedRegion(g_hBtnEdit, btnW2, BTN_H, Dpi(10));

        UpdateCardHeights();

        if (g_hDetailsList) {
            // Reapply every column width at the current DPI (this
            // runs on WM_DPICHANGED too, via the re-layout): the
            // fixed columns were sized at creation and would
            // otherwise keep the old scaling.
            ListView_SetColumnWidth(g_hDetailsList, 0, Dpi(30));
            ListView_SetColumnWidth(g_hDetailsList, 2, Dpi(85));
            ListView_SetColumnWidth(g_hDetailsList, 3, Dpi(85));
            RECT lrc;
            GetClientRect(g_hDetailsList, &lrc);
            int nameW = (lrc.right - lrc.left) - Dpi(30) - Dpi(85) - Dpi(85) - Dpi(6);
            if (nameW < Dpi(80)) nameW = Dpi(80);
            ListView_SetColumnWidth(g_hDetailsList, 1, nameW);
        }

        return 0;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lParam;
        if (mis->CtlID == IDC_LIST_PROFILES) {
            mis->itemHeight = g_cardItemHeight;
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
        if (dis->CtlID == IDC_LIST_PROFILES) {
            DrawProfileCard(dis);
            CloseCardBatchIfLast(dis);
            return TRUE;
        }
        if (dis->CtlType == ODT_BUTTON) {
            DrawIconButton(dis);
            return TRUE;
        }
        break;
    }
    case WM_PAINT: {
        // Default painting first, then the overlays, all through
        // Direct2D: the stage gradient over the whole window, the
        // shadows under the floating glass surfaces (the rail, the
        // details bar, the toolbar - the surfaces themselves are
        // child windows or are painted here), and the name field's
        // frame (the edit itself is borderless; its outline is
        // drawn around it here, accent while it has focus). There
        // is no in-window title: a lone "Display" in the corner
        // named nothing and labelled nothing. Child windows paint
        // over all of it.
        LRESULT r = DefWindowProcW(hwnd, msg, wParam, lParam);
        HDC hdc = GetDC(hwnd);
        const auto& colors = ThemeGetColors();
        RECT crc;
        GetClientRect(hwnd, &crc);
        if (ID2D1RenderTarget* rt = D2DBegin(hdc, crc)) {
            D2DFillStage(rt, crc, 0, 0, crc.right, crc.bottom);
            // The header bar: a defined strip across the top that
            // the window controls sit on, not bare gradient. It
            // carries the window's title at its left - the full
            // product name, the way a title bar does.
            if (g_headerRect.right > g_headerRect.left) {
                D2DFillRectC(rt, g_headerRect, colors.glass, 0.62f);
                RECT edge = { g_headerRect.left, g_headerRect.bottom - 1,
                              g_headerRect.right, g_headerRect.bottom };
                D2DFillRectC(rt, edge,
                    BlendColor(colors.controlBorder, colors.glass, 0.5));
                int textH = Dpi(24);
                int textY = (g_headerRect.bottom - textH) / 2;
                IDWriteTextFormat* iconFmt = D2DTextFormat((float)Dpi(15),
                    DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
                RECT iconRc = { Dpi(14), textY, Dpi(14) + Dpi(24),
                                textY + textH };
                D2DDrawText(rt, L"\uE7F4", iconRc, iconFmt, colors.accent,
                            DWRITE_TEXT_ALIGNMENT_LEADING);
                if (iconFmt) iconFmt->Release();
                IDWriteTextFormat* titleFmt = D2DTextFormat((float)Dpi(15),
                    DWRITE_FONT_WEIGHT_NORMAL,
                    L"Segoe UI Variable Display");
                RECT titleRc = { Dpi(14) + Dpi(28), textY,
                                 g_headerRect.right - Dpi(200),
                                 textY + textH };
                D2DDrawText(rt, L"Display Toggle", titleRc, titleFmt,
                            colors.text, DWRITE_TEXT_ALIGNMENT_LEADING);
                if (titleFmt) titleFmt->Release();
            }
            if (g_railRect.right > g_railRect.left)
                D2DShadow(rt, g_railRect, (float)Dpi(16));
            if (g_detailRect.right > g_detailRect.left)
                D2DShadow(rt, g_detailRect, (float)Dpi(12));
            if (g_panelRect.right > g_panelRect.left) {
                D2DShadow(rt, g_panelRect, (float)Dpi(16));
                FillPanelGlass(rt, g_panelRect);
                D2DStrokeRounded(rt, g_panelRect, (float)Dpi(16),
                    BlendColor(colors.controlBorder, colors.glass, 0.45), 1.0f);
            }
            if (g_fieldRect.right > g_fieldRect.left &&
                g_hEditProfileName && IsWindowVisible(g_hEditProfileName)) {
                // The field's surface (the edit window centred
                // in it is shorter; see WM_SIZE) and its one
                // border, hugging the surface's rounded shape:
                // the ring sits Dpi(1) outside the Dpi(10)
                // surface at radius Dpi(11) - not a second
                // rectangle floating around a white box.
                D2DFillRounded(rt, g_fieldRect, (float)Dpi(10), FieldColor());
                RECT erc = g_fieldRect;
                InflateRect(&erc, Dpi(1), Dpi(1));
                D2DStrokeRounded(rt, erc, (float)Dpi(11),
                    g_nameEditFocused ? colors.accent
                        : BlendColor(colors.controlBorder, colors.glass, 0.45),
                    1.0f);
            }
            D2DEnd();
        }
        ReleaseDC(hwnd, hdc);
        return r;
    }
    case WM_NOTIFY: {
        NMHDR* hdr = (NMHDR*)lParam;
        if (hdr->idFrom == IDC_TAB_MAIN && hdr->code == TCN_SELCHANGE) {
            // Tab switched: re-run the child layout so the newly
            // selected pane takes the tab's display area.
            RECT rc;
            GetClientRect(hwnd, &rc);
            SendMessageW(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
            return 0;
        }
        if (hdr->idFrom == IDC_DETAILS_LIST && hdr->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lParam;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYITEMDRAW;
            }
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                // The primary display's row is drawn bold - the list
                // counterpart of the badge in the layout.
                size_t idx = (size_t)cd->nmcd.dwItemSpec;
                if (idx < g_currentDisplays.size() &&
                    g_currentDisplays[idx].x == 0 && g_currentDisplays[idx].y == 0) {
                    SelectObject(cd->nmcd.hdc, g_hFontBold);
                    return CDRF_NEWFONT;
                }
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_STARTUP_UPDATE_DONE: {
        // The background launch check finished. Only an available
        // (or required) update changes anything the user can see:
        // the badge dot on the menu button. Every other outcome is
        // already recorded in update-status.txt and stays silent.
        std::unique_ptr<AppUpdateResult> r((AppUpdateResult*)lParam);
        if (r && (r->outcome == UpdateCheckOutcome::Available ||
                  r->outcome == UpdateCheckOutcome::Required)) {
            g_updateBadge = true;
            if (g_hBtnAdv) InvalidateRect(g_hBtnAdv, NULL, FALSE);
        }
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        // --- Save button ---
        case IDC_BTN_SAVE: {
            if (g_isPresentSelected) {
                // Save new profile from present
                wchar_t buf[256] = {};
                GetWindowTextW(g_hEditProfileName, buf, 256);
                std::wstring name(buf);
                if (name.empty()) {
                    MessageBoxW(hwnd, L"Enter a profile name.", L"Error", MB_OK);
                    return 0;
                }
                if (!IsValidProfileName(name)) {
                    MessageBoxW(hwnd, L"Invalid profile name.", L"Error", MB_OK);
                    return 0;
                }
                if (ProfileExists(name)) {
                    std::wstring msg = L"Profile \"" + name + L"\" already exists. Overwrite?";
                    if (MessageBoxW(hwnd, msg.c_str(), L"Confirm", MB_YESNO) != IDYES)
                        return 0;
                    std::vector<unsigned char> data;
                    if (ReadProfileBinary(name, data)) {
                        HistorySaveSnapshot(name, HistoryAction::Overwrite, data);
                    }
                }
                int r = SaveProfile(name);
                if (r == 0) {
                    SetStatus(L"Saved: " + name);
                    RefreshProfileList();
                    SelectProfile(name);
                } else {
                    MessageBoxW(hwnd, L"Save failed.", L"Error", MB_OK);
                }
            } else {
                // Save metadata (rename only, do not touch layout data)
                wchar_t buf[256] = {};
                GetWindowTextW(g_hEditProfileName, buf, 256);
                std::wstring newName(buf);
                if (newName.empty()) return 0;
                if (newName != g_selectedProfile) {
                    if (ProfileExists(newName)) {
                        MessageBoxW(hwnd, L"A profile with that name already exists.", L"Error", MB_OK);
                        return 0;
                    }
                    int r = RenameProfile(g_selectedProfile, newName);
                    if (r == 0) {
                        SetStatus(L"Renamed: " + g_selectedProfile + L" -> " + newName);
                        g_selectedProfile = newName;
                        RefreshProfileList();
                    }
                }
            }
            return 0;
        }
        // --- Load button ---
        case IDC_BTN_LOAD: {
            if (g_isPresentSelected || g_selectedProfile.empty()) return 0;
            int r = LoadProfile(g_selectedProfile);
            if (r == 0) {
                SetStatus(L"Loaded: " + g_selectedProfile);
                RefreshPresent();
                RefreshProfileList();
            } else {
                MessageBoxW(hwnd, (L"Load failed (error " + std::to_wstring(r) + L")").c_str(),
                            L"Error", MB_OK);
            }
            return 0;
        }
        // --- Edit button (dropdown): the one edit entry. It ---
        // carries the layout editor as its first item; there is
        // no second pencil button (the stage's floating FAB,
        // which wore the same U+E70F glyph and opened the
        // editor directly, was removed - two entries with one
        // icon for two different functions).
        case IDC_BTN_EDIT: {
            if (g_isPresentSelected) return 0;
            RECT rc;
            GetWindowRect(g_hBtnEdit, &rc);
            POINT pt = { rc.left, rc.bottom };
            HMENU hPopup = CreatePopupMenu();
            std::vector<HBITMAP> bitmaps;
            AppendMenuItem(hPopup, IDM_EDIT_LAYOUT, L"Edit layout", L"\uE70F", false, bitmaps);
            AppendMenuW(hPopup, MF_SEPARATOR, 0, NULL);
            AppendMenuItem(hPopup, IDM_EDIT_OVERWRITE, L"Overwrite", L"\uE74E", false, bitmaps);
            AppendMenuItem(hPopup, IDM_EDIT_COPY, L"Copy...", L"\uE8C8", false, bitmaps);
            AppendMenuItem(hPopup, IDM_EDIT_RENAME, L"Rename...", L"\uE8EC", false, bitmaps);
            AppendMenuItem(hPopup, IDM_EDIT_DELETE, L"Delete", L"\uE74D", false, bitmaps);
            AppendMenuW(hPopup, MF_SEPARATOR, 0, NULL);
            AppendMenuItem(hPopup, IDM_EDIT_LOAD_IGNORE, L"Load (ignore name)", L"\uE8B5", false, bitmaps);
            TrackPopupMenu(hPopup, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hPopup);
            DeleteMenuBitmaps(bitmaps);
            return 0;
        }
        // --- Header gear: the former menu bar's commands ---
        case IDC_BTN_ADV: {
            ShowHeaderPopup(hwnd);
            return 0;
        }
        // --- Header window controls (the caption is gone) ---
        case IDC_BTN_MIN: {
            ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        case IDC_BTN_MAX: {
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        case IDC_BTN_CLOSE: {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        // --- Name field focus (for its painted frame) ---
        case IDC_EDIT_PROFILE_NAME: {
            if (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS) {
                g_nameEditFocused = (HIWORD(wParam) == EN_SETFOCUS);
                RECT erc = g_fieldRect;
                InflateRect(&erc, Dpi(3), Dpi(3));
                InvalidateRect(hwnd, &erc, TRUE);
            }
            return 0;
        }
        // --- Refresh button ---
        case IDC_BTN_REFRESH: {
            RefreshPresent();
            RefreshProfileList();
            if (g_isPresentSelected) {
                SelectPresent();
            }
            SetIdleStatus();
            return 0;
        }
        // --- Edit: Edit Layout ---
        case IDM_EDIT_LAYOUT: {
            if (g_isPresentSelected || g_selectedProfile.empty()) {
                MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
                return 0;
            }

            // Load saved profile data instead of current display config
            std::wstring profilePath = GetProfilePath(g_selectedProfile);
            EditorState* es = new EditorState();
            es->profileName = g_selectedProfile;

            if (!LoadSavedState(es->paths, es->modes, profilePath, &es->names)) {
                MessageBoxW(hwnd, L"Failed to load profile.", L"Error", MB_OK);
                delete es;
                return 0;
            }

            // Filter: remove phantom paths for disconnected ports, deduplicate by target
            {
                // Map: target key (adapterId + targetId) -> best path index
                std::map<TargetKey, size_t> targetMap;

                for (size_t i = 0; i < es->paths.size(); i++) {
                    auto& path = es->paths[i];
                    bool isActive = (path.flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
                    bool hasRealMonitor = !es->names[i].empty() && es->names[i] != L"Unknown";

                    // Skip phantom/unconnected targets
                    if (!isActive && !hasRealMonitor) continue;

                    TargetKey key;
                    key.adapter = ((int64_t)path.targetInfo.adapterId.HighPart << 32)
                                  | (uint32_t)path.targetInfo.adapterId.LowPart;
                    key.id = path.targetInfo.id;

                    auto it = targetMap.find(key);
                    if (it == targetMap.end()) {
                        targetMap[key] = i;
                    } else {
                        // Prefer active path over inactive
                        size_t prevIdx = it->second;
                        bool prevActive = (es->paths[prevIdx].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
                        if (isActive && !prevActive) {
                            targetMap[key] = i;
                        } else if (isActive == prevActive) {
                            // Same status: prefer path with valid source mode (has position data)
                            bool prevHasSource = es->paths[prevIdx].sourceInfo.modeInfoIdx
                                                 != DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                            bool curHasSource = path.sourceInfo.modeInfoIdx
                                                != DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                            if (curHasSource && !prevHasSource) {
                                targetMap[key] = i;
                            }
                        }
                    }
                }

                // Rebuild paths and names from deduplicated map
                std::vector<DISPLAYCONFIG_PATH_INFO> filteredPaths;
                std::vector<std::wstring> filteredNames;
                for (auto& [k, idx] : targetMap) {
                    filteredPaths.push_back(es->paths[idx]);
                    filteredNames.push_back(es->names[idx]);
                }
                es->paths = std::move(filteredPaths);
                es->names = std::move(filteredNames);
            }

            // Number the editor's monitors with the main window's
            // identifiers for the same targets, so a display keeps
            // its # across both views. Editor-only entries
            // (inactive displays the main list omits) continue the
            // numbering after the main list.
            {
                std::map<TargetKey, int> mainIndex;
                for (size_t i = 0; i < g_currentDisplays.size(); i++)
                    mainIndex[g_currentDisplays[i].key] = (int)i;
                int nextExtra = (int)g_currentDisplays.size();
                es->displayIndices.assign(es->paths.size(), -1);
                for (size_t i = 0; i < es->paths.size(); i++) {
                    TargetKey key;
                    key.adapter = ((int64_t)es->paths[i].targetInfo.adapterId.HighPart << 32)
                                  | (uint32_t)es->paths[i].targetInfo.adapterId.LowPart;
                    key.id = es->paths[i].targetInfo.id;
                    auto it = mainIndex.find(key);
                    es->displayIndices[i] = (it != mainIndex.end()) ? it->second : nextExtra++;
                }
            }

            EnableWindow(g_hMainWnd, FALSE);

            std::wstring title = L"Edit Layout - " + g_selectedProfile;
            HWND hEditor = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_Editor",
                title.c_str(),
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(600), Dpi(500),
                g_hMainWnd, NULL, g_hInst, es);
            if (!hEditor) {
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hEditor, SW_SHOW);
            return 0;
        }
        // --- Edit: Overwrite Layout (from menu) ---
        case IDM_EDIT_OVERWRITE: {
            DoOverwrite(hwnd);
            return 0;
        }
        // --- Edit: Load (ignore display name) ---
        case IDM_EDIT_LOAD_IGNORE: {
            if (g_isPresentSelected || g_selectedProfile.empty()) {
                MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
                return 0;
            }
            int r = LoadProfile(g_selectedProfile);
            if (r != 0) ReportError(L"Load failed");
            else SetStatus(L"Loaded (ignoring display name): " + g_selectedProfile);
            if (r == 0) {
                RefreshPresent();
                RefreshProfileList();
            }
            return 0;
        }
        // --- Edit: Save New ---
        case IDM_EDIT_SAVE_NEW: {
            EnableWindow(g_hMainWnd, FALSE);
            static SaveDialogParams params = { L"", false };
            params.profileName = L"";
            params.isOverwrite = false;
            HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_Save",
                L"Save New Profile",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(310), Dpi(155),
                g_hMainWnd, NULL, g_hInst, &params);
            if (!hDlg) {
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hDlg, SW_SHOW);
            return 0;
        }
        // --- Edit: Copy ---
        case IDM_EDIT_COPY: {
            if (g_selectedProfile.empty()) {
                MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
                return 0;
            }

            EnableWindow(g_hMainWnd, FALSE);
            static NameDialogParams copyParams = { L"Copy to name:", L"", L"", false };
            copyParams.sourceName = g_selectedProfile;
            copyParams.defaultValue = g_selectedProfile + L"_copy";
            copyParams.isRename = false;

            HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_NameInput",
                L"Copy Profile",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(340), Dpi(155),
                g_hMainWnd, NULL, g_hInst, &copyParams);
            if (!hDlg) {
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hDlg, SW_SHOW);
            return 0;
        }
        // --- Edit: Rename ---
        case IDM_EDIT_RENAME: {
            if (g_selectedProfile.empty()) {
                MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
                return 0;
            }

            EnableWindow(g_hMainWnd, FALSE);
            static NameDialogParams renameParams = { L"New name:", L"", L"", true };
            renameParams.sourceName = g_selectedProfile;
            renameParams.defaultValue = g_selectedProfile;
            renameParams.isRename = true;

            HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_NameInput",
                L"Rename Profile",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(340), Dpi(155),
                g_hMainWnd, NULL, g_hInst, &renameParams);
            if (!hDlg) {
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hDlg, SW_SHOW);
            return 0;
        }
        // --- Edit: Delete ---
        case IDM_EDIT_DELETE: {
            if (g_selectedProfile.empty()) {
                MessageBoxW(hwnd, L"Select a profile first.", L"Error", MB_OK);
                return 0;
            }
            std::wstring msg = L"Delete profile \"" + g_selectedProfile + L"\"?\nThis action can be undone from History.";
            if (MessageBoxW(hwnd, msg.c_str(), L"Confirm Delete", MB_YESNO) == IDYES) {
                std::vector<unsigned char> data;
                if (ReadProfileBinary(g_selectedProfile, data)) {
                    HistorySaveSnapshot(g_selectedProfile, HistoryAction::Delete, data);
                }
                int r = DeleteProfile(g_selectedProfile);
                if (r == 0) {
                    SetStatus(L"Deleted: " + g_selectedProfile);
                    RefreshProfileList();
                    SelectPresent();
                } else {
                    ReportError(L"Delete failed");
                }
            }
            return 0;
        }
        // --- Advanced: History ---
        case IDM_ADV_HISTORY: {
            EnableWindow(g_hMainWnd, FALSE);
            g_historySelIndex = -1;
            HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_History",
                L"History",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(500), Dpi(440),
                g_hMainWnd, NULL, g_hInst, NULL);
            if (!hDlg) {
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hDlg, SW_SHOW);
            return 0;
        }
        // --- Advanced: Check for updates ---
        case IDM_ADV_CHECK_UPDATE: {
            EnableWindow(g_hMainWnd, FALSE);
            auto* updateState = new UpdateDialogState();
            HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DisplayMenuClass_Update",
                L"Check for updates",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                CW_USEDEFAULT, CW_USEDEFAULT, Dpi(420), Dpi(180),
                g_hMainWnd, NULL, g_hInst, updateState);
            if (!hDlg) {
                delete updateState;
                EnableWindow(g_hMainWnd, TRUE);
                ReportError(L"Failed to open the window.");
                return 0;
            }
            ShowWindow(hDlg, SW_SHOW);
            return 0;
        }
        // --- Profile list selection ---
        case IDC_LIST_PROFILES:
            if (HIWORD(wParam) == LBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_hProfileList, LB_GETCURSEL, 0, 0);
                if (sel != LB_ERR) {
                    std::wstring* pName = (std::wstring*)SendMessageW(g_hProfileList, LB_GETITEMDATA, sel, 0);
                    if (pName) {
                        if (pName->empty()) {
                            SelectPresent();
                        } else {
                            SelectProfile(*pName);
                        }
                    }
                }
            }
            return 0;
        }
        break;
    case WM_DESTROY:
        CleanupProfileListData();
        DeleteObject(g_hFont);
        DeleteObject(g_hFontBold);
        ThemeCleanup();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Headless update entry points ---
//   display_menu.exe --update-check [--update-result <path>]
//   display_menu.exe --update-apply [--update-result <path>]
// These run the same check/apply code as the update dialog, without
// creating a window, so scripts (and the release verification) can
// drive an update non-interactively. The outcome is written to the
// result file as UTF-8 key=value lines; the default location is
// update-result.txt in the data directory. Exit codes are defined
// by UpdateExitCode in update_logic.h. With --update-apply, this
// process is normally terminated by the deployment itself, so the
// file may be left at phase=applying; success is then visible in
// the installed package version.

static std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                                NULL, 0, NULL, NULL);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                        s.data(), n, NULL, NULL);
    return s;
}

static void WriteUpdateResultFile(const std::wstring& path,
                                  const AppUpdateResult& r,
                                  const char* phase, bool applyRequested) {
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out) return;
    char hr[32];
    snprintf(hr, sizeof(hr), "0x%08lX", (unsigned long)r.hresult);
    out << "state=" << UpdateOutcomeKey(r.outcome) << "\n";
    out << "phase=" << phase << "\n";
    out << "currentVersion=" << ToUtf8(r.currentVersion) << "\n";
    out << "appInstallerUri=" << ToUtf8(r.appInstallerUri) << "\n";
    out << "applied=" << (r.applied ? "true" : "false") << "\n";
    out << "applyRequested=" << (applyRequested ? "true" : "false") << "\n";
    out << "hresult=" << hr << "\n";
    out << "message=" << ToUtf8(r.message) << "\n";
}

// The launch-time update check: a worker thread, no window, no
// prompt - it must never compete with the app starting. The result
// is written to update-status.txt in the data directory (the
// diagnostic trail when a check or an update goes wrong) and posted
// to the main window, which turns it into the menu-button badge
// when an update is waiting. Called once from WinMain after the
// main window is up.
static void StartStartupUpdateCheck(HWND hwnd) {
    std::thread([hwnd]() {
        AppUpdateResult r = CheckForAppUpdate();
        WriteUpdateResultFile(GetDataDir() + L"\\update-status.txt", r,
                              "startup", false);
        auto* heap = new AppUpdateResult(r);
        if (!PostMessageW(hwnd, WM_STARTUP_UPDATE_DONE, 0, (LPARAM)heap))
            delete heap;
    }).detach();
}

// Returns the process exit code when a headless update argument was
// given, or -1 when the GUI should start normally.
static int RunHeadlessUpdateIfRequested() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return -1;
    bool check = false, apply = false;
    std::wstring resultPath;
    for (int i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--update-check") == 0) check = true;
        else if (wcscmp(argv[i], L"--update-apply") == 0) apply = true;
        else if (wcscmp(argv[i], L"--update-result") == 0 && i + 1 < argc)
            resultPath = argv[++i];
    }
    if (!check && !apply) {
        LocalFree(argv);
        return -1;
    }
    if (resultPath.empty()) resultPath = GetDataDir() + L"update-result.txt";

    AppUpdateResult r = CheckForAppUpdate();
    WriteUpdateResultFile(resultPath, r, "check", apply);
    int code;
    if (apply && UpdateOutcomeHasUpdate(r.outcome)) {
        WriteUpdateResultFile(resultPath, r, "applying", apply);
        AppUpdateResult a = ApplyAppUpdate(false);
        WriteUpdateResultFile(resultPath, a, "final", apply);
        code = UpdateExitCode(a.outcome, true, a.applied);
    } else {
        code = UpdateExitCode(r.outcome, apply, false);
    }
    LocalFree(argv);
    return code;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInst = hInstance;

    // Headless update modes run before everything else: no window,
    // and no single-instance hand-off (a running GUI instance must
    // not swallow a scripted update check).
    int headlessCode = RunHeadlessUpdateIfRequested();
    if (headlessCode >= 0) return headlessCode;

    // Single instance: a second launch focuses the existing window
    // instead of opening a competing copy (both would write the same
    // profile/history files).
    static HANDLE hSingleInstance = CreateMutexW(
        NULL, FALSE, L"Local\\EasyDisplaySwitcher.SingleInstance");
    if (hSingleInstance && GetLastError() == ERROR_ALREADY_EXISTS) {
        // The first instance may not have created its window yet; retry
        // briefly before giving up silently.
        HWND existing = NULL;
        for (int i = 0; i < 10 && !existing; i++) {
            existing = FindWindowW(L"DisplayMenuClass", NULL);
            if (!existing) Sleep(100);
        }
        if (existing) {
            if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        return 0;
    }

    // Set working directory to project root (parent of exe's directory)
    // for bin/ and dist/ access
    {
        wchar_t exePath[MAX_PATH];
        GetModuleFileNameW(NULL, exePath, MAX_PATH);
        std::wstring dir(exePath);
        size_t pos = dir.find_last_of(L"\\/");
        if (pos != std::wstring::npos) dir = dir.substr(0, pos);
        pos = dir.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            SetCurrentDirectoryW(dir.substr(0, pos).c_str());
        }
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    // Initialize DPI from system before any window creation
    {
        HDC hdc = GetDC(NULL);
        g_dpiScale = GetDeviceCaps(hdc, LOGPIXELSY) / 96.0f;
        ReleaseDC(NULL, hdc);
    }

    // Initialize theme before window class registration
    ThemeInit();

    // Load application icon
    g_hIconApp = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP));
    g_hIconSm = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP),
                                   IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON),
                                   LR_DEFAULTCOLOR | LR_SHARED);

    // Main window class
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"DisplayMenuClass";
    wc.hIcon = g_hIconApp;
    wc.hIconSm = g_hIconSm;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wc);

    // Save dialog class
    WNDCLASSEXW wcSave = {};
    wcSave.cbSize = sizeof(wcSave);
    wcSave.lpfnWndProc = SaveDlgProc;
    wcSave.hInstance = hInstance;
    wcSave.lpszClassName = L"DisplayMenuClass_Save";
    wcSave.hIcon = g_hIconApp;
    wcSave.hIconSm = g_hIconSm;
    wcSave.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcSave.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcSave);

    // Name input dialog class
    WNDCLASSEXW wcName = {};
    wcName.cbSize = sizeof(wcName);
    wcName.lpfnWndProc = NameInputDlgProc;
    wcName.hInstance = hInstance;
    wcName.lpszClassName = L"DisplayMenuClass_NameInput";
    wcName.hIcon = g_hIconApp;
    wcName.hIconSm = g_hIconSm;
    wcName.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcName.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcName);

    // History dialog class
    WNDCLASSEXW wcHist = {};
    wcHist.cbSize = sizeof(wcHist);
    wcHist.lpfnWndProc = HistoryDlgProc;
    wcHist.hInstance = hInstance;
    wcHist.lpszClassName = L"DisplayMenuClass_History";
    wcHist.hIcon = g_hIconApp;
    wcHist.hIconSm = g_hIconSm;
    wcHist.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcHist.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcHist);

    // Update dialog class
    WNDCLASSEXW wcUpdate = {};
    wcUpdate.cbSize = sizeof(wcUpdate);
    wcUpdate.lpfnWndProc = UpdateDlgProc;
    wcUpdate.hInstance = hInstance;
    wcUpdate.lpszClassName = L"DisplayMenuClass_Update";
    wcUpdate.hIcon = g_hIconApp;
    wcUpdate.hIconSm = g_hIconSm;
    wcUpdate.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcUpdate.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcUpdate);

    // Layout visualization class
    WNDCLASSEXW wcLayout = {};
    wcLayout.cbSize = sizeof(wcLayout);
    wcLayout.lpfnWndProc = LayoutProc;
    wcLayout.hInstance = hInstance;
    wcLayout.lpszClassName = L"DisplayMenuLayout";
    wcLayout.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcLayout.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcLayout);

    // Editor window class
    WNDCLASSEXW wcEditor = {};
    wcEditor.cbSize = sizeof(wcEditor);
    wcEditor.style = CS_DBLCLKS;
    wcEditor.lpfnWndProc = EditorWndProc;
    wcEditor.hInstance = hInstance;
    wcEditor.lpszClassName = L"DisplayMenuClass_Editor";
    wcEditor.hIcon = g_hIconApp;
    wcEditor.hIconSm = g_hIconSm;
    wcEditor.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wcEditor.hbrBackground = ThemeGetBgBrush();
    RegisterClassExW(&wcEditor);

    HWND hwnd = CreateWindowExW(
        0, L"DisplayMenuClass", L"Display Toggle",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, Dpi(700), Dpi(480),
        NULL, NULL, hInstance, NULL
    );

    // Set icon for taskbar / Alt-Tab
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_hIconApp);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_hIconSm);

    // Apply the borderless frame (WM_NCCALCSIZE) from the start.
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    // Background update check for this launch (see
    // StartStartupUpdateCheck): silent, badge-only reporting.
    StartStartupUpdateCheck(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        // Keyboard navigation (Tab / Shift+Tab / arrow keys in groups,
        // Enter for the default button) for the main window and the
        // modeless dialog windows, whose controls carry WS_TABSTOP.
        HWND root = GetAncestor(msg.hwnd, GA_ROOT);
        if (root && IsDialogMessageW(root, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return (int)msg.wParam;
}
