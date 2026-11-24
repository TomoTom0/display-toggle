#include <windows.h>
#include <shlobj.h>
#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <iomanip>
#include <map>
#include <set>
#include <cstdint>
#include <cstdlib>
#include <cwctype>
#include <algorithm>
#include <shellapi.h>
#include "display_toggle_core.h"
#include "coord_util.h"

#pragma comment(lib, "User32.lib")

std::wstring GetDataDir() {
    static std::wstring dataDir;
    if (dataDir.empty()) {
        wchar_t appData[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, appData))) {
            dataDir = std::wstring(appData) + L"\\easy-display-switcher\\";
            CreateDirectoryW(dataDir.c_str(), nullptr);
        }
    }
    return dataDir;
}

// A name that could escape the profiles directory: contains a path
// separator, a drive/volume colon, or is a dot component. Used as the
// sink-level defence in GetProfilePath and to grandfather legacy profile
// names (created before IsValidProfileName was enforced) for read/delete.
static bool HasTraversalRisk(const std::wstring& name) {
    if (name.empty()) return true;
    if (name == L"." || name == L"..") return true;
    return name.find(L'\\') != std::wstring::npos ||
           name.find(L'/') != std::wstring::npos ||
           name.find(L':') != std::wstring::npos;
}

std::wstring GetProfilePath(const std::wstring& name) {
    // A profile name is never a path. Traversal-risk names yield an empty
    // path, which every caller already handles as "not found"/failure.
    if (HasTraversalRisk(name)) return L"";
    return GetDataDir() + L"profiles\\" + name + L".bin";
}

// Query the full display configuration, retrying while the configuration
// changes between GetDisplayConfigBufferSizes and QueryDisplayConfig
// (ERROR_INSUFFICIENT_BUFFER). Returns false after 5 attempts.
static bool QueryAllPaths(std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                          std::vector<DISPLAYCONFIG_MODE_INFO>& modes) {
    for (int attempt = 0; attempt < 5; attempt++) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return false;
        paths.assign(pathCount, DISPLAYCONFIG_PATH_INFO{});
        modes.assign(modeCount, DISPLAYCONFIG_MODE_INFO{});
        LONG r = QueryDisplayConfig(QDC_ALL_PATHS, &pathCount, paths.data(),
                                    &modeCount, modes.data(), nullptr);
        if (r == ERROR_SUCCESS) {
            paths.resize(pathCount);
            modes.resize(modeCount);
            return true;
        }
        if (r != ERROR_INSUFFICIENT_BUFFER) return false;
    }
    return false;
}

