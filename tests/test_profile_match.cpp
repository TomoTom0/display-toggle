#include <windows.h>
#include <cstdio>
#include <cstdlib>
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

static DisplayId MakeDisplay(const wchar_t* name, LONG w, LONG h, LONG x = 0, LONG y = 0) {
    DisplayId d;
    d.friendlyName = name;
    d.width = w;
    d.height = h;
    d.x = x;
    d.y = y;
    return d;
}

// --- CountAvailableDisplays ---

TEST(count_exact_match) {
    auto profile = {MakeDisplay(L"KG282K", 3840, 2160)};
    auto current = {MakeDisplay(L"KG282K", 3840, 2160)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 1);
}

TEST(count_name_mismatch) {
    auto profile = {MakeDisplay(L"Unknown", 3840, 2160)};
    auto current = {MakeDisplay(L"KG282K", 3840, 2160)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 0);
}

TEST(count_resolution_mismatch) {
    auto profile = {MakeDisplay(L"VG270 S", 1920, 1080)};
    auto current = {MakeDisplay(L"VG270 S", 3840, 2160)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 0);
}

TEST(count_inactive_resolution_unknown) {
    // Inactive display has res=0x0: should be counted (skip resolution check)
    auto profile = {MakeDisplay(L"VG270 S", 1920, 1080)};
    auto current = {MakeDisplay(L"VG270 S", 0, 0)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 1);
}

TEST(count_mixed_active_inactive) {
    // 3-display profile, current has 2 active + 1 inactive (res=0)
    auto profile = {
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160),
        MakeDisplay(L"VG270 S", 1920, 1080),
        MakeDisplay(L"KG282K", 3840, 2160)
    };
    auto current = {
        MakeDisplay(L"KG282K", 3840, 2160),
        MakeDisplay(L"VG270 S", 0, 0),
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160)
    };
    ASSERT_EQ(CountAvailableDisplays(profile, current), 3);
}

TEST(count_partial_match) {
    // 3-display profile, but one display is disconnected
    auto profile = {
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160),
        MakeDisplay(L"VG270 S", 1920, 1080),
        MakeDisplay(L"KG282K", 3840, 2160)
    };
    auto current = {
        MakeDisplay(L"KG282K", 3840, 2160),
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160)
    };
    ASSERT_EQ(CountAvailableDisplays(profile, current), 2);
}

TEST(count_empty_profile) {
    std::vector<DisplayId> profile;
    auto current = {MakeDisplay(L"KG282K", 3840, 2160)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 0);
}

TEST(count_empty_current) {
    auto profile = {MakeDisplay(L"KG282K", 3840, 2160)};
    std::vector<DisplayId> current;
    ASSERT_EQ(CountAvailableDisplays(profile, current), 0);
}

TEST(count_both_unknown_resolution) {
    // Both have res=0: names match, should be counted
    auto profile = {MakeDisplay(L"Monitor", 0, 0)};
    auto current = {MakeDisplay(L"Monitor", 0, 0)};
    ASSERT_EQ(CountAvailableDisplays(profile, current), 1);
}

// --- IsProfileLoadable ---

TEST(loadable_exact_match) {
    auto profile = {MakeDisplay(L"A", 1920, 1080), MakeDisplay(L"B", 3840, 2160)};
    auto current = {MakeDisplay(L"A", 1920, 1080), MakeDisplay(L"B", 3840, 2160)};
    ASSERT_EQ(IsProfileLoadable(profile, current), true);
}

TEST(loadable_inactive_display) {
    auto profile = {MakeDisplay(L"A", 1920, 1080), MakeDisplay(L"B", 3840, 2160)};
    auto current = {MakeDisplay(L"A", 0, 0), MakeDisplay(L"B", 3840, 2160)};
    ASSERT_EQ(IsProfileLoadable(profile, current), true);
}

TEST(loadable_missing_display) {
    auto profile = {MakeDisplay(L"A", 1920, 1080), MakeDisplay(L"B", 3840, 2160)};
    auto current = {MakeDisplay(L"A", 1920, 1080)};
    ASSERT_EQ(IsProfileLoadable(profile, current), false);
}

TEST(loadable_empty_profile) {
    std::vector<DisplayId> profile;
    auto current = {MakeDisplay(L"A", 1920, 1080)};
    ASSERT_EQ(IsProfileLoadable(profile, current), false);
}

TEST(loadable_three_displays_one_inactive) {
    // The real-world case: 3-display profile, VG270 S inactive with unknown res
    auto profile = {
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160),
        MakeDisplay(L"VG270 S", 1920, 1080),
        MakeDisplay(L"KG282K", 3840, 2160)
    };
    auto current = {
        MakeDisplay(L"KG282K", 3840, 2160, -3840, 7),
        MakeDisplay(L"VG270 S", 0, 0),
        MakeDisplay(L"LG ULTRAFINE", 3840, 2160, 0, 0)
    };
    ASSERT_EQ(IsProfileLoadable(profile, current), true);
}

TEST(loadable_wrong_resolution_active) {
    auto profile = {MakeDisplay(L"A", 1920, 1080)};
    auto current = {MakeDisplay(L"A", 3840, 2160)};
    ASSERT_EQ(IsProfileLoadable(profile, current), false);
}

int main() {
    printf("Running profile_match tests...\n\n");

    printf("[CountAvailableDisplays]\n");
    RUN_TEST(count_exact_match);
    RUN_TEST(count_name_mismatch);
    RUN_TEST(count_resolution_mismatch);
    RUN_TEST(count_inactive_resolution_unknown);
    RUN_TEST(count_mixed_active_inactive);
    RUN_TEST(count_partial_match);
    RUN_TEST(count_empty_profile);
    RUN_TEST(count_empty_current);
    RUN_TEST(count_both_unknown_resolution);

    printf("\n[IsProfileLoadable]\n");
    RUN_TEST(loadable_exact_match);
    RUN_TEST(loadable_inactive_display);
    RUN_TEST(loadable_missing_display);
    RUN_TEST(loadable_empty_profile);
    RUN_TEST(loadable_three_displays_one_inactive);
    RUN_TEST(loadable_wrong_resolution_active);

    printf("\n========================\n");
    printf("Passed: %d  Failed: %d\n", g_testsPassed, g_testsFailed);
    printf("========================\n");

    return g_testsFailed > 0 ? 1 : 0;
}
