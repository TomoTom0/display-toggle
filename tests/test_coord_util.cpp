#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <string>
#include "../src/coord_util.h"

static int g_testsPassed = 0;
static int g_testsFailed = 0;

#define ASSERT_EQ(a, b) do { \
    auto _a = (a); auto _b = (b); \
    if (_a != _b) { \
        printf("  FAIL: %s == %s\n  at line %d: %lld != %lld\n", #a, #b, __LINE__, (long long)_a, (long long)_b); \
        g_testsFailed++; return; \
    } \
} while(0)

#define TEST(name) static void test_##name()
#define RUN_TEST(name) do { \
    printf("  " #name "... "); \
    int before = g_testsFailed; \
    test_##name(); \
    if (g_testsFailed == before) { printf("OK\n"); g_testsPassed++; } \
} while(0)

// --- CoordDisplayToUI ---

TEST(display_to_ui_identity) {
    // scale=1, offset=0, min=0 -> identity
    POINT p = CoordDisplayToUI(1.0, 0, 0, 0, 0, 100, 200);
    ASSERT_EQ(p.x, 100);
    ASSERT_EQ(p.y, 200);
}

TEST(display_to_ui_with_offset) {
    POINT p = CoordDisplayToUI(1.0, 50, 30, 0, 0, 100, 200);
    ASSERT_EQ(p.x, 150);
    ASSERT_EQ(p.y, 230);
}

TEST(display_to_ui_with_scale) {
    POINT p = CoordDisplayToUI(0.5, 0, 0, 0, 0, 1000, 2000);
    ASSERT_EQ(p.x, 500);
    ASSERT_EQ(p.y, 1000);
}

TEST(display_to_ui_with_min) {
    // If display coords start at (3840, 0), min=(3840,0) maps to UI (0,0)
    POINT p = CoordDisplayToUI(1.0, 0, 0, 3840, 0, 3840, 0);
    ASSERT_EQ(p.x, 0);
    ASSERT_EQ(p.y, 0);
    POINT p2 = CoordDisplayToUI(1.0, 0, 0, 3840, 0, 7680, 0);
    ASSERT_EQ(p2.x, 3840);
}

TEST(display_to_ui_combined) {
    // scale=0.5, offset=20, min=(-100, -50)
    POINT p = CoordDisplayToUI(0.5, 20, 20, -100, -50, 100, 100);
    // x = 20 + (100 - (-100)) * 0.5 = 20 + 100 = 120
    // y = 20 + (100 - (-50)) * 0.5 = 20 + 75 = 95
    ASSERT_EQ(p.x, 120);
    ASSERT_EQ(p.y, 95);
}

// --- CoordUIToDisplay ---

TEST(ui_to_display_identity) {
    POINT p = CoordUIToDisplay(1.0, 0, 0, 0, 0, 100, 200);
    ASSERT_EQ(p.x, 100);
    ASSERT_EQ(p.y, 200);
}

TEST(ui_to_display_with_offset) {
    POINT p = CoordUIToDisplay(1.0, 50, 30, 0, 0, 150, 230);
    ASSERT_EQ(p.x, 100);
    ASSERT_EQ(p.y, 200);
}

TEST(ui_to_display_with_scale) {
    POINT p = CoordUIToDisplay(0.5, 0, 0, 0, 0, 500, 1000);
    ASSERT_EQ(p.x, 1000);
    ASSERT_EQ(p.y, 2000);
}

TEST(roundtrip_coord_transform) {
    // Use values that round-trip exactly through integer truncation
    double scale = 0.5;
    int offX = 42, offY = 17;
    LONG minX = -500, minY = -200;

    LONG origDx = 1000, origDy = 2000;
    POINT ui = CoordDisplayToUI(scale, offX, offY, minX, minY, origDx, origDy);
    POINT disp = CoordUIToDisplay(scale, offX, offY, minX, minY, ui.x, ui.y);
    ASSERT_EQ(disp.x, origDx);
    ASSERT_EQ(disp.y, origDy);
}

// --- NormalizePositions ---

TEST(normalize_single_monitor) {
    std::vector<MonitorPos> monitors = {{100, 200, 1920, 1080}};
    NormalizePositions(monitors);
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[0].y, 0);
}

TEST(normalize_two_monitors) {
    std::vector<MonitorPos> monitors = {
        {3840, 0, 1920, 1080},
        {0, 0, 3840, 2160}
    };
    NormalizePositions(monitors);
    // min is (0,0) already
    ASSERT_EQ(monitors[0].x, 3840);
    ASSERT_EQ(monitors[0].y, 0);
    ASSERT_EQ(monitors[1].x, 0);
    ASSERT_EQ(monitors[1].y, 0);
}

