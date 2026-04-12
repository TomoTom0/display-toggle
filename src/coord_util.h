#pragma once

#include <windows.h>
#include <vector>
#include <string>

struct MonitorPos {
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

// Check if profile name is valid (not empty, not starting with '_')
bool IsValidProfileName(const std::wstring& name);

// Check if a path string contains directory separators
bool HasPathSeparator(const std::wstring& path);
