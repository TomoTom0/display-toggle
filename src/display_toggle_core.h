#pragma once

#include <windows.h>
#include <vector>
#include <string>

std::wstring GetDataDir();

std::wstring GetProfilePath(const std::wstring& name);
bool SaveCurrentState(const std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                      const std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                      const std::wstring& filepath,
                      const std::vector<std::wstring>& names = {});
bool LoadSavedState(std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                    std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                    const std::wstring& filepath,
                    std::vector<std::wstring>* names = nullptr);
int ListDisplays();
int ListProfiles();
int SaveProfile(const std::wstring& name);
int LoadProfile(const std::wstring& name);
int GenerateLaunchers();
int DisableDisplay(const std::wstring& targetPart);
int SetPrimaryDisplay(const std::wstring& targetPart);

struct ProfileInfo {
    std::wstring name;
    size_t displayCount;
};
std::vector<ProfileInfo> GetProfileList();

struct DisplayInfo {
    std::wstring friendlyName;
    LONG x, y;
    LONG width, height;
};

std::vector<DisplayInfo> GetProfileDisplayList(const std::wstring& name);
std::vector<DisplayInfo> GetCurrentDisplayList();
int SaveModifiedProfile(const std::wstring& name,
                        const std::vector<DISPLAYCONFIG_PATH_INFO>& paths,
                        const std::vector<DISPLAYCONFIG_MODE_INFO>& modes,
                        const std::vector<std::wstring>& names);
int CopyProfile(const std::wstring& srcName, const std::wstring& dstName);
int RenameProfile(const std::wstring& oldName, const std::wstring& newName);
int DeleteProfile(const std::wstring& name);
bool ReadProfileBinary(const std::wstring& name, std::vector<unsigned char>& data);
bool ProfileExists(const std::wstring& name);