TEST(normalize_negative_coords) {
    std::vector<MonitorPos> monitors = {
        {-100, -50, 1920, 1080},
        {1920, -50, 1920, 1080}
    };
    NormalizePositions(monitors);
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[0].y, 0);
    ASSERT_EQ(monitors[1].x, 2020);
    ASSERT_EQ(monitors[1].y, 0);
}

TEST(normalize_empty) {
    std::vector<MonitorPos> monitors;
    NormalizePositions(monitors);  // should not crash
    ASSERT_EQ((int)monitors.size(), 0);
}

TEST(normalize_skip_zero_width) {
    std::vector<MonitorPos> monitors = {
        {500, 300, 1920, 1080},
        {0, 0, 0, 0}  // inactive, should be skipped
    };
    NormalizePositions(monitors);
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[0].y, 0);
}

// --- SnapGaps ---

TEST(snap_close_vertical_gap) {
    // SnapGaps is bidirectional - it moves whichever monitor edge is within threshold.
    // After SnapGaps + NormalizePositions, the gap should be closed.
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {0, 1110, 1920, 1080}  // 30px gap below first
    };
    SnapGaps(monitors, 50);
    // m0.y gets moved to 30 (snapped to m1's top), m1 stays at 1110
    ASSERT_EQ(monitors[0].y, 30);
    ASSERT_EQ(monitors[1].y, 1110);
    // Re-normalize closes the gap
    NormalizePositions(monitors);
    ASSERT_EQ(monitors[0].y, 0);
    ASSERT_EQ(monitors[1].y, 1080);
}

TEST(snap_close_horizontal_gap) {
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {1940, 0, 1920, 1080}  // 20px gap to the right
    };
    SnapGaps(monitors, 50);
    // m0.x gets moved to 20 (snapped to m1's left)
    ASSERT_EQ(monitors[0].x, 20);
    ASSERT_EQ(monitors[1].x, 1940);
    // Re-normalize closes the gap
    NormalizePositions(monitors);
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[1].x, 1920);
}

TEST(snap_no_snap_large_gap) {
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {2000, 0, 1920, 1080}  // 80px gap, above threshold
    };
    SnapGaps(monitors, 50);
    ASSERT_EQ(monitors[1].x, 2000);  // unchanged
}

TEST(snap_overlapping_edges) {
    // Monitors overlap, no gap - should not change
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {1000, 0, 1920, 1080}
    };
    SnapGaps(monitors, 50);
    ASSERT_EQ(monitors[1].x, 1000);  // unchanged
}

// --- EnsurePrimaryDisplay ---

TEST(ensure_primary_already_exists) {
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {1920, 0, 1920, 1080}
    };
    EnsurePrimaryDisplay(monitors);
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[1].x, 1920);  // unchanged
}

TEST(ensure_primary_shift_needed) {
    // No monitor at (0,0) - both start at x>0
    std::vector<MonitorPos> monitors = {
        {3840, 0, 1920, 1080},
        {100, 1080, 1920, 1080}
    };
    EnsurePrimaryDisplay(monitors);
    // First monitor with y=0 should have x shifted to 0
    ASSERT_EQ(monitors[0].x, 0);
    // Second monitor should shift by same amount, preserving relative position
    // (negative coords are allowed for non-primary monitors in Windows)
    ASSERT_EQ(monitors[1].x, 100 - 3840);
}

TEST(ensure_primary_with_negative_x) {
    // After normalization, shouldn't have negative, but test the clamp
    std::vector<MonitorPos> monitors = {
        {500, 500, 1920, 1080}
    };
    EnsurePrimaryDisplay(monitors);
    // No monitor with y=0, so no shift happens
    ASSERT_EQ(monitors[0].x, 500);
}

// --- IsValidProfileName ---

TEST(valid_name_normal) {
    ASSERT_EQ(IsValidProfileName(L"2mon"), true);
    ASSERT_EQ(IsValidProfileName(L"my_profile"), true);
    ASSERT_EQ(IsValidProfileName(L"abc"), true);
}

TEST(valid_name_underscore_prefix) {
    ASSERT_EQ(IsValidProfileName(L"_history"), false);
    ASSERT_EQ(IsValidProfileName(L"_"), false);
}

