#include <windows.h>
#include <cstdio>
#include <cstring>
#include "test_framework.h"
#include "../src/theme.h"

// Override ThemeInit to avoid registry access in tests
// We set g_theme directly instead.

// --- ThemeGetColors ---

TEST(get_colors_light) {
    g_theme = AppTheme::Light;
    const ThemeColors& c = ThemeGetColors();
    // Light background is white
    ASSERT_EQ(c.bg, RGB(255, 255, 255));
    // Light text is dark
    ASSERT_EQ(c.text, RGB(30, 30, 30));
}

TEST(get_colors_dark) {
    g_theme = AppTheme::Dark;
    const ThemeColors& c = ThemeGetColors();
    // Dark background is dark gray
    ASSERT_EQ(c.bg, RGB(32, 32, 32));
    // Dark text is light
    ASSERT_EQ(c.text, RGB(220, 220, 220));
}

TEST(get_colors_switches_correctly) {
    g_theme = AppTheme::Light;
    ASSERT_EQ(ThemeGetColors().bg, RGB(255, 255, 255));

    g_theme = AppTheme::Dark;
    ASSERT_EQ(ThemeGetColors().bg, RGB(32, 32, 32));

    g_theme = AppTheme::Light;
    ASSERT_EQ(ThemeGetColors().bg, RGB(255, 255, 255));
}

TEST(get_colors_light_accent) {
    g_theme = AppTheme::Light;
    ASSERT_EQ(ThemeGetColors().accent, RGB(0, 90, 200));
}

TEST(get_colors_dark_accent) {
    g_theme = AppTheme::Dark;
    ASSERT_EQ(ThemeGetColors().accent, RGB(100, 160, 255));
}

TEST(get_colors_monitor_states_light) {
    g_theme = AppTheme::Light;
    const ThemeColors& c = ThemeGetColors();
    ASSERT_EQ(c.monitorActive, RGB(200, 220, 255));
    ASSERT_EQ(c.monitorPrimary, RGB(180, 230, 200));
    ASSERT_EQ(c.monitorDragged, RGB(255, 230, 180));
    ASSERT_EQ(c.monitorInactive, RGB(220, 220, 220));
}

TEST(get_colors_monitor_states_dark) {
    g_theme = AppTheme::Dark;
    const ThemeColors& c = ThemeGetColors();
    ASSERT_EQ(c.monitorActive, RGB(40, 60, 90));
    ASSERT_EQ(c.monitorPrimary, RGB(30, 70, 55));
    ASSERT_EQ(c.monitorDragged, RGB(80, 60, 30));
    ASSERT_EQ(c.monitorInactive, RGB(50, 50, 50));
}

TEST(get_colors_status_light) {
    g_theme = AppTheme::Light;
    const ThemeColors& c = ThemeGetColors();
    ASSERT_EQ(c.statusBg, RGB(240, 240, 240));
    ASSERT_EQ(c.statusBorder, RGB(210, 210, 210));
    ASSERT_EQ(c.statusText, RGB(60, 60, 60));
}

TEST(get_colors_status_dark) {
    g_theme = AppTheme::Dark;
    const ThemeColors& c = ThemeGetColors();
    ASSERT_EQ(c.statusBg, RGB(32, 32, 32));
    ASSERT_EQ(c.statusBorder, RGB(60, 60, 60));
    ASSERT_EQ(c.statusText, RGB(180, 180, 180));
}

// --- ThemeHandleSettingChange ---

TEST(handle_setting_change_immersive_color_set) {
    // Should return true for ImmersiveColorSet
    bool result = ThemeHandleSettingChange((LPARAM)L"ImmersiveColorSet");
    ASSERT_TRUE(result);
}

TEST(handle_setting_change_other_section) {
    // Should return false for non-theme sections
    bool result = ThemeHandleSettingChange((LPARAM)L"SomeOtherSetting");
    ASSERT_FALSE(result);
}

TEST(handle_setting_change_null) {
    // Should return false for NULL
    bool result = ThemeHandleSettingChange((LPARAM)NULL);
    ASSERT_FALSE(result);
}

// --- Brush cache ---

TEST(brush_cache_returns_same_brush) {
    g_theme = AppTheme::Light;
    ThemeCleanup();
    HBRUSH b1 = ThemeGetBgBrush();
    HBRUSH b2 = ThemeGetBgBrush();
    ASSERT_TRUE(b1 != NULL);
    ASSERT_TRUE(b1 == b2);  // Same cached brush
}

TEST(brush_cache_different_after_cleanup) {
    g_theme = AppTheme::Light;
    ThemeCleanup();
    HBRUSH b1 = ThemeGetBgBrush();
    ThemeCleanup();
    HBRUSH b2 = ThemeGetBgBrush();
    // After cleanup, a new brush is created
    ASSERT_TRUE(b1 != NULL);
    ASSERT_TRUE(b2 != NULL);
    ASSERT_TRUE(b1 != b2);  // Different brush after cleanup
}

// --- main ---

int main() {
    printf("Theme tests:\n");
    RUN_TEST(get_colors_light);
    RUN_TEST(get_colors_dark);
    RUN_TEST(get_colors_switches_correctly);
    RUN_TEST(get_colors_light_accent);
    RUN_TEST(get_colors_dark_accent);
    RUN_TEST(get_colors_monitor_states_light);
    RUN_TEST(get_colors_monitor_states_dark);
    RUN_TEST(get_colors_status_light);
    RUN_TEST(get_colors_status_dark);
    RUN_TEST(handle_setting_change_immersive_color_set);
    RUN_TEST(handle_setting_change_other_section);
    RUN_TEST(handle_setting_change_null);
    RUN_TEST(brush_cache_returns_same_brush);
    RUN_TEST(brush_cache_different_after_cleanup);
    TEST_SUMMARY();
    return g_testsFailed > 0 ? 1 : 0;
}
