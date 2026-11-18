#include "history.h"
#include "display_toggle_core.h"
#include "coord_util.h"
#include "json.hpp"
#include <windows.h>
#include <fstream>
#include <algorithm>
#include <ctime>
#include <cstdio>

static const wchar_t* HISTORY_DIR_SUFFIX = L"history\\";
static const wchar_t* HISTORY_META_NAME = L"history.json";
static const size_t MAX_ENTRIES = 50;

static std::wstring GetHistoryDir() {
    std::wstring dir = GetDataDir() + HISTORY_DIR_SUFFIX;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static std::wstring GetHistoryMetaPath() {
    return GetHistoryDir() + HISTORY_META_NAME;
}

static std::string WcsToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), (int)ws.size(), NULL, 0, NULL, NULL);
    if (len <= 0) return {};
    std::string result(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), (int)ws.size(), &result[0], len, NULL, NULL);
    return result;
}

static std::wstring Utf8ToWcs(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), NULL, 0);
    if (len <= 0) return {};
    std::wstring result(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &result[0], len);
    return result;
}

static std::vector<HistoryEntry> LoadMetadata() {
    std::ifstream file(GetHistoryMetaPath().c_str(), std::ios::binary);
    if (!file) return {};

    try {
        nlohmann::json j = nlohmann::json::parse(file);
        std::vector<HistoryEntry> entries;
        if (!j.is_array()) return {};

        for (const auto& item : j) {
            HistoryEntry entry = {};
            if (item.contains("id")) entry.id = Utf8ToWcs(item["id"].get<std::string>());
            if (item.contains("timestamp")) entry.timestamp = Utf8ToWcs(item["timestamp"].get<std::string>());
            if (item.contains("action")) {
                std::string act = item["action"].get<std::string>();
                entry.action = (act == "overwrite") ? HistoryAction::Overwrite : HistoryAction::Delete;
            }
            if (item.contains("profileName")) entry.profileName = Utf8ToWcs(item["profileName"].get<std::string>());
            if (item.contains("file")) entry.file = Utf8ToWcs(item["file"].get<std::string>());
            entries.push_back(entry);
        }
        return entries;
    } catch (...) {
        return {};
    }
}