TEST(valid_name_empty) {
    ASSERT_EQ(IsValidProfileName(L""), false);
}

// --- HasPathSeparator ---

TEST(has_path_separator_backslash) {
    ASSERT_EQ(HasPathSeparator(L"C:\\Users\\test"), true);
}

TEST(has_path_separator_slash) {
    ASSERT_EQ(HasPathSeparator(L"path/to/file"), true);
}

TEST(has_path_separator_none) {
    ASSERT_EQ(HasPathSeparator(L"simple_name"), false);
}

TEST(has_path_separator_empty) {
    ASSERT_EQ(HasPathSeparator(L""), false);
}

// --- Integration: full normalization pipeline ---

TEST(full_pipeline_gap_snap_normalize) {
    // Two monitors with 14px gap, offset by (-100, -14)
    std::vector<MonitorPos> monitors = {
        {-100, -14, 1920, 1080},
        {1820, -14, 1920, 1080}
    };
    NormalizePositions(monitors);
    // After normalize: min is (1820-100=1720 from m0), actually...
    // min_x = min(-100, 1820) = -100, min_y = -14
    // m0: (0, 0), m1: (1920, 0)
    ASSERT_EQ(monitors[0].x, 0);
    ASSERT_EQ(monitors[0].y, 0);
    ASSERT_EQ(monitors[1].x, 1920);
    ASSERT_EQ(monitors[1].y, 0);

    // No gap to snap (1920 is exactly right edge of first 1920-wide monitor)
    SnapGaps(monitors, 50);
    ASSERT_EQ(monitors[1].x, 1920);  // unchanged, already aligned

    EnsurePrimaryDisplay(monitors);
    ASSERT_EQ(monitors[0].x, 0);  // already primary
}

TEST(full_pipeline_with_gap) {
    // Two monitors with 30px gap - full pipeline (snap + re-normalize)
    std::vector<MonitorPos> monitors = {
        {0, 0, 1920, 1080},
        {1950, 0, 1920, 1080}  // 30px gap
    };
    NormalizePositions(monitors);
    SnapGaps(monitors, 50);
    NormalizePositions(monitors);  // re-normalize after snap (as in LoadProfile)
    ASSERT_EQ(monitors[1].x, 1920);  // gap closed
}

int main() {
    printf("Running coord_util tests...\n\n");

    printf("[CoordDisplayToUI]\n");
    RUN_TEST(display_to_ui_identity);
    RUN_TEST(display_to_ui_with_offset);
    RUN_TEST(display_to_ui_with_scale);
    RUN_TEST(display_to_ui_with_min);
    RUN_TEST(display_to_ui_combined);

    printf("\n[CoordUIToDisplay]\n");
    RUN_TEST(ui_to_display_identity);
    RUN_TEST(ui_to_display_with_offset);
    RUN_TEST(ui_to_display_with_scale);
    RUN_TEST(roundtrip_coord_transform);

    printf("\n[NormalizePositions]\n");
    RUN_TEST(normalize_single_monitor);
    RUN_TEST(normalize_two_monitors);
    RUN_TEST(normalize_negative_coords);
    RUN_TEST(normalize_empty);
    RUN_TEST(normalize_skip_zero_width);

    printf("\n[SnapGaps]\n");
    RUN_TEST(snap_close_vertical_gap);
    RUN_TEST(snap_close_horizontal_gap);
    RUN_TEST(snap_no_snap_large_gap);
    RUN_TEST(snap_overlapping_edges);

    printf("\n[EnsurePrimaryDisplay]\n");
    RUN_TEST(ensure_primary_already_exists);
    RUN_TEST(ensure_primary_shift_needed);
    RUN_TEST(ensure_primary_with_negative_x);

    printf("\n[IsValidProfileName]\n");
    RUN_TEST(valid_name_normal);
    RUN_TEST(valid_name_underscore_prefix);
    RUN_TEST(valid_name_empty);

    printf("\n[HasPathSeparator]\n");
    RUN_TEST(has_path_separator_backslash);
    RUN_TEST(has_path_separator_slash);
    RUN_TEST(has_path_separator_none);
    RUN_TEST(has_path_separator_empty);

    printf("\n[Integration]\n");
    RUN_TEST(full_pipeline_gap_snap_normalize);
    RUN_TEST(full_pipeline_with_gap);

    printf("\n========================\n");
    printf("Passed: %d  Failed: %d\n", g_testsPassed, g_testsFailed);
    printf("========================\n");

    return g_testsFailed > 0 ? 1 : 0;
}
