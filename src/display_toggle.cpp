#include <windows.h>
#include <shlobj.h>
#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <iomanip>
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

std::wstring GetProfilePath(const std::wstring& name) {
    if (HasPathSeparator(name)) {
        return name;
    }
    return GetDataDir() + L"profiles\\" + name + L".bin";
}

bool SaveCurrentState(const std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                      const std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                      const std::wstring& filepath,
                      const std::vector<std::wstring>& names) {
    // Write to temp file first, then rename for atomic save
    std::wstring tmpPath = filepath + L".tmp";
    std::ofstream file(tmpPath.c_str(), std::ios::binary);
    if (!file) {
        std::wcout << L"Failed to open file: " << tmpPath << std::endl;
        return false;
    }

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
    std::ifstream file(filepath.c_str(), std::ios::binary);
    if (!file) return false;

    size_t pathCount, modeCount;
    file.read(reinterpret_cast<char*>(&pathCount), sizeof(pathCount));
    file.read(reinterpret_cast<char*>(&modeCount), sizeof(modeCount));
    if (!file) return false;

    // Read friendly names
    size_t nameCount = 0;
    auto nameCountPos = file.tellg();
    file.read(reinterpret_cast<char*>(&nameCount), sizeof(nameCount));

    if (names) names->clear();

    // nameCount > pathCount means old format (no names section)
    // Old format: pathCount, modeCount, paths[], modes[]
    // New format: pathCount, modeCount, nameCount, names[], paths[], modes[]
    if (nameCount > pathCount) {
        // Old format - no names, seek back
        file.seekg(nameCountPos);
    } else {
        for (size_t i = 0; i < nameCount; i++) {
            size_t len = 0;
            file.read(reinterpret_cast<char*>(&len), sizeof(len));
            if (!file || len > 256) {
                // Corrupted name data, treat as old format
                file.clear();
                file.seekg(nameCountPos);
                if (names) names->clear();
                break;
            }
            std::wstring ws(len, L'\0');
            file.read(reinterpret_cast<char*>(&ws[0]), len * sizeof(wchar_t));
            if (names) names->push_back(ws);
        }
    }

    paths.resize(pathCount);
    modes.resize(modeCount);
    file.read(reinterpret_cast<char*>(paths.data()), pathCount * sizeof(DISPLAYCONFIG_PATH_INFO));
    file.read(reinterpret_cast<char*>(modes.data()), modeCount * sizeof(DISPLAYCONFIG_MODE_INFO));

    return file.good();
}

