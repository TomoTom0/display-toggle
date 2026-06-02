#pragma once
#include <cstdio>

static int g_testsPassed = 0;
static int g_testsFailed = 0;

#define ASSERT_EQ(a, b) do { \
    auto _a = (a); auto _b = (b); \
    if (_a != _b) { \
        printf("  FAIL: %s == %s\n  at line %d: %lld != %lld\n", #a, #b, __LINE__, (long long)_a, (long long)_b); \
        g_testsFailed++; return; \
    } \
} while(0)

#define ASSERT_TRUE(x) do { \
    if (!(x)) { \
        printf("  FAIL: %s\n  at line %d\n", #x, __LINE__); \
        g_testsFailed++; return; \
    } \
} while(0)

#define ASSERT_FALSE(x) do { \
    if (x) { \
        printf("  FAIL: !(%s)\n  at line %d\n", #x, __LINE__); \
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

#define TEST_SUMMARY() do { \
    printf("\n========================\n"); \
    printf("Passed: %d  Failed: %d\n", g_testsPassed, g_testsFailed); \
    printf("========================\n"); \
} while(0)
