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

// The package identity probe runs exactly once per process and
// the result is cached. Two reasons:
//  - The identity cannot change while the process lives: an
//    update replaces the package and the deployment ends the
//    process, so re-probing can never learn anything new.
//  - Repeating the probe is not safe in a process without
//    package identity. Measured on soyo (2026-12-20, unpackaged
//    build): the first Package::Current() throws hresult_error
//    as designed, but a later call access-violates inside
//    IPackageStatics::Current() (APPCRASH 0xc0000005 at the
//    vtable call in the C++/WinRT consume layer, same fault
//    offset on every run) instead of throwing. The header menu
//    probed on every open through GetInstalledAppVersion(), so
//    an unpackaged process died on a repeat menu open - and the
//    startup check had usually spent the one safe call already.
// The probe keeps the Package object itself, not just the flag:
// the check/apply calls below work on it, and they run on
// worker threads that initialise their own apartment as before.
struct PackageIdentity {
    bool hasIdentity = false;
    Package package = nullptr;
    std::wstring version;
    int32_t probeHresult = 0;
};

const PackageIdentity& ProbePackageIdentity() {
    static const PackageIdentity identity = [] {
        PackageIdentity id;
        try {
            InitApartment();
            id.package = Package::Current();
            id.version = FormatVersion(id.package.Id().Version());
            id.hasIdentity = true;
        } catch (hresult_error const& e) {
            id.probeHresult = e.code().value;
        } catch (...) {
        }
        return id;
    }();
    return identity;
}

// Package::Current() throws when the process has no package
// identity (plain exe run). Returns false in that case.
bool TryCurrentPackage(AppUpdateResult& result, Package& out) {
    const PackageIdentity& id = ProbePackageIdentity();
    if (!id.hasIdentity) {
        result.outcome = UpdateCheckOutcome::NotPackaged;
        result.hresult = id.probeHresult;
        result.message = L"No package identity (not running as an MSIX package).";
        return false;
    }
    out = id.package;
    result.currentVersion = id.version;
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
    // The cached probe (see ProbePackageIdentity): the header
    // menu asks on every open, and the raw statics call is not
    // safe to repeat in a process without package identity.
    const PackageIdentity& id = ProbePackageIdentity();
    return id.hasIdentity ? id.version : L"";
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
