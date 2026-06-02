#include <windows.h>
#include <cstdio>
#include <cmath>
#include "test_framework.h"
#include "../src/dpi.h"

// --- Dpi() scaling ---

TEST(dpi_default_scale) {
    g_dpiScale = 1.0f;
    ASSERT_EQ(Dpi(100), 100);
}

TEST(dpi_scale_150) {
    g_dpiScale = 1.5f;
    ASSERT_EQ(Dpi(100), 150);
}

TEST(dpi_scale_200) {
    g_dpiScale = 2.0f;
    ASSERT_EQ(Dpi(100), 200);
}

TEST(dpi_scale_125) {
    g_dpiScale = 1.25f;
    ASSERT_EQ(Dpi(80), 100);
}

TEST(dpi_zero_pixels) {
    g_dpiScale = 2.0f;
    ASSERT_EQ(Dpi(0), 0);
}

TEST(dpi_small_value) {
    g_dpiScale = 1.0f;
    ASSERT_EQ(Dpi(1), 1);
}

TEST(dpi_fractional_truncation) {
    // 100 * 1.333... = 133.33... -> truncated to 133
    g_dpiScale = 128.0f / 96.0f;
    int result = Dpi(100);
    ASSERT_EQ(result, (int)(100 * 128.0f / 96.0f));
}

TEST(dpi_scale_100_percent) {
    // 96 DPI = 100% scale
    g_dpiScale = 96.0f / 96.0f;
    ASSERT_EQ(Dpi(20), 20);
}

TEST(dpi_scale_reset) {
    g_dpiScale = 2.0f;
    ASSERT_EQ(Dpi(50), 100);
    g_dpiScale = 1.0f;
    ASSERT_EQ(Dpi(50), 50);
}

// --- DpiUpdate (wParam parsing) ---

TEST(dpi_update_from_96) {
    g_dpiScale = 2.0f;
    // wParam LOWORD = 96 -> scale = 1.0
    DpiUpdate(96);
    // Check via Dpi()
    ASSERT_EQ(Dpi(100), 100);
}

TEST(dpi_update_from_144) {
    // wParam LOWORD = 144 -> scale = 1.5
    DpiUpdate(144);
    ASSERT_EQ(Dpi(100), 150);
}

TEST(dpi_update_from_192) {
    // wParam LOWORD = 192 -> scale = 2.0
    DpiUpdate(192);
    ASSERT_EQ(Dpi(100), 200);
}

TEST(dpi_update_from_120) {
    // wParam LOWORD = 120 -> scale = 1.25
    DpiUpdate(120);
    ASSERT_EQ(Dpi(80), 100);
}

// --- main ---

int main() {
    printf("DPI tests:\n");
    RUN_TEST(dpi_default_scale);
    RUN_TEST(dpi_scale_150);
    RUN_TEST(dpi_scale_200);
    RUN_TEST(dpi_scale_125);
    RUN_TEST(dpi_zero_pixels);
    RUN_TEST(dpi_small_value);
    RUN_TEST(dpi_fractional_truncation);
    RUN_TEST(dpi_scale_100_percent);
    RUN_TEST(dpi_scale_reset);
    RUN_TEST(dpi_update_from_96);
    RUN_TEST(dpi_update_from_144);
    RUN_TEST(dpi_update_from_192);
    RUN_TEST(dpi_update_from_120);
    TEST_SUMMARY();
    return g_testsFailed > 0 ? 1 : 0;
}
