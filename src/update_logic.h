#pragma once

// Interpretation of the values returned by
// Windows.ApplicationModel.Package.CheckUpdateAvailabilityAsync,
// kept free of Windows/WinRT headers so it can be unit-tested
// anywhere (tests/test_update_logic.cpp).
//
// The WinRT enum PackageUpdateAvailability is:
//   Unknown = 0, NoUpdates = 1, Available = 2, Required = 3, Error = 4
// CheckUpdateAvailabilityAsync only ever *checks*; whether an update
// can be offered at all also depends on the package having been
// installed through an .appinstaller file (Package.GetAppInstallerInfo
// returns non-null), because without that association there is no
// update source to check against.

enum class UpdateCheckOutcome {
    NotPackaged,  // no package identity, or no .appinstaller association
    UpToDate,     // NoUpdates
    Available,    // an update is available (optional)
    Required,     // an update is available and required by policy
    Failed,       // Unknown / Error / unexpected value
};

// Map a raw PackageUpdateAvailability value plus the presence of an
// AppInstaller association onto the app's own outcome. Without the
// association the availability value is meaningless (the API returns
// Unknown), so NotPackaged wins over every value.
inline UpdateCheckOutcome InterpretUpdateAvailability(int availability,
                                                      bool hasAppInstallerAssociation) {
    if (!hasAppInstallerAssociation) return UpdateCheckOutcome::NotPackaged;
    switch (availability) {
    case 1: return UpdateCheckOutcome::UpToDate;
    case 2: return UpdateCheckOutcome::Available;
    case 3: return UpdateCheckOutcome::Required;
    default: return UpdateCheckOutcome::Failed;  // 0 Unknown, 4 Error, anything else
    }
}

// True when the outcome means "offer to apply the update now".
inline bool UpdateOutcomeHasUpdate(UpdateCheckOutcome outcome) {
    return outcome == UpdateCheckOutcome::Available ||
           outcome == UpdateCheckOutcome::Required;
}

// Stable machine-readable key for an outcome, used in the
// --update-check result file.
inline const char* UpdateOutcomeKey(UpdateCheckOutcome outcome) {
    switch (outcome) {
    case UpdateCheckOutcome::NotPackaged: return "NotPackaged";
    case UpdateCheckOutcome::UpToDate:    return "NoUpdates";
    case UpdateCheckOutcome::Available:   return "Available";
    case UpdateCheckOutcome::Required:    return "Required";
    case UpdateCheckOutcome::Failed:      return "Error";
    }
    return "Error";
}

// Process exit code for the headless --update-check / --update-apply
// modes (see docs/dev/sideload-update.md):
//   0 - checked, and either no update or the update was applied
//   1 - the check or the apply failed, or the app is not packaged
//   2 - an update is available but was not applied (check-only mode)
inline int UpdateExitCode(UpdateCheckOutcome outcome, bool applyRequested, bool applied) {
    if (applied) return 0;
    switch (outcome) {
    case UpdateCheckOutcome::UpToDate:
        return 0;
    case UpdateCheckOutcome::Available:
    case UpdateCheckOutcome::Required:
        return applyRequested ? 1 : 2;
    case UpdateCheckOutcome::NotPackaged:
    case UpdateCheckOutcome::Failed:
        return 1;
    }
    return 1;
}