int ListDisplays() {
    UINT32 pathCount, modeCount;

    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
        std::wcout << L"GetDisplayConfigBufferSizes failed." << std::endl;
        return 1;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);

    if (QueryDisplayConfig(QDC_ALL_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }

    std::wcout << L"Active Displays:" << std::endl;
    std::wcout << L"==========================================" << std::endl;

    for (UINT32 i = 0; i < pathCount; ++i) {
        if (!(paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;

        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = paths[i].targetInfo.adapterId;
        targetName.header.id = paths[i].targetInfo.id;

        std::wstring friendlyName = L"Unknown";
        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            friendlyName = targetName.monitorFriendlyDeviceName;
        }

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
            std::wcout << L"  " << name << L" (" << paths.size() << L" displays)" << std::endl;
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);
    return 0;
}

int SaveProfile(const std::wstring& name) {
    UINT32 pathCount, modeCount;

    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
        std::wcout << L"GetDisplayConfigBufferSizes failed." << std::endl;
        return 1;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> allPaths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> allModes(modeCount);

    if (QueryDisplayConfig(QDC_ALL_PATHS, &pathCount, allPaths.data(), &modeCount, allModes.data(), nullptr) != ERROR_SUCCESS) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }
    allPaths.resize(pathCount);
    allModes.resize(modeCount);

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
        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = p.targetInfo.adapterId;
        targetName.header.id = p.targetInfo.id;

        std::wstring fn = L"Unknown";
        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            fn = targetName.monitorFriendlyDeviceName;
        }
        friendlyNames.push_back(fn);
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
    std::wstring filepath = GetProfilePath(name);
    std::vector<DISPLAYCONFIG_PATH_INFO> savedPaths;
    std::vector<DISPLAYCONFIG_MODE_INFO> savedModes;
    std::vector<std::wstring> savedNames;

    if (!LoadSavedState(savedPaths, savedModes, filepath, &savedNames)) {
        std::wcout << L"Profile '" << name << L"' not found." << std::endl;
        return -1;
    }

    std::wcout << L"Loading profile '" << name << L"' (" << savedPaths.size() << L" paths, " << savedModes.size() << L" modes)..." << std::endl;

    // Get current display configuration (all paths including inactive)
    UINT32 curPathCount, curModeCount;
    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &curPathCount, &curModeCount) != ERROR_SUCCESS) {
        return -2;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> curPaths(curPathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> curModes(curModeCount);

    if (QueryDisplayConfig(QDC_ALL_PATHS, &curPathCount, curPaths.data(),
                           &curModeCount, curModes.data(), nullptr) != ERROR_SUCCESS) {
        return -3;
    }
    curPaths.resize(curPathCount);
    curModes.resize(curModeCount);

    // Build saved display info from profile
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

    // Convert to MonitorPos for coord_util operations
    std::vector<MonitorPos> positions;
    for (auto& sd : saved) {
        positions.push_back({sd.x, sd.y, sd.width, sd.height});
    }

    // Normalize saved positions: min -> (0,0)
    NormalizePositions(positions);

    // Close small gaps between monitors (threshold: 50px)
    SnapGaps(positions);

    // Re-normalize after snapping
    NormalizePositions(positions);

    // Ensure at least one monitor starts at (0,0)
    EnsurePrimaryDisplay(positions);

    // Write back positions to saved
    for (size_t i = 0; i < saved.size() && i < positions.size(); i++) {
        saved[i].x = positions[i].x;
        saved[i].y = positions[i].y;
    }

    // Apply positions to current paths by matching friendly names
    // Handles both active and inactive paths - inactive paths get activated
    for (UINT32 i = 0; i < curPathCount; i++) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = curPaths[i].targetInfo.adapterId;
        targetName.header.id = curPaths[i].targetInfo.id;

        std::wstring fn = L"Unknown";
        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            fn = targetName.monitorFriendlyDeviceName;
        }

        for (auto& sd : saved) {
            if (sd.matched) continue;
            if (sd.name != fn) continue;
            if (sd.width == 0) continue;

            // Activate the path
            curPaths[i].flags |= DISPLAYCONFIG_PATH_ACTIVE;

            // Update or create source mode with saved position
            UINT32 sourceIdx = curPaths[i].sourceInfo.modeInfoIdx;
            if (sourceIdx == DISPLAYCONFIG_PATH_MODE_IDX_INVALID || sourceIdx >= curModeCount) {
                // Create new source mode for this path
                DISPLAYCONFIG_MODE_INFO newMode = {};
                newMode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
                newMode.adapterId = curPaths[i].sourceInfo.adapterId;
                newMode.id = curPaths[i].sourceInfo.id;
                newMode.sourceMode.width = (UINT32)sd.width;
                newMode.sourceMode.height = (UINT32)sd.height;
                newMode.sourceMode.position.x = sd.x;
                newMode.sourceMode.position.y = sd.y;

                sourceIdx = (UINT32)curModes.size();
                curModes.push_back(newMode);
                curModeCount = (UINT32)curModes.size();
                curPaths[i].sourceInfo.modeInfoIdx = sourceIdx;
            } else {
                auto& mode = curModes[sourceIdx];
                if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                    mode.sourceMode.position.x = sd.x;
                    mode.sourceMode.position.y = sd.y;
                }
            }
            sd.matched = true;
            break;
        }
    }

    LONG result = SetDisplayConfig(
        curPathCount, curPaths.data(),
        curModeCount, curModes.data(),
        SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE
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
        std::ostringstream nameHexEsc;
        nameHexEsc << "L\"";
        for (wchar_t wc : name) {
            if (wc >= 0x20 && wc < 0x7F && wc != '"' && wc != '\\') {
                nameHexEsc << static_cast<char>(wc);
            } else {
                nameHexEsc << "\\x" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned int>(wc);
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
        src << "    CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, projectRoot.c_str(), &si, &pi);" << std::endl;
        src << "    WaitForSingleObject(pi.hProcess, INFINITE);" << std::endl;
        src << "    CloseHandle(pi.hProcess);" << std::endl;
        src << "    CloseHandle(pi.hThread);" << std::endl;
        src << "    return 0;" << std::endl;
        src << "}" << std::endl;
        src.close();

        // g++でコンパイル
        std::wstring compileCmd = L"g++ -o \"" + exePath + L"\" \"" + srcPath + L"\" -static -mwindows";
        int ret = _wsystem(compileCmd.c_str());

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

int DisableDisplay(const std::wstring& targetPart) {
    UINT32 allPathCount, allModeCount;
    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &allPathCount, &allModeCount) != ERROR_SUCCESS) {
        std::wcout << L"GetDisplayConfigBufferSizes failed." << std::endl;
        return 1;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> allPaths(allPathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> allModes(allModeCount);

    if (QueryDisplayConfig(QDC_ALL_PATHS, &allPathCount, allPaths.data(), &allModeCount, allModes.data(), nullptr) != ERROR_SUCCESS) {
        std::wcout << L"QueryDisplayConfig failed." << std::endl;
        return 1;
    }
    allPaths.resize(allPathCount);
    allModes.resize(allModeCount);

    int targetIndex = -1;
    for (UINT32 i = 0; i < allPathCount; i++) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = allPaths[i].targetInfo.adapterId;
        targetName.header.id = allPaths[i].targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            std::wstring friendlyName = targetName.monitorFriendlyDeviceName;
            if (friendlyName.find(targetPart) != std::wstring::npos) {
                if (allPaths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) {
                    targetIndex = i;
                    break;
                }
            }
        }
    }

    if (targetIndex == -1) {
        std::wcout << L"Target display not found or already inactive." << std::endl;
        return 1;
    }

    allPaths[targetIndex].flags &= ~DISPLAYCONFIG_PATH_ACTIVE;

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
            result.push_back({name, paths.size()});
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
        DisplayInfo info = {};
        info.friendlyName = (i < names.size()) ? names[i] : L"Unknown";

        if (paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            paths[i].sourceInfo.modeInfoIdx < modes.size()) {
            auto& mode = modes[paths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                info.x = mode.sourceMode.position.x;
                info.y = mode.sourceMode.position.y;
                info.width = mode.sourceMode.width;
                info.height = mode.sourceMode.height;
            }
        }
        result.push_back(info);
    }
    return result;
}