static bool SaveMetadata(const std::vector<HistoryEntry>& entries) {
    nlohmann::json j = nlohmann::json::array();

    for (const auto& e : entries) {
        j.push_back({
            {"id", WcsToUtf8(e.id)},
            {"timestamp", WcsToUtf8(e.timestamp)},
            {"action", e.action == HistoryAction::Overwrite ? "overwrite" : "delete"},
            {"profileName", WcsToUtf8(e.profileName)},
            {"file", WcsToUtf8(e.file)}
        });
    }

    std::string jsonStr = j.dump(2);
    std::wstring tmpPath = GetHistoryMetaPath() + L".tmp";
    std::ofstream file(tmpPath.c_str(), std::ios::binary);
    if (!file) return false;
    file.write(jsonStr.data(), jsonStr.size());
    file.flush();
    if (!file.good()) {
        _wremove(tmpPath.c_str());
        return false;
    }
    file.close();
    std::wstring metaPath = GetHistoryMetaPath();
    if (!MoveFileExW(tmpPath.c_str(), metaPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        _wremove(tmpPath.c_str());
        return false;
    }
    return true;
}

// Values read from history.json are data, not paths: a file name coming
// from there must never be able to leave the history directory.
static bool IsSafeHistoryFileName(const std::wstring& name) {
    if (name.empty()) return false;
    if (name.find(L"\\") != std::wstring::npos) return false;
    if (name.find(L'/') != std::wstring::npos) return false;
    if (name.find(L':') != std::wstring::npos) return false;
    return true;
}

static std::wstring GetCurrentTimestamp() {
    SYSTEMTIME st;
    GetLocalTime(&st);

    wchar_t buf[64];
    swprintf_s(buf, L"%04d-%02d-%02dT%02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static std::wstring MakeHistoryFilename(const std::wstring& timestamp, const std::wstring& actionStr,
                                         const std::wstring& profileName) {
    // Build id: timestamp without separators + action + profileName
    std::wstring id;
    for (wchar_t c : timestamp) {
        if (c != L'-' && c != L':' && c != L'T') id += c;
    }
    id += L"_" + actionStr + L"_";

    // Sanitize profileName for filename
    for (wchar_t c : profileName) {
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' ||
            c == L'"' || c == L'<' || c == L'>' || c == L'|') {
            id += L'_';
        } else {
            id += c;
        }
    }

    return id + L".bin";
}

void HistoryInit() {
    CreateDirectoryW(GetDataDir().c_str(), nullptr);
    CreateDirectoryW(GetHistoryDir().c_str(), nullptr);
}

bool HistorySaveSnapshot(const std::wstring& profileName, HistoryAction action,
                         const std::vector<unsigned char>& data) {
    if (data.empty()) return false;

    HistoryInit();
    auto entries = LoadMetadata();

    // Duplicate check: compare with latest entry of same profileName
    for (auto& e : entries) {
        if (e.profileName == profileName) {
            std::vector<unsigned char> existing;
            if (HistoryLoadEntry(e.file, existing) && existing == data) {
                return false; // duplicate
            }
            break; // only check latest
        }
    }

    std::wstring timestamp = GetCurrentTimestamp();
    const wchar_t* actionStr = (action == HistoryAction::Overwrite) ? L"overwrite" : L"delete";
    std::wstring filename = MakeHistoryFilename(timestamp, actionStr, profileName);
    // Second-resolution timestamps collide when the same profile is
    // overwritten twice within one second; disambiguate instead of
    // silently replacing the earlier snapshot.
    {
        std::wstring base = filename.substr(0, filename.size() - 4);
        int suffix = 2;
        auto nameTaken = [&](const std::wstring& cand) {
            if (GetFileAttributesW((GetHistoryDir() + cand).c_str()) != INVALID_FILE_ATTRIBUTES)
                return true;
            for (auto& e : entries) if (e.file == cand) return true;
            return false;
        };
        while (nameTaken(filename)) {
            filename = base + L"_" + std::to_wstring(suffix++) + L".bin";
        }
    }

    // Save binary data (atomic write)
    std::wstring filepath = GetHistoryDir() + filename;
    std::wstring tmpPath = filepath + L".tmp";
    {
        std::ofstream file(tmpPath.c_str(), std::ios::binary);
        if (!file) return false;
        file.write(reinterpret_cast<const char*>(data.data()), data.size());
        file.flush();
        if (!file.good()) {
            _wremove(tmpPath.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmpPath.c_str(), filepath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        _wremove(tmpPath.c_str());
        return false;
    }

    // Add metadata entry at the beginning (newest first)
    HistoryEntry entry;
    entry.id = filename.substr(0, filename.size() - 4); // without .bin
    entry.timestamp = timestamp;
    entry.action = action;
    entry.profileName = profileName;
    entry.file = filename;

    entries.insert(entries.begin(), entry);

    // Cleanup old entries
    while (entries.size() > MAX_ENTRIES) {
        // Delete oldest file (only if the stored name is a safe file name)
        if (IsSafeHistoryFileName(entries.back().file)) {
            std::wstring oldFile = GetHistoryDir() + entries.back().file;
            _wremove(oldFile.c_str());
        }
        entries.pop_back();
    }

    return SaveMetadata(entries);
}

std::vector<HistoryEntry> HistoryGetEntries() {
    return LoadMetadata();
}

bool HistoryLoadEntry(const std::wstring& filename, std::vector<unsigned char>& data) {
    if (!IsSafeHistoryFileName(filename)) return false;
    std::wstring filepath = GetHistoryDir() + filename;
    std::ifstream file(filepath.c_str(), std::ios::binary | std::ios::ate);
    if (!file) return false;

    auto size = file.tellg();
    if (size < 0 || size > 64 * 1024 * 1024) return false;
    file.seekg(0, std::ios::beg);
    data.resize((size_t)size);
    file.read(reinterpret_cast<char*>(data.data()), size);
    return file.good();
}

bool HistoryRestore(const std::wstring& filename, const std::wstring& profileName) {
    // Restoring a legacy-named profile must keep working; reject only
    // names that could escape the profiles directory.
    if (profileName.empty() || profileName == L"." || profileName == L".." ||
        profileName.find(L'\\') != std::wstring::npos ||
        profileName.find(L'/') != std::wstring::npos ||
        profileName.find(L':') != std::wstring::npos) return false;
    std::vector<unsigned char> data;
    if (!HistoryLoadEntry(filename, data)) return false;

    std::wstring profilePath = GetDataDir() + L"profiles\\" + profileName + L".bin";
    CreateDirectoryW((GetDataDir() + L"profiles").c_str(), nullptr);
    std::wstring tmpPath = profilePath + L".tmp";
    std::ofstream file(tmpPath.c_str(), std::ios::binary);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(data.data()), data.size());
    file.flush();
    if (!file.good()) {
        _wremove(tmpPath.c_str());
        return false;
    }
    file.close();
    if (!MoveFileExW(tmpPath.c_str(), profilePath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        _wremove(tmpPath.c_str());
        return false;
    }
    return true;
}

void HistoryRemoveEntry(const std::wstring& id) {
    auto entries = LoadMetadata();
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (it->id == id) {
            if (IsSafeHistoryFileName(it->file)) {
                std::wstring filepath = GetHistoryDir() + it->file;
                _wremove(filepath.c_str());
            }
            entries.erase(it);
            break;
        }
    }
    SaveMetadata(entries);
}

void HistoryCleanup() {
    auto entries = LoadMetadata();
    while (entries.size() > MAX_ENTRIES) {
        if (IsSafeHistoryFileName(entries.back().file)) {
            std::wstring filepath = GetHistoryDir() + entries.back().file;
            _wremove(filepath.c_str());
        }
        entries.pop_back();
    }
    SaveMetadata(entries);
}
