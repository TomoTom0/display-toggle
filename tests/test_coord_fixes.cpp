// Regression tests for the 2026-11 audit fixes in coord_util.
// Builds on Windows (part of mise run test) and on Linux via
// tests/linux/run_tests.sh (shim windows.h).
#include <windows.h>
#include <cstdio>
#include <vector>
#include <string>
#include "test_framework.h"
#include "../src/coord_util.h"

// --- IsValidProfileName: traversal / reserved / collision names ---

TEST(valid_name_rejects_separators) {
    ASSERT_FALSE(IsValidProfileName(L"..\\..\\evil"));
    ASSERT_FALSE(IsValidProfileName(L"a/b"));
    ASSERT_FALSE(IsValidProfileName(L"a\\b"));
    ASSERT_FALSE(IsValidProfileName(L"C:\\temp\\x"));
}

TEST(valid_name_rejects_reserved_and_punct) {
    ASSERT_FALSE(IsValidProfileName(L"CON"));
    ASSERT_FALSE(IsValidProfileName(L"con.txt"));
    ASSERT_FALSE(IsValidProfileName(L"NUL"));
    ASSERT_FALSE(IsValidProfileName(L"COM1"));
    ASSERT_FALSE(IsValidProfileName(L"a:b"));
    ASSERT_FALSE(IsValidProfileName(L"a?b"));
    ASSERT_FALSE(IsValidProfileName(L"a|b"));
}

TEST(valid_name_rejects_trailing_dot_space_and_long) {
    ASSERT_FALSE(IsValidProfileName(L"foo."));
    ASSERT_FALSE(IsValidProfileName(L"foo "));
    ASSERT_FALSE(IsValidProfileName(L"."));
    ASSERT_FALSE(IsValidProfileName(L".."));
    ASSERT_FALSE(IsValidProfileName(std::wstring(101, L'a')));
    ASSERT_TRUE(IsValidProfileName(L"my setup 2"));
    ASSERT_TRUE(IsValidProfileName(L"desk-1920"));
}

// --- CountAvailableDisplays: one physical monitor must not count twice ---

TEST(count_duplicate_names_need_two_monitors) {
    std::vector<DisplayId> profile = {
        {L"LG", 0, 0, 1920, 1080},
        {L"LG", 0, 0, 1920, 1080},
    };
    std::vector<DisplayId> one = {{L"LG", 0, 0, 1920, 1080}};
    ASSERT_EQ(CountAvailableDisplays(profile, one), 1);
    ASSERT_FALSE(IsProfileLoadable(profile, one));
    std::vector<DisplayId> two = {
        {L"LG", 0, 0, 1920, 1080},
        {L"LG", 1920, 0, 1920, 1080},
    };
    ASSERT_EQ(CountAvailableDisplays(profile, two), 2);
    ASSERT_TRUE(IsProfileLoadable(profile, two));
}

// --- SnapGaps: a monitor in a different row must not be dragged sideways ---

TEST(snap_ignores_other_row) {
    // B is 30px right of A's right edge would be, but in a different row
    // (no vertical overlap): B.x must stay.
    std::vector<MonitorPos> m = {
        {0, 0, 1920, 1080},
        {1950, 2000, 1920, 1080},
    };
    SnapGaps(m);
    ASSERT_EQ(m[1].x, 1950);
    ASSERT_EQ(m[1].y, 2000);
}

TEST(snap_still_snaps_adjacent) {
    std::vector<MonitorPos> m = {
        {0, 0, 1920, 1080},
        {1950, 0, 1920, 1080},
    };
    SnapGaps(m);
    // The pair ends up adjacent (which of the two moved is not specified).
    ASSERT_EQ(m[1].x - (m[0].x + m[0].width), 0);
}

// --- CoordUIToDisplay: zero scale must not be UB ---

TEST(ui_to_display_zero_scale) {
    POINT p = CoordUIToDisplay(0.0, 10, 10, -1920, 0, 100, 100);
    ASSERT_EQ(p.x, -1920);
    ASSERT_EQ(p.y, 0);
}

TEST(profile_header_recognised) {
    ASSERT_TRUE(HasProfileFileHeader("EDSP"));
    // A legacy file starts with a small pathCount: its first bytes can
    // never be the magic.
    size_t legacyCount = 3;
    ASSERT_FALSE(HasProfileFileHeader(reinterpret_cast<const char*>(&legacyCount)));
    ASSERT_TRUE(kProfileFormatVersion == 2);
}

TEST(make_primary_shifts_layout) {
    std::vector<MonitorPos> m = { {0, 0, 1920, 1080}, {1920, 0, 1920, 1080}, {-1920, 100, 1920, 1080} };
    MakePrimaryDisplay(m, 2);
    ASSERT_EQ(m[2].x, 0); ASSERT_EQ(m[2].y, 0);
    ASSERT_EQ(m[0].x, 1920); ASSERT_EQ(m[0].y, -100);
    ASSERT_EQ(m[1].x, 3840); ASSERT_EQ(m[1].y, -100);
}

TEST(make_primary_noop_cases) {
    std::vector<MonitorPos> m = { {0, 0, 1920, 1080}, {1920, 0, 1920, 1080} };
    MakePrimaryDisplay(m, 0);
    ASSERT_EQ(m[1].x, 1920);
    MakePrimaryDisplay(m, 5);
    ASSERT_EQ(m[1].x, 1920);
}

int main() {
    printf("\n[IsValidProfileName - audit]\n");
    RUN_TEST(valid_name_rejects_separators);
    RUN_TEST(valid_name_rejects_reserved_and_punct);
    RUN_TEST(valid_name_rejects_trailing_dot_space_and_long);

    printf("\n[CountAvailableDisplays - audit]\n");
    RUN_TEST(count_duplicate_names_need_two_monitors);

    printf("\n[SnapGaps - audit]\n");
    RUN_TEST(snap_ignores_other_row);
    RUN_TEST(snap_still_snaps_adjacent);

    printf("\n[CoordUIToDisplay - audit]\n");
    RUN_TEST(ui_to_display_zero_scale);

    printf("\n[Profile format - audit]\n");
    RUN_TEST(profile_header_recognised);

    printf("\n[MakePrimaryDisplay - feature]\n");
    RUN_TEST(make_primary_shifts_layout);
    RUN_TEST(make_primary_noop_cases);

    TEST_SUMMARY();
    return g_testsFailed > 0 ? 1 : 0;
}