std::vector<DisplayInfo> GetCurrentDisplayList() {
    std::vector<DisplayInfo> result;

    UINT32 pathCount, modeCount;
    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        return result;

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);

    if (QueryDisplayConfig(QDC_ALL_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
        return result;

    paths.resize(pathCount);
    modes.resize(modeCount);

    for (UINT32 i = 0; i < pathCount; i++) {
        if (!(paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;

        DisplayInfo info = {};

        DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
        targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        targetName.header.size = sizeof(targetName);
        targetName.header.adapterId = paths[i].targetInfo.adapterId;
        targetName.header.id = paths[i].targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&targetName.header) == ERROR_SUCCESS) {
            info.friendlyName = targetName.monitorFriendlyDeviceName;
        } else {
            info.friendlyName = L"Unknown";
        }

        if (paths[i].sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            paths[i].sourceInfo.modeInfoIdx < modeCount) {
            auto& mode = modes[paths[i].sourceInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                info.x = mode.sourceMode.position.x;
                info.y = mode.sourceMode.position.y;
                info.width = mode.sourceMode.width;
                info.height = mode.sourceMode.height;
            }
        }

        result.push_back(info);
    }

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
    file.seekg(0, std::ios::beg);
    data.resize((size_t)size);
    file.read(reinterpret_cast<char*>(data.data()), size);
    return file.good();
}

int CopyProfile(const std::wstring& srcName, const std::wstring& dstName) {
    std::wstring srcPath = GetProfilePath(srcName);
    std::wstring dstPath = GetProfilePath(dstName);
    if (!CopyFileW(srcPath.c_str(), dstPath.c_str(), FALSE)) {
        return 1;
    }
    return 0;
}

int RenameProfile(const std::wstring& oldName, const std::wstring& newName) {
    std::wstring oldPath = GetProfilePath(oldName);
    std::wstring newPath = GetProfilePath(newName);
    if (!MoveFileW(oldPath.c_str(), newPath.c_str())) {
        return 1;
    }
    return 0;
}

int DeleteProfile(const std::wstring& name) {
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
    std::wcout << L"  generate             - Generate launcher exe for each profile in bin/" << std::endl;
    std::wcout << std::endl;
    std::wcout << L"Target: Partial match of Friendly Name (e.g., \"LG\", \"VG270\")" << std::endl;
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