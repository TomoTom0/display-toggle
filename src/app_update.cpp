// In-app update for the packaged (MSIX) build, on top of the
// Windows App Installer APIs. The C++/WinRT headers are vendored
// under third_party/cppwinrt (see its README for provenance and the
// -fcoroutines build requirement).
#include "app_update.h"

#include <windows.h>
#include <winerror.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Management.Deployment.h>

#include <cstdio>

using namespace winrt;
using namespace Windows::ApplicationModel;
using namespace Windows::Foundation;
using namespace Windows::Management::Deployment;

namespace {

// The calling threads (a fresh worker thread, or the headless main
// thread) have no apartment yet. If one was already initialised with
// a different type there is nothing useful to do about it here, so
// that specific failure is ignored and the calls below will surface
// any real problem.
void InitApartment() {
    try {
        init_apartment(apartment_type::multi_threaded);
    } catch (hresult_error const& e) {
        if (e.code() != RPC_E_CHANGED_MODE) throw;
    }
}

std::wstring FormatVersion(PackageVersion const& v) {
    wchar_t buf[64];
    swprintf(buf, 64, L"%hu.%hu.%hu.%hu", v.Major, v.Minor, v.Build, v.Revision);
    return buf;
}

std::wstring HresultText(hresult const& hr) {
    wchar_t buf[32];
    swprintf(buf, 32, L"0x%08X", static_cast<unsigned>(hr.value));
    return buf;
}

// Package::Current() throws when the process has no package
// identity (plain exe run). Returns false in that case.
bool TryCurrentPackage(AppUpdateResult& result, Package& out) {
    try {
        out = Package::Current();
    } catch (hresult_error const& e) {
        result.outcome = UpdateCheckOutcome::NotPackaged;
        result.hresult = e.code().value;
        result.message = L"No package identity (not running as an MSIX package).";
        return false;
    }
    result.currentVersion = FormatVersion(out.Id().Version());
    return true;
}

bool TryAppInstallerInfo(AppUpdateResult& result, Package const& package,
                         AppInstallerInfo& out) {
    out = package.GetAppInstallerInfo();
    if (!out) {
        result.outcome = UpdateCheckOutcome::NotPackaged;
        result.message =
            L"Installed without an .appinstaller file, so no update source is registered.";
        return false;
    }
    result.appInstallerUri = std::wstring(out.Uri().AbsoluteUri());
    return true;
}

}  // namespace

std::wstring GetInstalledAppVersion() {
    try {
        InitApartment();
        return FormatVersion(Package::Current().Id().Version());
    } catch (...) {
        return L"";
    }
}

AppUpdateResult CheckForAppUpdate() {
    AppUpdateResult result;
    try {
        InitApartment();
        Package package = nullptr;
        if (!TryCurrentPackage(result, package)) return result;
        AppInstallerInfo info = nullptr;
        if (!TryAppInstallerInfo(result, package, info)) return result;

        PackageUpdateAvailabilityResult check =
            package.CheckUpdateAvailabilityAsync().get();
        int availability = static_cast<int>(check.Availability());
        if (check.ExtendedError().value != 0) {
            result.hresult = check.ExtendedError().value;
        }
        result.outcome = InterpretUpdateAvailability(availability, true);
        switch (result.outcome) {
        case UpdateCheckOutcome::UpToDate:
            result.message = L"You are up to date.";
            break;
        case UpdateCheckOutcome::Available:
            result.message = L"An update is available.";
            break;
        case UpdateCheckOutcome::Required:
            result.message = L"An update is available and required.";
            break;
        default:
            if (result.message.empty())
                result.message = L"The update check did not complete.";
            break;
        }
    } catch (hresult_error const& e) {
        result.outcome = UpdateCheckOutcome::Failed;
        result.hresult = e.code().value;
        result.message = std::wstring(e.message()) + L" (" + HresultText(e.code()) + L")";
    }
    return result;
}

AppUpdateResult ApplyAppUpdate(bool interactive) {
    AppUpdateResult result;
    try {
        InitApartment();
        Package package = nullptr;
        if (!TryCurrentPackage(result, package)) return result;
        AppInstallerInfo info = nullptr;
        if (!TryAppInstallerInfo(result, package, info)) return result;

        PackageManager manager;
        PackageVolume volume = manager.GetDefaultPackageVolume();
        auto options = AddPackageByAppInstallerOptions::ForceTargetAppShutdown;
        DeploymentResult deployed = nullptr;
        if (interactive) {
            deployed = manager.RequestAddPackageByAppInstallerFileAsync(
                            info.Uri(), options, volume)
                            .get();
        } else {
            deployed = manager.AddPackageByAppInstallerFileAsync(
                            info.Uri(), options, volume)
                            .get();
        }
        if (deployed.ExtendedErrorCode().value != 0) {
            result.hresult = deployed.ExtendedErrorCode().value;
        }
        result.applied = deployed.IsRegistered();
        result.outcome = result.applied ? UpdateCheckOutcome::Available
                                        : UpdateCheckOutcome::Failed;
        result.message = result.applied
                             ? L"Update applied."
                             : L"The update deployment did not register a new package.";
    } catch (hresult_error const& e) {
        result.outcome = UpdateCheckOutcome::Failed;
        result.hresult = e.code().value;
        result.message = std::wstring(e.message()) + L" (" + HresultText(e.code()) + L")";
    }
    return result;
}
