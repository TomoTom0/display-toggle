#include "../src/update_logic.h"
#include "test_framework.h"
#include <cstring>

// PackageUpdateAvailability values (Windows.ApplicationModel):
// Unknown=0, NoUpdates=1, Available=2, Required=3, Error=4

TEST(interpret_noupdates) {
    auto o = InterpretUpdateAvailability(1, true);
    ASSERT_TRUE(o == UpdateCheckOutcome::UpToDate);
    ASSERT_FALSE(UpdateOutcomeHasUpdate(o));
}

TEST(interpret_available) {
    auto o = InterpretUpdateAvailability(2, true);
    ASSERT_TRUE(o == UpdateCheckOutcome::Available);
    ASSERT_TRUE(UpdateOutcomeHasUpdate(o));
}

TEST(interpret_required) {
    auto o = InterpretUpdateAvailability(3, true);
    ASSERT_TRUE(o == UpdateCheckOutcome::Required);
    ASSERT_TRUE(UpdateOutcomeHasUpdate(o));
}

TEST(interpret_unknown_and_error_fail) {
    ASSERT_TRUE(InterpretUpdateAvailability(0, true) == UpdateCheckOutcome::Failed);
    ASSERT_TRUE(InterpretUpdateAvailability(4, true) == UpdateCheckOutcome::Failed);
    ASSERT_TRUE(InterpretUpdateAvailability(99, true) == UpdateCheckOutcome::Failed);
    ASSERT_TRUE(InterpretUpdateAvailability(-1, true) == UpdateCheckOutcome::Failed);
}

TEST(interpret_without_association_is_not_packaged) {
    // Without an .appinstaller association every value, including a
    // would-be Available, is NotPackaged: there is no update source.
    ASSERT_TRUE(InterpretUpdateAvailability(1, false) == UpdateCheckOutcome::NotPackaged);
    ASSERT_TRUE(InterpretUpdateAvailability(2, false) == UpdateCheckOutcome::NotPackaged);
    ASSERT_TRUE(InterpretUpdateAvailability(0, false) == UpdateCheckOutcome::NotPackaged);
}

TEST(outcome_keys) {
    ASSERT_TRUE(std::strcmp(UpdateOutcomeKey(UpdateCheckOutcome::NotPackaged), "NotPackaged") == 0);
    ASSERT_TRUE(std::strcmp(UpdateOutcomeKey(UpdateCheckOutcome::UpToDate), "NoUpdates") == 0);
    ASSERT_TRUE(std::strcmp(UpdateOutcomeKey(UpdateCheckOutcome::Available), "Available") == 0);
    ASSERT_TRUE(std::strcmp(UpdateOutcomeKey(UpdateCheckOutcome::Required), "Required") == 0);
    ASSERT_TRUE(std::strcmp(UpdateOutcomeKey(UpdateCheckOutcome::Failed), "Error") == 0);
}

TEST(exit_codes) {
    // Check-only mode
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::UpToDate, false, false), 0);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Available, false, false), 2);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Required, false, false), 2);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::NotPackaged, false, false), 1);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Failed, false, false), 1);
    // Apply mode
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Available, true, true), 0);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Required, true, true), 0);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::Available, true, false), 1);
    ASSERT_EQ(UpdateExitCode(UpdateCheckOutcome::UpToDate, true, false), 0);
}

int main() {
    printf("Update logic tests:\n");
    RUN_TEST(interpret_noupdates);
    RUN_TEST(interpret_available);
    RUN_TEST(interpret_required);
    RUN_TEST(interpret_unknown_and_error_fail);
    RUN_TEST(interpret_without_association_is_not_packaged);
    RUN_TEST(outcome_keys);
    RUN_TEST(exit_codes);
    TEST_SUMMARY();
    return g_testsFailed ? 1 : 0;
}
