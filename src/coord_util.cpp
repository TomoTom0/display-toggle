#include "coord_util.h"
#include <cmath>
#include <cstdlib>
#include <cwctype>

POINT CoordDisplayToUI(double scale, int offsetX, int offsetY,
                       LONG minX, LONG minY, LONG dx, LONG dy) {
    POINT p;
    p.x = offsetX + (LONG)((dx - minX) * scale);
    p.y = offsetY + (LONG)((dy - minY) * scale);
    return p;
}

POINT CoordUIToDisplay(double scale, int offsetX, int offsetY,
                       LONG minX, LONG minY, int ux, int uy) {
    POINT p;
    if (scale == 0.0 || !std::isfinite(scale)) {
        p.x = minX;
        p.y = minY;
        return p;
    }
    p.x = (LONG)((ux - offsetX) / scale) + minX;
    p.y = (LONG)((uy - offsetY) / scale) + minY;
    return p;
}

void NormalizePositions(std::vector<MonitorPos>& monitors) {
    if (monitors.empty()) return;

    LONG minX = 0, minY = 0;
    bool hasMin = false;
    for (auto& m : monitors) {
        if (m.width == 0) continue;
        if (!hasMin) { minX = m.x; minY = m.y; hasMin = true; }
        else { if (m.x < minX) minX = m.x; if (m.y < minY) minY = m.y; }
    }
    for (auto& m : monitors) {
        m.x -= minX;
        m.y -= minY;
    }
}

void SnapGaps(std::vector<MonitorPos>& monitors, int threshold) {
    for (int pass = 0; pass < 3; pass++) {
        for (size_t i = 0; i < monitors.size(); i++) {
            if (monitors[i].width == 0) continue;
            for (size_t j = 0; j < monitors.size(); j++) {
                if (i == j || monitors[j].width == 0) continue;
                // Overlap on the other axis is required, otherwise monitors
                // in a different row/column would be dragged into alignment.
                bool overlapX = monitors[i].x < monitors[j].x + monitors[j].width &&
                                monitors[j].x < monitors[i].x + monitors[i].width;
                bool overlapY = monitors[i].y < monitors[j].y + monitors[j].height &&
                                monitors[j].y < monitors[i].y + monitors[i].height;
                // Snap i's top to j's bottom
                if (overlapX && std::abs((long long)monitors[i].y - ((long long)monitors[j].y + monitors[j].height)) <= threshold) {
                    monitors[i].y = monitors[j].y + monitors[j].height;
                }
                // Snap i's bottom to j's top
                if (overlapX && std::abs(((long long)monitors[i].y + monitors[i].height) - monitors[j].y) <= threshold) {
                    monitors[i].y = monitors[j].y - monitors[i].height;
                }
                // Snap i's left to j's right
                if (overlapY && std::abs((long long)monitors[i].x - ((long long)monitors[j].x + monitors[j].width)) <= threshold) {
                    monitors[i].x = monitors[j].x + monitors[j].width;
                }
                // Snap i's right to j's left
                if (overlapY && std::abs(((long long)monitors[i].x + monitors[i].width) - monitors[j].x) <= threshold) {
                    monitors[i].x = monitors[j].x - monitors[i].width;
                }
            }
        }
    }
}

void MakePrimaryDisplay(std::vector<MonitorPos>& monitors, size_t index) {
    if (index >= monitors.size()) return;
    LONG dx = monitors[index].x;
    LONG dy = monitors[index].y;
    if (dx == 0 && dy == 0) return;
    for (auto& m : monitors) {
        m.x -= dx;
        m.y -= dy;
    }
}

void EnsurePrimaryDisplay(std::vector<MonitorPos>& monitors) {
    bool hasPrimary = false;
    for (auto& m : monitors) {
        if (m.width > 0 && m.x == 0 && m.y == 0) {
            hasPrimary = true;
            break;
        }
    }
    if (!hasPrimary) {
        for (auto& m : monitors) {
            if (m.width > 0 && m.y == 0) {
                LONG shift = m.x;
                if (shift > 0) {
                    for (auto& s : monitors) {
                        s.x -= shift;
                    }
                }
                break;
            }
        }
    }
}

bool IsValidProfileName(const std::wstring& name) {
    if (name.empty()) return false;
    if (name[0] == L'_') return false;
    if (name.size() > 100) return false;
    if (name == L"." || name == L"..") return false;
    // Trailing dot/space are stripped by Win32 and would collide with the
    // name without them.
    if (name.back() == L'.' || name.back() == L' ') return false;
    for (wchar_t c : name) {
        if (c < 0x20) return false;
        switch (c) {
        case L'\\': case L'/': case L':': case L'*': case L'?':
        case L'"': case L'<': case L'>': case L'|':
            return false;
        default:
            break;
        }
    }
    // Windows reserved device names (optionally followed by an extension)
    std::wstring base = name.substr(0, name.find(L'.'));
    for (auto& c : base) c = (wchar_t)towupper(c);
    static const wchar_t* reserved[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9",
    };
    for (auto* r : reserved) {
        if (base == r) return false;
    }
    return true;
}

bool HasPathSeparator(const std::wstring& path) {
    return path.find(L'\\') != std::wstring::npos ||
           path.find(L'/') != std::wstring::npos;
}

int CountAvailableDisplays(const std::vector<DisplayId>& profileDisplays,
                           const std::vector<DisplayId>& currentDisplays) {
    int count = 0;
    std::vector<bool> used(currentDisplays.size(), false);
    for (auto& pd : profileDisplays) {
        for (size_t k = 0; k < currentDisplays.size(); k++) {
            if (used[k]) continue;
            auto& cd = currentDisplays[k];
            if (cd.friendlyName != pd.friendlyName) continue;
            if (cd.width > 0 && cd.height > 0 &&
                (cd.width != pd.width || cd.height != pd.height)) continue;
            used[k] = true;
            count++;
            break;
        }
    }
    return count;
}

bool IsProfileLoadable(const std::vector<DisplayId>& profileDisplays,
                       const std::vector<DisplayId>& currentDisplays) {
    if (profileDisplays.empty()) return false;
    return CountAvailableDisplays(profileDisplays, currentDisplays)
           == (int)profileDisplays.size();
}
