#include "coord_util.h"
#include <cmath>
#include <cstdlib>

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
                // Snap i's top to j's bottom
                if (std::abs(monitors[i].y - (monitors[j].y + monitors[j].height)) <= threshold) {
                    monitors[i].y = monitors[j].y + monitors[j].height;
                }
                // Snap i's bottom to j's top
                if (std::abs((monitors[i].y + monitors[i].height) - monitors[j].y) <= threshold) {
                    monitors[i].y = monitors[j].y - monitors[i].height;
                }
                // Snap i's left to j's right
                if (std::abs(monitors[i].x - (monitors[j].x + monitors[j].width)) <= threshold) {
                    monitors[i].x = monitors[j].x + monitors[j].width;
                }
                // Snap i's right to j's left
                if (std::abs((monitors[i].x + monitors[i].width) - monitors[j].x) <= threshold) {
                    monitors[i].x = monitors[j].x - monitors[i].width;
                }
            }
        }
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
    return true;
}

bool HasPathSeparator(const std::wstring& path) {
    return path.find(L'\\') != std::wstring::npos ||
           path.find(L'/') != std::wstring::npos;
}

int CountAvailableDisplays(const std::vector<DisplayId>& profileDisplays,
                           const std::vector<DisplayId>& currentDisplays) {
    int count = 0;
    for (auto& pd : profileDisplays) {
        for (auto& cd : currentDisplays) {
            if (cd.friendlyName != pd.friendlyName) continue;
            if (cd.width > 0 && cd.height > 0 &&
                (cd.width != pd.width || cd.height != pd.height)) continue;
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