bool SaveCurrentState(const std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                      const std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                      const std::wstring& filepath,
                      const std::vector<std::wstring>& names) {
    // Write to temp file first, then rename for atomic save
    std::wstring tmpPath = filepath + L".tmp." + std::to_wstring(GetCurrentProcessId());
    std::ofstream file(tmpPath.c_str(), std::ios::binary);
    if (!file) {
        std::wcout << L"Failed to open file: " << tmpPath << std::endl;
        return false;
    }

    // Format v2 header (magic + version). Older files have no header;
    // LoadSavedState still reads them.
    const char magic[4] = { 'E', 'D', 'S', 'P' };
    unsigned int formatVersion = kProfileFormatVersion;
    file.write(magic, sizeof(magic));
    file.write(reinterpret_cast<const char*>(&formatVersion), sizeof(formatVersion));

    size_t pathCount = paths.size();
    size_t modeCount = modes.size();

    file.write(reinterpret_cast<const char*>(&pathCount), sizeof(pathCount));
    file.write(reinterpret_cast<const char*>(&modeCount), sizeof(modeCount));

    // Save friendly names
    size_t nameCount = names.size();
    file.write(reinterpret_cast<const char*>(&nameCount), sizeof(nameCount));
    for (size_t i = 0; i < nameCount; i++) {
        size_t len = names[i].size();
        file.write(reinterpret_cast<const char*>(&len), sizeof(len));
        file.write(reinterpret_cast<const char*>(names[i].c_str()), len * sizeof(wchar_t));
    }

    file.write(reinterpret_cast<const char*>(paths.data()), pathCount * sizeof(DISPLAYCONFIG_PATH_INFO));
    file.write(reinterpret_cast<const char*>(modes.data()), modeCount * sizeof(DISPLAYCONFIG_MODE_INFO));

    file.flush();
    if (!file.good()) {
        _wremove(tmpPath.c_str());
        return false;
    }
    file.close();
    if (file.fail()) {
        _wremove(tmpPath.c_str());
        return false;
    }

    if (!MoveFileExW(tmpPath.c_str(), filepath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        _wremove(tmpPath.c_str());
        return false;
    }
    return true;
}

bool LoadSavedState(std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                    std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                    const std::wstring& filepath,
                    std::vector<std::wstring>* names) {
    std::ifstream file(filepath.c_str(), std::ios::binary | std::ios::ate);
    if (!file) return false;
    std::streamoff fileSize = file.tellg();
    if (fileSize < 0) return false;
    file.seekg(0, std::ios::beg);

    // Optional v2 header: magic + version. Legacy files start directly
    // with pathCount, whose first bytes can never equal the magic.
    {
        char magic[4] = {};
        file.read(magic, sizeof(magic));
        if (!file) return false;
        if (HasProfileFileHeader(magic)) {
            unsigned int formatVersion = 0;
            file.read(reinterpret_cast<char*>(&formatVersion), sizeof(formatVersion));
            if (!file || formatVersion != kProfileFormatVersion) return false;
        } else {
            file.seekg(0, std::ios::beg);
        }
    }

    size_t pathCount = 0, modeCount = 0;
    file.read(reinterpret_cast<char*>(&pathCount), sizeof(pathCount));
    file.read(reinterpret_cast<char*>(&modeCount), sizeof(modeCount));
    if (!file) return false;

    // Sanity bounds: a real configuration has a handful of paths/modes.
    // Without these, a corrupt file makes resize() throw or allocate
    // gigabytes (there is no try/catch in main).
    const size_t kMaxPaths = 64;
    const size_t kMaxModes = 256;
    if (pathCount > kMaxPaths || modeCount > kMaxModes) return false;
    std::streamoff minSize = (std::streamoff)(sizeof(size_t) * 2
        + pathCount * sizeof(DISPLAYCONFIG_PATH_INFO)
        + modeCount * sizeof(DISPLAYCONFIG_MODE_INFO));
    if (fileSize < minSize) return false;

    // Read friendly names
    size_t nameCount = 0;
    auto nameCountPos = file.tellg();
    file.read(reinterpret_cast<char*>(&nameCount), sizeof(nameCount));
    if (!file) return false;

    if (names) names->clear();

    // nameCount > pathCount means old format (no names section)
    if (nameCount > pathCount) {
        file.seekg(nameCountPos);
    } else {
        for (size_t i = 0; i < nameCount; i++) {
            size_t len = 0;
            file.read(reinterpret_cast<char*>(&len), sizeof(len));
            if (!file || len > 256) {
                file.clear();
                file.seekg(nameCountPos);
                if (names) names->clear();
                break;
            }
            std::wstring ws(len, L'\0');
            file.read(reinterpret_cast<char*>(&ws[0]), len * sizeof(wchar_t));
            if (!file) return false;
            if (names) names->push_back(ws);
        }
    }

    try {
        paths.resize(pathCount);
        modes.resize(modeCount);
    } catch (...) {
        return false;
    }
    file.read(reinterpret_cast<char*>(paths.data()), pathCount * sizeof(DISPLAYCONFIG_PATH_INFO));
    file.read(reinterpret_cast<char*>(modes.data()), modeCount * sizeof(DISPLAYCONFIG_MODE_INFO));
    if (!file) return false;

    // Range-check positions/sizes so later coordinate math cannot overflow.
    for (auto& m : modes) {
        if (m.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
            if (m.sourceMode.width > 32768 || m.sourceMode.height > 32768) return false;
            if (m.sourceMode.position.x < -65536 || m.sourceMode.position.x > 65536 ||
                m.sourceMode.position.y < -65536 || m.sourceMode.position.y > 65536) return false;
        }
    }
    return true;
}

// The monitor name recorded in an EDID block: the detailed
// descriptor tagged 0xFC, space/newline padded ASCII.
static std::wstring EdidNameFromBytes(const BYTE* edid, DWORD size) {
    if (size < 128) return L"";
    for (int off = 54; off + 18 <= (int)size && off < 126; off += 18) {
        if (edid[off] == 0 && edid[off + 1] == 0 && edid[off + 2] == 0 &&
            edid[off + 3] == 0xFC) {
            std::wstring name;
            for (int i = off + 5; i < off + 18; i++) {
                if (edid[i] == 0x0A || edid[i] == 0) break;
                name.push_back((wchar_t)edid[i]);
            }
            while (!name.empty() && name.back() == L' ') name.pop_back();
            return name;
        }
    }
    return L"";
}

// The EDID name under one Enum\DISPLAY instance key (its
// "Device Parameters" subkey holds the EDID).
static std::wstring EdidNameInInstance(HKEY instancesKey,
                                       const std::wstring& instance) {
    HKEY key = nullptr;
    std::wstring sub = instance + L"\\Device Parameters";
    if (RegOpenKeyExW(instancesKey, sub.c_str(), 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
        return L"";
    BYTE edid[512];
    DWORD size = sizeof(edid);
    DWORD type = 0;
    LONG st = RegQueryValueExW(key, L"EDID", nullptr, &type, edid, &size);
    RegCloseKey(key);
    if (st != ERROR_SUCCESS || type != REG_BINARY) return L"";
    return EdidNameFromBytes(edid, size);
}

// The connection part of a DISPLAY instance id: everything
// before "&UID". Two registrations of the same monitor on the
// same output share it.
static std::wstring InstanceConnection(const std::wstring& instance) {
    size_t pos = instance.find(L"&UID");
    return pos == std::wstring::npos ? instance : instance.substr(0, pos);
}

// The monitor's model name from its EDID, via the registry
// registration of its device path
// (\\?\DISPLAY#ACR09A4#5&...#{guid} ->
// Enum\DISPLAY\ACR09A4\5&...). The active path may use a
// generic instance (MS_0001) whose EDID is synthetic and
// nameless while the maker's registration of the same monitor
// on the same connection holds the real EDID, so when the
// path's own instance has no name, every registration on the
// same connection is tried.
static std::wstring EdidNameForDevicePath(const std::wstring& devicePath) {
    std::wstring p = devicePath;
    if (p.rfind(L"\\\\?\\", 0) == 0) p = p.substr(4);
    size_t hash = p.find(L"#{");
    if (hash != std::wstring::npos) p = p.substr(0, hash);
    for (auto& c : p) if (c == L'#') c = L'\\';
    // p is now DISPLAY\<vendor>\<instance>
    size_t vslash = p.find(L'\\');
    size_t islash = vslash == std::wstring::npos ? std::wstring::npos
                                                 : p.find(L'\\', vslash + 1);
    if (islash == std::wstring::npos) return L"";
    std::wstring vendor = p.substr(vslash + 1, islash - vslash - 1);
    std::wstring instance = p.substr(islash + 1);

    HKEY disp = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY", 0,
                      KEY_READ, &disp) != ERROR_SUCCESS)
        return L"";

    std::wstring name;
    HKEY vendorKey = nullptr;
    if (RegOpenKeyExW(disp, vendor.c_str(), 0, KEY_READ, &vendorKey) ==
        ERROR_SUCCESS) {
        name = EdidNameInInstance(vendorKey, instance);
        if (name.empty()) {
            // Same vendor, other instances (other connections
            // of the same model share the model name).
            wchar_t buf[256];
            for (DWORD i = 0;; i++) {
                DWORD len = 256;
                if (RegEnumKeyExW(vendorKey, i, buf, &len, nullptr, nullptr,
                                  nullptr, nullptr) != ERROR_SUCCESS)
                    break;
                if (buf != instance) {
                    name = EdidNameInInstance(vendorKey, buf);
                    if (!name.empty()) break;
                }
            }
        }
        RegCloseKey(vendorKey);
    }
    if (!name.empty()) {
        RegCloseKey(disp);
        return name;
    }

    // Cross-vendor: the registration on the same connection
    // under the maker's own vendor key.
    std::wstring conn = InstanceConnection(instance);
    wchar_t vbuf[256];
    for (DWORD vi = 0;; vi++) {
        DWORD vlen = 256;
        if (RegEnumKeyExW(disp, vi, vbuf, &vlen, nullptr, nullptr, nullptr,
                          nullptr) != ERROR_SUCCESS)
            break;
        if (vbuf == vendor) continue;
        HKEY vk = nullptr;
        if (RegOpenKeyExW(disp, vbuf, 0, KEY_READ, &vk) != ERROR_SUCCESS)
            continue;
        wchar_t ibuf[256];
        for (DWORD ii = 0;; ii++) {
            DWORD ilen = 256;
            if (RegEnumKeyExW(vk, ii, ibuf, &ilen, nullptr, nullptr, nullptr,
                              nullptr) != ERROR_SUCCESS)
                break;
            if (InstanceConnection(ibuf) == conn) {
                name = EdidNameInInstance(vk, ibuf);
                if (!name.empty()) break;
            }
        }
        RegCloseKey(vk);
        if (!name.empty()) break;
    }
    RegCloseKey(disp);
    return name;
}

// The name a display is shown and matched by, best source
// first: the CCD target name; if that comes back empty - some
// connectors return an empty friendly name for a healthy
// monitor, which left the display nameless and broke profile
// matching by name - the EDID model name; then the monitor's
// device string via the path's GDI name; finally the GDI name
// itself. A display always gets a label.
static std::wstring BestFriendlyName(const DISPLAYCONFIG_PATH_INFO& path) {
    DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
    targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    targetName.header.size = sizeof(targetName);
    targetName.header.adapterId = path.targetInfo.adapterId;
    targetName.header.id = path.targetInfo.id;
    std::wstring devicePath;
    if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
        if (targetName.monitorFriendlyDeviceName[0])
            return targetName.monitorFriendlyDeviceName;
        devicePath = targetName.monitorDevicePath;
    }
    if (!devicePath.empty()) {
        std::wstring name = EdidNameForDevicePath(devicePath);
        if (!name.empty()) return name;
    }
    DISPLAYCONFIG_SOURCE_DEVICE_NAME srcName = {};
    srcName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    srcName.header.size = sizeof(srcName);
    srcName.header.adapterId = path.sourceInfo.adapterId;
    srcName.header.id = path.sourceInfo.id;
    if (DisplayConfigGetDeviceInfo(&srcName.header) == ERROR_SUCCESS) {
        DISPLAY_DEVICEW mon = {};
        mon.cb = sizeof(mon);
        if (EnumDisplayDevicesW(srcName.viewGdiDeviceName, 0, &mon, 0) &&
            mon.DeviceString[0]) {
            return mon.DeviceString;
        }
        return srcName.viewGdiDeviceName;
    }
    return L"Unknown";
}

