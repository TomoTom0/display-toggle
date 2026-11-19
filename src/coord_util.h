#pragma once

#include <windows.h>
#include <vector>
#include <string>
#include <cstdint>
#include <map>

// Key for identifying a display target by adapter + target ID
struct TargetKey {
    int64_t adapter;
    UINT32 id;
    bool operator<(const TargetKey& o) const {
        return adapter < o.adapter || (adapter == o.adapter && id < o.id);
    }
};

struct MonitorPos {
    LONG x = 0, y = 0;
    LONG width = 0, height = 0;
};

struct DisplayId {
    std::wstring friendlyName;
    LONG x = 0, y = 0;
    LONG width = 0, height = 0;
};

// Coordinate transformation: display coords -> UI coords
POINT CoordDisplayToUI(double scale, int offsetX, int offsetY,
                       LONG minX, LONG minY, LONG dx, LONG dy);

// Coordinate transformation: UI coords -> display coords
POINT CoordUIToDisplay(double scale, int offsetX, int offsetY,
                       LONG minX, LONG minY, int ux, int uy);

// Normalize positions so minimum x,y becomes (0,0)
void NormalizePositions(std::vector<MonitorPos>& monitors);

// Snap edges within threshold pixels (close gaps between monitors)
void SnapGaps(std::vector<MonitorPos>& monitors, int threshold = 50);

// Ensure at least one monitor covers position (0,0) - primary display requirement
void EnsurePrimaryDisplay(std::vector<MonitorPos>& monitors);

// Shift the whole layout so monitors[index] sits at (0,0), i.e. becomes
// the primary display. Relative positions are preserved. No-op when the
// index is out of range or the monitor is already at the origin.
void MakePrimaryDisplay(std::vector<MonitorPos>& monitors, size_t index);

// Check if profile name is valid (not empty, not starting with '_')
bool IsValidProfileName(const std::wstring& name);

// Check if a path string contains directory separators
bool HasPathSeparator(const std::wstring& path);

// Count how many profile displays are available in current displays
// A display is counted if: names match, and (resolution matches or current resolution is unknown)
int CountAvailableDisplays(const std::vector<DisplayId>& profileDisplays,
                           const std::vector<DisplayId>& currentDisplays);

// Check if a profile can be loaded (all its displays are available)
bool IsProfileLoadable(const std::vector<DisplayId>& profileDisplays,
                       const std::vector<DisplayId>& currentDisplays);

// Profile file format v2 header. Files written before versioning have no
// header and start directly with the path count; the magic can never be a
// valid legacy path count, so the two are unambiguous.
inline bool HasProfileFileHeader(const char* first4) {
    return first4[0] == 'E' && first4[1] == 'D' && first4[2] == 'S' && first4[3] == 'P';
}
constexpr unsigned int kProfileFormatVersion = 2;
