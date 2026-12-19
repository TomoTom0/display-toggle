#pragma once
#include <string>
#include "update_logic.h"

// In-app update via the App Installer association of the installed
// MSIX package (see docs/dev/sideload-update.md). Both functions are
// blocking (they wait on WinRT async operations) and must be called
// from a worker thread, never from a UI thread. They are safe to
// call from an unpackaged (plain exe) process: the result then
// reports UpdateCheckOutcome::NotPackaged.

struct AppUpdateResult {
    UpdateCheckOutcome outcome = UpdateCheckOutcome::Failed;
    std::wstring currentVersion;   // e.g. L"0.2.0.0"; empty if not packaged
    std::wstring appInstallerUri;  // the associated .appinstaller URI, if any
    std::wstring message;          // human-readable detail (error text etc.)
    long hresult = 0;              // extended error code when outcome is Failed
    bool applied = false;          // ApplyAppUpdate: deployment registered the update
};

// Check whether the .appinstaller source has a newer package.
// Uses Package.CheckUpdateAvailabilityAsync.
AppUpdateResult CheckForAppUpdate();

// The installed package's version (e.g. L"0.2.1.0"), read from the
// package identity. Returns an empty string when the process has no
// package identity (plain exe run). A property read only; safe to
// call from a UI thread.
std::wstring GetInstalledAppVersion();

// Apply the pending update through the package's App Installer
// association. interactive=true goes through
// RequestAddPackageByAppInstallerFileAsync (the App Installer UI
// takes over and relaunches the app afterwards); interactive=false
// uses AddPackageByAppInstallerFileAsync with
// ForceTargetAppShutdown. In the non-interactive case this process
// is normally terminated by the deployment before the call returns;
// a returned result with applied=true is the exception, not the rule.
// The GUI's update dialog uses interactive=false: the App Installer
// window is never part of the in-app flow.
AppUpdateResult ApplyAppUpdate(bool interactive);