int ListDisplays() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    if (!QueryAllPaths(paths, modes)) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }
    UINT32 pathCount = (UINT32)paths.size();
    UINT32 modeCount = (UINT32)modes.size();

    std::wcout << L"Active Displays:" << std::endl;
    std::wcout << L"==========================================" << std::endl;

    for (UINT32 i = 0; i < pathCount; ++i) {
        if (!(paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;

        std::wstring friendlyName = BestFriendlyName(paths[i]);

        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
        sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        sourceName.header.size = sizeof(sourceName);
        sourceName.header.adapterId = paths[i].sourceInfo.adapterId;
        sourceName.header.id = paths[i].sourceInfo.id;

        std::wstring gdiName = L"Unknown";
        if (DisplayConfigGetDeviceInfo(&sourceName.header) == ERROR_SUCCESS) {
            gdiName = sourceName.viewGdiDeviceName;
        }

        std::wstring resolution = L"?";
        if (paths[i].sourceInfo.modeInfoIdx < modeCount &&
            modes[paths[i].sourceInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
            auto& sm = modes[paths[i].sourceInfo.modeInfoIdx].sourceMode;
            resolution = std::to_wstring(sm.width) + L"x" + std::to_wstring(sm.height);
        }

        std::wcout << L"[" << i << L"] " << friendlyName << std::endl;
        std::wcout << L"    GDI:        " << gdiName << std::endl;
        std::wcout << L"    Resolution: " << resolution << std::endl;
        std::wcout << L"------------------------------------------" << std::endl;
    }

    return 0;
}

int ListProfiles() {
    std::wstring profilesDir = GetDataDir() + L"profiles\\";
    CreateDirectoryW(profilesDir.c_str(), nullptr);

    WIN32_FIND_DATAW findData;
    std::wstring searchPath = profilesDir + L"*.bin";
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);
    if (hFind == INVALID_HANDLE_VALUE) {
        std::wcout << L"No profiles found." << std::endl;
        return 0;
    }

    std::wcout << L"Saved Profiles:" << std::endl;
    std::wcout << L"==========================================" << std::endl;

    do {
        std::wstring filename = findData.cFileName;
        // Remove ".bin" extension
        std::wstring name = filename.substr(0, filename.size() - 4);

        std::wstring filepath = GetProfilePath(name);
        std::vector<DISPLAYCONFIG_PATH_INFO> paths;
        std::vector<DISPLAYCONFIG_MODE_INFO> modes;

        if (LoadSavedState(paths, modes, filepath)) {
            size_t activeCount = 0;
            for (auto& p : paths) {
                if (!(p.flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
                if (p.sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                    p.sourceInfo.modeInfoIdx < modes.size()) {
                    auto& mode = modes[p.sourceInfo.modeInfoIdx];
                    if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                        mode.sourceMode.width > 0) {
                        activeCount++;
                    }
                }
            }
            std::wcout << L"  " << name << L" (" << activeCount << L" displays)" << std::endl;
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);
    return 0;
}

int SaveProfile(const std::wstring& name) {
    if (!IsValidProfileName(name)) {
        std::wcout << L"Invalid profile name: " << name << std::endl;
        return 1;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> allPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> allModes;
    if (!QueryAllPaths(allPaths, allModes)) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }
    UINT32 modeCount = (UINT32)allModes.size();
    std::vector<DISPLAYCONFIG_PATH_INFO> activePaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> activeModes;

    for (auto& p : allPaths) {
        if (p.flags & DISPLAYCONFIG_PATH_ACTIVE) {
            activePaths.push_back(p);
        }
    }

    for (auto& p : activePaths) {
        if (p.sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && p.sourceInfo.modeInfoIdx < modeCount) {
            activeModes.push_back(allModes[p.sourceInfo.modeInfoIdx]);
        }
        if (p.targetInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && p.targetInfo.modeInfoIdx < modeCount) {
            activeModes.push_back(allModes[p.targetInfo.modeInfoIdx]);
        }
    }

    for (size_t i = 0; i < activePaths.size(); i++) {
        UINT32 newSourceIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        UINT32 newTargetIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;

        for (size_t j = 0; j < activeModes.size(); j++) {
            bool adapterMatch = (activeModes[j].adapterId.LowPart == activePaths[i].sourceInfo.adapterId.LowPart &&
                                 activeModes[j].adapterId.HighPart == activePaths[i].sourceInfo.adapterId.HighPart);

            if (activeModes[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                adapterMatch &&
                activeModes[j].id == activePaths[i].sourceInfo.id) {
                newSourceIdx = static_cast<UINT32>(j);
            }

            adapterMatch = (activeModes[j].adapterId.LowPart == activePaths[i].targetInfo.adapterId.LowPart &&
                            activeModes[j].adapterId.HighPart == activePaths[i].targetInfo.adapterId.HighPart);

            if (activeModes[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET &&
                adapterMatch &&
                activeModes[j].id == activePaths[i].targetInfo.id) {
                newTargetIdx = static_cast<UINT32>(j);
            }
        }

        activePaths[i].sourceInfo.modeInfoIdx = newSourceIdx;
        activePaths[i].targetInfo.modeInfoIdx = newTargetIdx;
    }

    CreateDirectoryW(GetDataDir().c_str(), nullptr);
    CreateDirectoryW((GetDataDir() + L"profiles").c_str(), nullptr);

    // Get friendly names for active paths
    std::vector<std::wstring> friendlyNames;
    for (auto& p : activePaths) {
        friendlyNames.push_back(BestFriendlyName(p));
    }

    std::wstring filepath = GetProfilePath(name);
    if (SaveCurrentState(activePaths, activeModes, filepath, friendlyNames)) {
        std::wcout << L"Saved profile '" << name << L"' (" << activePaths.size() << L" paths, " << activeModes.size() << L" modes)." << std::endl;
        return 0;
    } else {
        std::wcout << L"Save failed." << std::endl;
        return 1;
    }
}

int LoadProfile(const std::wstring& name) {
    // Legacy profiles created before name validation was enforced must
    // stay loadable; only traversal-risk names are rejected here. Saving
    // under a new name remains strict (SaveProfile).
    if (HasTraversalRisk(name)) {
        std::wcout << L"Invalid profile name: " << name << std::endl;
        return -1;
    }
    std::wstring filepath = GetProfilePath(name);
    std::vector<DISPLAYCONFIG_PATH_INFO> savedPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> savedModes;
    std::vector<std::wstring> savedNames;

    if (!LoadSavedState(savedPaths, savedModes, filepath, &savedNames)) {
        std::wcout << L"Profile '" << name << L"' not found." << std::endl;
        return -1;
    }

    std::wcout << L"Loading profile '" << name << L"' (" << savedPaths.size() << L" paths, " << savedModes.size() << L" modes)..." << std::endl;

    // Get current display configuration to find current adapter IDs
    std::vector<DISPLAYCONFIG_PATH_INFO> curPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> curModes;
    if (!QueryAllPaths(curPaths, curModes)) {
        return -2;
    }
    UINT32 curPathCount = (UINT32)curPaths.size();
    UINT32 curModeCount = (UINT32)curModes.size();

    // Get friendly names and build target -> current path map (deduplicated)
    std::vector<std::wstring> curNames(curPathCount);
    std::map<TargetKey, UINT32> bestPathForTarget;

    for (UINT32 i = 0; i < curPathCount; i++) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = curPaths[i].targetInfo.adapterId;
        targetName.header.id = curPaths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            curNames[i] = targetName.monitorFriendlyDeviceName;
        }

        bool isActive = (curPaths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
        bool hasRealMonitor = !curNames[i].empty() && curNames[i] != L"Unknown";
        if (!isActive && !hasRealMonitor) continue;

        TargetKey key;
        key.adapter = ((int64_t)curPaths[i].targetInfo.adapterId.HighPart << 32)
                      | (uint32_t)curPaths[i].targetInfo.adapterId.LowPart;
        key.id = curPaths[i].targetInfo.id;

        auto it = bestPathForTarget.find(key);
        if (it == bestPathForTarget.end()) {
            bestPathForTarget[key] = i;
        } else {
            UINT32 prevIdx = it->second;
            bool prevActive = (curPaths[prevIdx].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
            if (isActive && !prevActive) {
                bestPathForTarget[key] = i;
            }
        }
    }

    // Build name -> current target keys map. Several connected displays
    // can share one friendly name (e.g. identical monitors); keep every
    // target for the name so each saved display can be matched to its own
    // target instead of collapsing them all onto the last one.
    std::map<std::wstring, std::vector<TargetKey>> nameToTargets;
    for (auto& [key, idx] : bestPathForTarget) {
        nameToTargets[curNames[idx]].push_back(key);
    }

    // Build position list from profile source modes
    struct SavedDisplay {
        std::wstring name;
        LONG x, y, width, height;
        bool matched = false;
    };
    std::vector<SavedDisplay> saved;
    for (size_t i = 0; i < savedPaths.size(); i++) {
        SavedDisplay sd = {};
        sd.name = (i < savedNames.size()) ? savedNames[i] : L"Unknown";
        if (savedPaths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            savedPaths[i].sourceInfo.modeInfoIdx < savedModes.size()) {
            auto& mode = savedModes[savedPaths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                sd.x = mode.sourceMode.position.x;
                sd.y = mode.sourceMode.position.y;
                sd.width = mode.sourceMode.width;
                sd.height = mode.sourceMode.height;
            }
        }
        saved.push_back(sd);
    }

    // Use the saved positions verbatim. A saved configuration already has
    // exactly one monitor at (0,0) (the primary). Normalizing/snap-fitting
    // here destroyed negative-coordinate layouts (monitor left of/above the
    // primary) and silently moved a different monitor to (0,0).
    {
        bool hasOrigin = false;
        for (auto& sd : saved) {
            if (sd.width > 0 && sd.x == 0 && sd.y == 0) { hasOrigin = true; break; }
        }
        if (!hasOrigin) {
            // No monitor at the origin (e.g. the primary was disabled in the
            // profile): shift the whole layout so the first display with a
            // size becomes the origin, preserving relative positions.
            for (auto& sd : saved) {
                if (sd.width == 0) continue;
                LONG dx = sd.x, dy = sd.y;
                for (auto& o : saved) { o.x -= dx; o.y -= dy; }
                break;
            }
        }
    }

    // Build source ID → GDI device name map for the adapter
    if (bestPathForTarget.empty()) return -4;
    LUID adapterId = curPaths[bestPathForTarget.begin()->second].sourceInfo.adapterId;
    std::map<UINT32, std::wstring> sourceIdToGdiName;
    for (UINT32 srcId = 0; srcId < 20; srcId++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME srcName = {};
        srcName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        srcName.header.size = sizeof(srcName);
        srcName.header.adapterId = adapterId;
        srcName.header.id = srcId;
        if (DisplayConfigGetDeviceInfo(&srcName.header) == ERROR_SUCCESS) {
            sourceIdToGdiName[srcId] = srcName.viewGdiDeviceName;
        }
    }

    // Find the correct source ID for each target by matching GDI source names
    // For active paths, we already know the source ID from current config
    // For inactive paths, find the source ID whose GDI name is not used by any active path
    // and which corresponds to a connected monitor

    // Collect source IDs used by currently active paths
    std::set<UINT32> usedSourceIds;
    for (auto& [key, idx] : bestPathForTarget) {
        if (curPaths[idx].flags & DISPLAYCONFIG_PATH_ACTIVE) {
            usedSourceIds.insert(curPaths[idx].sourceInfo.id);
        }
    }

    // Build target → correct source ID map
    // For active targets: use current source ID
    // For inactive targets: find phantom path with unused source ID
    std::map<TargetKey, UINT32> targetToSourceId;
    for (auto& [key, idx] : bestPathForTarget) {
        if (curPaths[idx].flags & DISPLAYCONFIG_PATH_ACTIVE) {
            targetToSourceId[key] = curPaths[idx].sourceInfo.id;
        }
    }

    // For inactive targets, scan ALL paths to find phantom paths with unused source IDs
    for (UINT32 i = 0; i < curPathCount; i++) {
        if (curPaths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) continue;
        if (curNames[i].empty() || curNames[i] == L"Unknown") continue;

        TargetKey key;
        key.adapter = ((int64_t)curPaths[i].targetInfo.adapterId.HighPart << 32)
                      | (uint32_t)curPaths[i].targetInfo.adapterId.LowPart;
        key.id = curPaths[i].targetInfo.id;

        // Skip if this target already has a source ID assigned
        if (targetToSourceId.find(key) != targetToSourceId.end()) continue;

        UINT32 srcId = curPaths[i].sourceInfo.id;

        // Check if this source ID is valid and not used by an active path
        // or by another inactive target assigned earlier in this scan.
        if (sourceIdToGdiName.find(srcId) != sourceIdToGdiName.end() &&
            usedSourceIds.find(srcId) == usedSourceIds.end()) {
            targetToSourceId[key] = srcId;
            usedSourceIds.insert(srcId);
        }
    }

    // Build output paths and modes using current adapter IDs
    std::vector<DISPLAYCONFIG_PATH_INFO> outPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> outModes;

    // Saved displays that share a friendly name are matched to the
    // current targets of that name one by one, in order.
    std::map<std::wstring, size_t> nameCursor;
    std::set<TargetKey> usedTargets;

    for (size_t si = 0; si < saved.size(); si++) {
        auto& sd = saved[si];
        if (sd.width == 0) continue;

        // Find the next unmatched current target with this friendly name
        auto nameIt = nameToTargets.find(sd.name);
        size_t& cursor = nameCursor[sd.name];
        if (nameIt == nameToTargets.end() || cursor >= nameIt->second.size()) {
            std::wcout << L"  Not connected, skipped: " << sd.name << std::endl;
            continue;
        }

        TargetKey tgtKey = nameIt->second[cursor++];
        if (!usedTargets.insert(tgtKey).second) continue;
        auto pathIt = bestPathForTarget.find(tgtKey);
        if (pathIt == bestPathForTarget.end()) continue;

        UINT32 curIdx = pathIt->second;

        // Determine correct source ID for this target
        UINT32 sourceId = curPaths[curIdx].sourceInfo.id;
        auto srcIdIt = targetToSourceId.find(tgtKey);
        if (srcIdIt != targetToSourceId.end()) {
            sourceId = srcIdIt->second;
        }

        // Use current path as base (has correct adapter IDs)
        DISPLAYCONFIG_PATH_INFO path = curPaths[curIdx];
        path.flags = DISPLAYCONFIG_PATH_ACTIVE;
        path.sourceInfo.id = sourceId;
        // Restore the saved orientation/scaling instead of keeping the
        // current path's values.
        if (si < savedPaths.size()) {
            path.targetInfo.rotation = savedPaths[si].targetInfo.rotation;
            path.targetInfo.scaling = savedPaths[si].targetInfo.scaling;
            path.targetInfo.scanLineOrdering = savedPaths[si].targetInfo.scanLineOrdering;
        }

        // Create source mode from profile with current adapter IDs
        DISPLAYCONFIG_MODE_INFO srcMode = {};
        srcMode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        srcMode.adapterId = path.sourceInfo.adapterId;
        srcMode.id = sourceId;
        srcMode.sourceMode.width = (UINT32)sd.width;
        srcMode.sourceMode.height = (UINT32)sd.height;
        // Preserve the saved pixel format; 0 is not a valid
        // DISPLAYCONFIG_PIXELFORMAT. Fall back to 32bpp.
        srcMode.sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        if (si < savedPaths.size()) {
            UINT32 savedSrcIdx = savedPaths[si].sourceInfo.modeInfoIdx;
            if (savedSrcIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && savedSrcIdx < savedModes.size() &&
                savedModes[savedSrcIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                savedModes[savedSrcIdx].sourceMode.pixelFormat != 0) {
                srcMode.sourceMode.pixelFormat = savedModes[savedSrcIdx].sourceMode.pixelFormat;
            }
        }
        srcMode.sourceMode.position.x = sd.x;
        srcMode.sourceMode.position.y = sd.y;

        UINT32 srcModeIdx = (UINT32)outModes.size();
        outModes.push_back(srcMode);

        // Get target mode from profile, remap adapter ID
        UINT32 tgtModeIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        if (si < savedPaths.size()) {
            UINT32 savedTgtIdx = savedPaths[si].targetInfo.modeInfoIdx;
            if (savedTgtIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && savedTgtIdx < savedModes.size()) {
                DISPLAYCONFIG_MODE_INFO tgtMode = savedModes[savedTgtIdx];
                tgtMode.adapterId = path.targetInfo.adapterId;
                tgtMode.id = path.targetInfo.id;
                tgtModeIdx = (UINT32)outModes.size();
                outModes.push_back(tgtMode);
            }
        }

        // Fallback: use current path's target mode
        if (tgtModeIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID) {
            UINT32 curTgtIdx = curPaths[curIdx].targetInfo.modeInfoIdx;
            if (curTgtIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && curTgtIdx < curModeCount) {
                DISPLAYCONFIG_MODE_INFO tgtMode = curModes[curTgtIdx];
                tgtMode.adapterId = path.targetInfo.adapterId;
                tgtModeIdx = (UINT32)outModes.size();
                outModes.push_back(tgtMode);
            }
        }

        path.sourceInfo.modeInfoIdx = srcModeIdx;
        path.targetInfo.modeInfoIdx = tgtModeIdx;
        outPaths.push_back(path);
    }

    if (outPaths.empty()) {
        std::wcout << L"No saved display matched a connected display; nothing was applied." << std::endl;
        return -5;
    }

    LONG result = SetDisplayConfig(
        (UINT32)outPaths.size(), outPaths.data(),
        (UINT32)outModes.size(), outModes.data(),
        SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_VALIDATE
    );
    if (result != ERROR_SUCCESS) {
        std::wcout << L"Profile did not validate. Error: " << result << std::endl;
        return result;
    }

    result = SetDisplayConfig(
        (UINT32)outPaths.size(), outPaths.data(),
        (UINT32)outModes.size(), outModes.data(),
        SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_APPLY | SDC_SAVE_TO_DATABASE
    );

    if (result == ERROR_SUCCESS) {
        std::wcout << L"Done." << std::endl;
        return 0;
    }
    std::wcout << L"Failed. Error: " << result << std::endl;
    return result;
}

int GenerateLaunchers() {
    // display_toggle.exeのパスを取得
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring exeDir(exePath);
    size_t pos = exeDir.find_last_of(L"\\/");
    if (pos != std::wstring::npos) exeDir = exeDir.substr(0, pos);

    std::wstring toggleExe = exeDir + L"\\display_toggle.exe";

    CreateDirectoryW(L"bin", nullptr);
    CreateDirectoryW(L"bin\\individual", nullptr);

    // display_toggle.exeをbin/individual/にコピー
    std::wstring binToggleExe = L"bin\\individual\\display_toggle.exe";
    // Try dist/ first, then same directory as launcher host
    if (!CopyFileW(L"dist\\display_toggle.exe", binToggleExe.c_str(), FALSE)) {
        CopyFileW(toggleExe.c_str(), binToggleExe.c_str(), FALSE);
    }

    WIN32_FIND_DATAW findData;
    std::wstring profilesDir = GetDataDir() + L"profiles\\";
    std::wstring searchPath = profilesDir + L"*.bin";
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);
    if (hFind == INVALID_HANDLE_VALUE) {
        std::wcout << L"No profiles found." << std::endl;
        return 1;
    }

    int count = 0;
    do {
        std::wstring filename = findData.cFileName;
        std::wstring name = filename.substr(0, filename.size() - 4);

        // "_"で始まるプロファイルはスキップ
        if (!IsValidProfileName(name)) continue;

        // プロファイル名をワイド文字リテラル用に16進エスケープ
        // A \x escape consumes all following hex digits, so close and
        // reopen the literal when a hex-digit character follows an escape.
        std::ostringstream nameHexEsc;
        nameHexEsc << "L\"";
        bool prevWasEscape = false;
        for (wchar_t wc : name) {
            bool isHexDigit = (wc >= L'0' && wc <= L'9') || (wc >= L'a' && wc <= L'f') || (wc >= L'A' && wc <= L'F');
            if (prevWasEscape && isHexDigit) {
                nameHexEsc << "\" L\"";
            }
            if (wc >= 0x20 && wc < 0x7F && wc != '"' && wc != '\\') {
                nameHexEsc << static_cast<char>(wc);
                prevWasEscape = false;
            } else {
                nameHexEsc << "\\x" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned int>(wc);
                prevWasEscape = true;
            }
        }
        nameHexEsc << "\"";

        // ランチャーソースを生成
        std::wstring srcPath = L"bin\\individual\\" + name + L".cpp";
        std::wstring exePath = L"bin\\individual\\" + name + L".exe";

        std::ofstream src(srcPath.c_str());
        src << "#include <windows.h>" << std::endl;
        src << "#include <string>" << std::endl;
        src << "int main() {" << std::endl;
        src << "    const wchar_t profileName[] = " << nameHexEsc.str() << ";" << std::endl;
        src << "    wchar_t selfPath[MAX_PATH];" << std::endl;
        src << "    GetModuleFileNameW(NULL, selfPath, MAX_PATH);" << std::endl;
        src << "    std::wstring dir(selfPath);" << std::endl;
        src << "    size_t pos = dir.find_last_of(L\"\\\\/\");" << std::endl;
        src << "    if (pos != std::wstring::npos) dir = dir.substr(0, pos);" << std::endl;
        src << "    std::wstring cmd = dir + L\"\\\\display_toggle.exe load \\\"\" + std::wstring(profileName) + L\"\\\"\";" << std::endl;
        src << "    std::wstring parentDir = dir.substr(0, dir.find_last_of(L\"\\\\/\"));" << std::endl;
        src << "    std::wstring projectRoot = parentDir.substr(0, parentDir.find_last_of(L\"\\\\/\"));" << std::endl;
        src << "    STARTUPINFOW si = {sizeof(si)};" << std::endl;
        src << "    si.dwFlags = STARTF_USESHOWWINDOW;" << std::endl;
        src << "    si.wShowWindow = SW_HIDE;" << std::endl;
        src << "    PROCESS_INFORMATION pi;" << std::endl;
        src << "    if (!CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, projectRoot.c_str(), &si, &pi)) return 1;" << std::endl;
        src << "    WaitForSingleObject(pi.hProcess, INFINITE);" << std::endl;
        src << "    DWORD childExit = 1; GetExitCodeProcess(pi.hProcess, &childExit);" << std::endl;
        src << "    CloseHandle(pi.hProcess);" << std::endl;
        src << "    CloseHandle(pi.hThread);" << std::endl;
        src << "    return (int)childExit;" << std::endl;
        src << "}" << std::endl;
        src.close();

        // g++でコンパイル（cmdウィンドウを開かない）
        std::wstring compileCmd = L"g++ -o \"" + exePath + L"\" \"" + srcPath + L"\" -static -mwindows";
        STARTUPINFOW csi = {sizeof(csi)};
        csi.dwFlags = STARTF_USESHOWWINDOW;
        csi.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION cpi;
        int ret = 1;
        if (CreateProcessW(NULL, &compileCmd[0], NULL, NULL, FALSE,
                           CREATE_NO_WINDOW, NULL, NULL, &csi, &cpi)) {
            WaitForSingleObject(cpi.hProcess, INFINITE);
            DWORD exitCode = 1;
            GetExitCodeProcess(cpi.hProcess, &exitCode);
            ret = static_cast<int>(exitCode);
            CloseHandle(cpi.hProcess);
            CloseHandle(cpi.hThread);
        }

        // ソースファイルを削除
        _wremove(srcPath.c_str());

        if (ret == 0) {
            std::wcout << L"Generated: " << exePath << std::endl;
            count++;
        } else {
            std::wcout << L"Failed to compile: " << exePath << std::endl;
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);

    std::wcout << L"Generated " << count << L" launcher(s)." << std::endl;
    return (count > 0) ? 0 : 1;
}

// Resolve a user-supplied target spec to exactly one active path.
// Accepted forms:
//   "#<n>"           - the index shown by `list` (position in the
//                      QueryDisplayConfig path array)
//   "\\.\DISPLAY<n>" - the GDI device name shown by `list`
//                      (a bare "DISPLAY<n>" is also accepted)
//   anything else    - substring of the friendly name; must match
//                      exactly one active target
// Returns the path index, -1 when nothing matches, or -2 when the spec
// matches several targets (the candidates are printed in that case).
static int ResolveActiveTarget(const std::vector<DISPLAYCONFIG_PATH_INFO>& allPaths,
                               const std::wstring& spec) {
    struct Candidate {
        int pathIndex;
        std::wstring name;
        std::wstring gdi;
        TargetKey key;
    };
    std::vector<Candidate> active;
    for (UINT32 i = 0; i < (UINT32)allPaths.size(); i++) {
        if (!(allPaths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        Candidate c;
        c.pathIndex = (int)i;
        c.key.adapter = ((int64_t)allPaths[i].targetInfo.adapterId.HighPart << 32)
                        | (uint32_t)allPaths[i].targetInfo.adapterId.LowPart;
        c.key.id = allPaths[i].targetInfo.id;
        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = allPaths[i].targetInfo.adapterId;
        targetName.header.id = allPaths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS)
            c.name = targetName.monitorFriendlyDeviceName;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
        sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        sourceName.header.size = sizeof(sourceName);
        sourceName.header.adapterId = allPaths[i].sourceInfo.adapterId;
        sourceName.header.id = allPaths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&sourceName.header) == ERROR_SUCCESS)
            c.gdi = sourceName.viewGdiDeviceName;
        active.push_back(c);
    }

    auto iequals = [](const std::wstring& a, const std::wstring& b) {
        if (a.size() != b.size()) return false;
        for (size_t k = 0; k < a.size(); k++)
            if (towlower(a[k]) != towlower(b[k])) return false;
        return true;
    };
    auto printCandidates = [](const std::vector<const Candidate*>& cands) {
        std::wcout << L"Target matches " << cands.size()
                   << L" active displays:" << std::endl;
        for (auto* c : cands)
            std::wcout << L"  [" << c->pathIndex << L"] " << c->name
                       << L"  (GDI: " << c->gdi << L")" << std::endl;
        std::wcout << L"Specify one by #<index> or GDI name." << std::endl;
    };

    // "#<n>" form: the index printed by `list`.
    if (spec.size() > 1 && spec[0] == L'#') {
        wchar_t* end = nullptr;
        long n = wcstol(spec.c_str() + 1, &end, 10);
        if (end && *end == L'\0' && n >= 0) {
            for (auto& c : active)
                if (c.pathIndex == (int)n) return c.pathIndex;
            return -1;
        }
    }

    // GDI device name form. The bare DISPLAY<n> form counts only
    // when the suffix is entirely numeric; anything else that
    // merely starts with "Display" (e.g. a "DisplayLink" friendly
    // name) must fall through to friendly-name matching.
    std::wstring gdiSpec = spec;
    if (gdiSpec.find(L'\\') == std::wstring::npos && gdiSpec.size() > 7 &&
        iequals(gdiSpec.substr(0, 7), L"DISPLAY")) {
        bool numericSuffix = true;
        for (size_t k = 7; k < gdiSpec.size(); k++)
            if (!iswdigit(gdiSpec[k])) { numericSuffix = false; break; }
        if (numericSuffix)
            gdiSpec = L"\\\\.\\" + gdiSpec;
    }
    if (gdiSpec.find(L'\\') != std::wstring::npos) {
        std::map<TargetKey, const Candidate*> byTarget;
        for (auto& c : active)
            if (!c.gdi.empty() && iequals(c.gdi, gdiSpec))
                byTarget.emplace(c.key, &c);
        if (byTarget.empty()) return -1;
        if (byTarget.size() == 1) return byTarget.begin()->second->pathIndex;
        std::vector<const Candidate*> cands;
        for (auto& [key, c] : byTarget) cands.push_back(c);
        printCandidates(cands);
        return -2;
    }

    // Friendly-name substring form, deduplicated by target (QDC_ALL_PATHS
    // can return several paths for one target).
    std::map<TargetKey, const Candidate*> byTarget;
    for (auto& c : active)
        if (c.name.find(spec) != std::wstring::npos)
            byTarget.emplace(c.key, &c);
    if (byTarget.empty()) return -1;
    if (byTarget.size() == 1) return byTarget.begin()->second->pathIndex;
    std::vector<const Candidate*> cands;
    for (auto& [key, c] : byTarget) cands.push_back(c);
    printCandidates(cands);
    return -2;
}

int SetPrimaryDisplay(const std::wstring& targetPart) {
    if (targetPart.empty()) {
        std::wcout << L"Target display name must not be empty." << std::endl;
        return 1;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> allPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> allModes;
    if (!QueryAllPaths(allPaths, allModes)) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }

    int targetPathIndex = ResolveActiveTarget(allPaths, targetPart);
    if (targetPathIndex == -1) {
        std::wcout << L"Target display not found or not active." << std::endl;
        return 1;
    }
    if (targetPathIndex == -2) return 1;

    // The primary display is the one whose source position is (0,0).
    // Shift every active source mode by the target's position.
    auto& targetPath = allPaths[targetPathIndex];
    UINT32 targetModeIdx = targetPath.sourceInfo.modeInfoIdx;
    if (targetModeIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID ||
        targetModeIdx >= allModes.size() ||
        allModes[targetModeIdx].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
        std::wcout << L"Target display has no source mode." << std::endl;
        return 1;
    }
    LONG dx = allModes[targetModeIdx].sourceMode.position.x;
    LONG dy = allModes[targetModeIdx].sourceMode.position.y;
    if (dx == 0 && dy == 0) {
        std::wcout << L"Already the primary display." << std::endl;
        return 0;
    }
    std::set<UINT32> shiftedModes;
    for (auto& path : allPaths) {
        if (!(path.flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        UINT32 idx = path.sourceInfo.modeInfoIdx;
        if (idx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID || idx >= allModes.size())
            continue;
        if (allModes[idx].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            continue;
        if (!shiftedModes.insert(idx).second) continue;  // clone paths share a mode
        allModes[idx].sourceMode.position.x -= dx;
        allModes[idx].sourceMode.position.y -= dy;
    }

    const UINT flags = SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE;
    LONG v = SetDisplayConfig((UINT32)allPaths.size(), allPaths.data(),
                              (UINT32)allModes.size(), allModes.data(),
                              flags | SDC_VALIDATE);
    if (v != ERROR_SUCCESS) {
        std::wcout << L"SetDisplayConfig validate failed. Error: " << v << std::endl;
        return (int)v;
    }
    LONG result = SetDisplayConfig((UINT32)allPaths.size(), allPaths.data(),
                                   (UINT32)allModes.size(), allModes.data(),
                                   flags | SDC_APPLY);
    if (result == ERROR_SUCCESS) {
        std::wcout << L"Primary display changed." << std::endl;
        return 0;
    }
    std::wcout << L"Failed. Error: " << result << std::endl;
    return (int)result;
}

int DisableDisplay(const std::wstring& targetPart) {
    if (targetPart.empty()) {
        std::wcout << L"Target display name must not be empty." << std::endl;
        return 1;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> allPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> allModes;
    if (!QueryAllPaths(allPaths, allModes)) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }
    UINT32 allPathCount = (UINT32)allPaths.size();
    UINT32 allModeCount = (UINT32)allModes.size();

    // Count distinct targets, not paths: QDC_ALL_PATHS can return several
    // paths for one physical target (clone/duplicate topologies).
    int targetIndex = -1;
    std::set<TargetKey> activeTargets;
    for (UINT32 i = 0; i < allPathCount; i++) {
        if (!(allPaths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        TargetKey key;
        key.adapter = ((int64_t)allPaths[i].targetInfo.adapterId.HighPart << 32)
                      | (uint32_t)allPaths[i].targetInfo.adapterId.LowPart;
        key.id = allPaths[i].targetInfo.id;
        activeTargets.insert(key);
    }
    int activeCount = (int)activeTargets.size();
    targetIndex = ResolveActiveTarget(allPaths, targetPart);
    if (targetIndex == -1) {
        std::wcout << L"Target display not found or already inactive." << std::endl;
        return 1;
    }
    if (targetIndex == -2) return 1;
    if (activeCount <= 1) {
        std::wcout << L"Refusing to disable the only active display." << std::endl;
        return 1;
    }

    {
        TargetKey targetKey;
        targetKey.adapter = ((int64_t)allPaths[targetIndex].targetInfo.adapterId.HighPart << 32)
                            | (uint32_t)allPaths[targetIndex].targetInfo.adapterId.LowPart;
        targetKey.id = allPaths[targetIndex].targetInfo.id;
        for (auto& path : allPaths) {
            TargetKey key;
            key.adapter = ((int64_t)path.targetInfo.adapterId.HighPart << 32)
                          | (uint32_t)path.targetInfo.adapterId.LowPart;
            key.id = path.targetInfo.id;
            if (key.adapter == targetKey.adapter && key.id == targetKey.id)
                path.flags &= ~DISPLAYCONFIG_PATH_ACTIVE;
        }
    }

    LONG result = SetDisplayConfig(
        allPathCount, allPaths.data(),
        allModeCount, allModes.data(),
        SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE
    );

    if (result == ERROR_SUCCESS) {
        std::wcout << L"Disabled." << std::endl;
        return 0;
    } else {
        std::wcout << L"Failed. Error: " << result << std::endl;
        return 1;
    }
}

std::vector<ProfileInfo> GetProfileList() {
    std::vector<ProfileInfo> result;
    std::wstring profilesDir = GetDataDir() + L"profiles\\";
    CreateDirectoryW(profilesDir.c_str(), nullptr);
    std::wstring searchPath = profilesDir + L"*.bin";
    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);
    if (hFind == INVALID_HANDLE_VALUE) return result;

    do {
        std::wstring filename = findData.cFileName;
        std::wstring name = filename.substr(0, filename.size() - 4);

        std::wstring filepath = GetProfilePath(name);
        std::vector<DISPLAYCONFIG_PATH_INFO> paths;
        std::vector<DISPLAYCONFIG_MODE_INFO> modes;

        if (LoadSavedState(paths, modes, filepath)) {
            // Count only active paths with valid source modes
            size_t realCount = 0;
            for (auto& p : paths) {
                if (!(p.flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
                if (p.sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                    p.sourceInfo.modeInfoIdx < modes.size()) {
                    auto& mode = modes[p.sourceInfo.modeInfoIdx];
                    if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                        mode.sourceMode.width > 0) {
                        realCount++;
                    }
                }
            }
            result.push_back({name, realCount});
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);
    return result;
}

std::vector<DisplayInfo> GetProfileDisplayList(const std::wstring& name) {
    std::vector<DisplayInfo> result;
    std::wstring filepath = GetProfilePath(name);
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    std::vector<std::wstring> names;

    if (!LoadSavedState(paths, modes, filepath, &names)) return result;

    for (size_t i = 0; i < paths.size(); i++) {
        if (!(paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        DisplayInfo info = {};
        info.friendlyName = (i < names.size()) ? names[i] : L"Unknown";
        info.key.adapter = ((int64_t)paths[i].targetInfo.adapterId.HighPart << 32)
                           | (uint32_t)paths[i].targetInfo.adapterId.LowPart;
        info.key.id = paths[i].targetInfo.id;

        if (paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            paths[i].sourceInfo.modeInfoIdx < modes.size()) {
            auto& mode = modes[paths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
                mode.sourceMode.width > 0) {
                info.x = mode.sourceMode.position.x;
                info.y = mode.sourceMode.position.y;
                info.width = mode.sourceMode.width;
                info.height = mode.sourceMode.height;
                result.push_back(info);
            }
        }
    }
    return result;
}

std::vector<DisplayInfo> GetCurrentDisplayList() {
    std::vector<DisplayInfo> result;

    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    if (!QueryAllPaths(paths, modes))
        return result;
    UINT32 pathCount = (UINT32)paths.size();
    UINT32 modeCount = (UINT32)modes.size();

    // Get friendly names and filter phantom paths, deduplicate by target
    std::map<TargetKey, UINT32> targetMap;
    std::vector<std::wstring> names(pathCount);

    for (UINT32 i = 0; i < pathCount; i++) {
        names[i] = BestFriendlyName(paths[i]);

        // Only displays that are actually on belong in the
        // current list. Inactive paths for remembered monitors
        // used to be kept when they had a name; they piled up
        // at the origin with no position, shifting every real
        // display's index (tiles numbered 10, 13, 14) and
        // exposing the stage's bounds to stale sizes.
        bool isActive = (paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
        if (!isActive) continue;

        TargetKey key;
        key.adapter = ((int64_t)paths[i].targetInfo.adapterId.HighPart << 32)
                      | (uint32_t)paths[i].targetInfo.adapterId.LowPart;
        key.id = paths[i].targetInfo.id;

        auto it = targetMap.find(key);
        if (it == targetMap.end()) {
            targetMap[key] = i;
        } else {
            UINT32 prevIdx = it->second;
            bool prevActive = (paths[prevIdx].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
            if (isActive && !prevActive) {
                targetMap[key] = i;
            } else if (isActive == prevActive) {
                bool prevHasSource = paths[prevIdx].sourceInfo.modeInfoIdx
                                     != DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                bool curHasSource = paths[i].sourceInfo.modeInfoIdx
                                    != DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                if (curHasSource && !prevHasSource) {
                    targetMap[key] = i;
                }
            }
        }
    }

    for (auto& [key, pathIdx] : targetMap) {
        DisplayInfo info = {};
        info.friendlyName = names[pathIdx];
        info.key = key;
        bool isActive = (paths[pathIdx].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;

        // For active monitors, use CCD source mode for position and resolution
        if (isActive &&
            paths[pathIdx].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            paths[pathIdx].sourceInfo.modeInfoIdx < modeCount) {
            auto& mode = modes[paths[pathIdx].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                info.x = mode.sourceMode.position.x;
                info.y = mode.sourceMode.position.y;
                info.width = mode.sourceMode.width;
                info.height = mode.sourceMode.height;
            }
        }

        // Fallback: CCD target mode for resolution
        if (info.width == 0 && info.height == 0) {
            if (paths[pathIdx].targetInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
                paths[pathIdx].targetInfo.modeInfoIdx < modeCount) {
                auto& mode = modes[paths[pathIdx].targetInfo.modeInfoIdx];
                if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
                    info.width = mode.targetMode.targetVideoSignalInfo.activeSize.cx;
                    info.height = mode.targetMode.targetVideoSignalInfo.activeSize.cy;
                }
            }
        }

        // Final resort: query preferred (native) mode from driver
        if (info.width == 0 && info.height == 0) {
            struct {
                DISPLAYCONFIG_DEVICE_INFO_HEADER header;
                UINT32 width;
                UINT32 height;
                DISPLAYCONFIG_VIDEO_SIGNAL_INFO targetVideoSignalInfo;
            } preferredMode = {};
            // Undocumented: type 8 retrieves preferred (native) resolution when standard modes are unavailable
            preferredMode.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)8;
            preferredMode.header.size = sizeof(preferredMode);
            preferredMode.header.adapterId = paths[pathIdx].targetInfo.adapterId;
            preferredMode.header.id = paths[pathIdx].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&preferredMode.header) == ERROR_SUCCESS) {
                info.width = preferredMode.width;
                info.height = preferredMode.height;
            }
        }

        result.push_back(info);
    }

    // Visual order - rows top to bottom, left to right within
    // a row - so the index a display is referred by (the tile
    // number, the CLI's #) matches where it sits.
    std::sort(result.begin(), result.end(),
              [](const DisplayInfo& a, const DisplayInfo& b) {
                  if (a.y != b.y) return a.y < b.y;
                  return a.x < b.x;
              });

    return result;
}

int SaveModifiedProfile(const std::wstring& name,
                        const std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                        const std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                        const std::vector<std::wstring>& names) {
    std::wstring filepath = GetProfilePath(name);
    if (SaveCurrentState(paths, modes, filepath, names)) {
        return 0;
    }
    return 1;
}

bool ProfileExists(const std::wstring& name) {
    std::wstring filepath = GetProfilePath(name);
    DWORD attrs = GetFileAttributesW(filepath.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY));
}

bool ReadProfileBinary(const std::wstring& name, std::vector<unsigned char>& data) {
    std::wstring filepath = GetProfilePath(name);
    std::ifstream file(filepath.c_str(), std::ios::binary | std::ios::ate);
    if (!file) return false;
    auto size = file.tellg();
    if (size < 0 || size > 64 * 1024 * 1024) return false;
    file.seekg(0, std::ios::beg);
    data.resize((size_t)size);
    file.read(reinterpret_cast<char*>(data.data()), size);
    return file.good();
}

int CopyProfile(const std::wstring& srcName, const std::wstring& dstName) {
    if (!IsValidProfileName(dstName)) return 1;
    std::wstring srcPath = GetProfilePath(srcName);
    std::wstring dstPath = GetProfilePath(dstName);
    // Fail if the destination exists, matching RenameProfile; callers that
    // want an overwrite must snapshot/delete explicitly (history).
    if (!CopyFileW(srcPath.c_str(), dstPath.c_str(), TRUE)) {
        return 1;
    }
    return 0;
}

int RenameProfile(const std::wstring& oldName, const std::wstring& newName) {
    if (!IsValidProfileName(newName)) return 1;
    std::wstring oldPath = GetProfilePath(oldName);
    std::wstring newPath = GetProfilePath(newName);
    if (!MoveFileW(oldPath.c_str(), newPath.c_str())) {
        return 1;
    }
    return 0;
}

int DeleteProfile(const std::wstring& name) {
    if (HasTraversalRisk(name)) return 1;
    std::wstring filepath = GetProfilePath(name);
    if (!DeleteFileW(filepath.c_str())) {
        return 1;
    }
    return 0;
}

#ifndef BUILD_GUI

void PrintUsage() {
    std::wcout << L"Usage: display_toggle.exe <command> [args]" << std::endl;
    std::wcout << std::endl;
    std::wcout << L"Commands:" << std::endl;
    std::wcout << L"  list                 - Show active displays" << std::endl;
    std::wcout << L"  profiles             - List saved profiles" << std::endl;
    std::wcout << L"  save <name>          - Save current config as profile" << std::endl;
    std::wcout << L"  load <name>          - Load and apply a profile" << std::endl;
    std::wcout << L"  disable <target>     - Disable display" << std::endl;
    std::wcout << L"  primary <target>     - Make display the primary (main) display" << std::endl;
    std::wcout << L"  generate             - Generate launcher exe for each profile in bin/" << std::endl;
    std::wcout << std::endl;
    std::wcout << L"Target: Friendly Name (partial match, e.g. \"VG270\"), #<index>, or" << std::endl;
    std::wcout << L"        GDI name (\\\\.\\DISPLAY<n>) - index and GDI name are shown by 'list'." << std::endl;
}

int main() {
    int argc;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (!argv || argc < 2) {
        PrintUsage();
        LocalFree(argv);
        return 1;
    }

    std::wstring command = argv[1];
    int result = 0;

    if (command == L"list") {
        result = ListDisplays();
    } else if (command == L"profiles") {
        result = ListProfiles();
    } else if (command == L"save") {
        if (argc < 3) {
            std::wcout << L"Error: profile name required." << std::endl;
            result = 1;
        } else {
            result = SaveProfile(argv[2]);
        }
    } else if (command == L"load") {
        if (argc < 3) {
            std::wcout << L"Error: profile name required." << std::endl;
            result = 1;
        } else {
            result = LoadProfile(argv[2]);
        }
    } else if (command == L"primary") {
        if (argc < 3) {
            std::wcout << L"Error: target required." << std::endl;
            result = 1;
        } else {
            result = SetPrimaryDisplay(argv[2]);
        }
    } else if (command == L"generate") {
        result = GenerateLaunchers();
    } else if (command == L"disable") {
        if (argc < 3) {
            std::wcout << L"Error: target required." << std::endl;
            result = 1;
        } else {
            result = DisableDisplay(argv[2]);
        }
    } else {
        std::wcout << L"Unknown command: " << command << std::endl;
        PrintUsage();
        result = 1;
    }

    LocalFree(argv);
    return result;
}
#endif // BUILD_GUI