#include "history.h"
#include "display_toggle_core.h"
#include <windows.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <ctime>
#include <cstdio>

static const wchar_t* HISTORY_DIR_SUFFIX = L"history\\";
static const wchar_t* HISTORY_META_NAME = L"history.json";
static const size_t MAX_ENTRIES = 50;

// Simple JSON parser/writer for history metadata
// Format: array of objects with id, timestamp, action, profileName, file

static std::wstring EscapeJson(const std::wstring& s) {
    std::wstring result;
    for (wchar_t c : s) {
        if (c == L'"') result += L"\\\"";
        else if (c == L'\\') result += L"\\\\";
        else result += c;
    }
    return result;
}

static std::wstring GetHistoryDir() {
    std::wstring dir = GetDataDir() + HISTORY_DIR_SUFFIX;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static std::wstring GetHistoryMetaPath() {
    return GetHistoryDir() + HISTORY_META_NAME;
}

static std::wstring ParseJsonString(const std::wstring& json, size_t& pos) {
    std::wstring result;
    if (pos >= json.size() || json[pos] != L'"') return result;
    pos++; // skip opening quote
    while (pos < json.size() && json[pos] != L'"') {
        if (json[pos] == L'\\' && pos + 1 < json.size()) {
            pos++;
            result += json[pos];
        } else {
            result += json[pos];
        }
        pos++;
    }
    if (pos < json.size()) pos++; // skip closing quote
    return result;
}

static void SkipWhitespace(const std::wstring& json, size_t& pos) {
    while (pos < json.size() && (json[pos] == L' ' || json[pos] == L'\n' || json[pos] == L'\r' || json[pos] == L'\t'))
        pos++;
}

static std::vector<HistoryEntry> ParseHistoryJson(const std::wstring& json) {
    std::vector<HistoryEntry> entries;
    size_t pos = 0;
    SkipWhitespace(json, pos);
    if (pos >= json.size() || json[pos] != L'[') return entries;
    pos++;

    while (pos < json.size()) {
        SkipWhitespace(json, pos);
        if (pos >= json.size()) break;
        if (json[pos] == L']') break;
        if (json[pos] == L',') { pos++; continue; }
        if (json[pos] != L'{') { pos++; continue; }
        pos++; // skip '{'

        HistoryEntry entry = {};
        bool found = true;

        while (pos < json.size()) {
            SkipWhitespace(json, pos);
            if (pos >= json.size()) break;
            if (json[pos] == L'}') { pos++; break; }
            if (json[pos] == L',') { pos++; continue; }

            std::wstring key = ParseJsonString(json, pos);
            SkipWhitespace(json, pos);
            if (pos < json.size() && json[pos] == L':') pos++;
            SkipWhitespace(json, pos);

            if (key == L"id") entry.id = ParseJsonString(json, pos);
            else if (key == L"timestamp") entry.timestamp = ParseJsonString(json, pos);
            else if (key == L"action") {
                std::wstring val = ParseJsonString(json, pos);
                entry.action = (val == L"overwrite") ? HistoryAction::Overwrite : HistoryAction::Delete;
            }
            else if (key == L"profileName") entry.profileName = ParseJsonString(json, pos);
            else if (key == L"file") entry.file = ParseJsonString(json, pos);
            else {
                // skip unknown value
                if (pos < json.size() && json[pos] == L'"') ParseJsonString(json, pos);
                else { while (pos < json.size() && json[pos] != L',' && json[pos] != L'}') pos++; }
            }
        }
        if (found) entries.push_back(entry);
    }
    return entries;
}

static std::wstring WriteHistoryJson(const std::vector<HistoryEntry>& entries) {
    std::wstring json = L"[\n";
    for (size_t i = 0; i < entries.size(); i++) {
        const auto& e = entries[i];
        const wchar_t* actionStr = (e.action == HistoryAction::Overwrite) ? L"overwrite" : L"delete";
        json += L"  {\n";
        json += L"    \"id\": \"" + EscapeJson(e.id) + L"\",\n";
        json += L"    \"timestamp\": \"" + EscapeJson(e.timestamp) + L"\",\n";
        json += L"    \"action\": \"";
        json += actionStr;
        json += L"\",\n";
        json += L"    \"profileName\": \"" + EscapeJson(e.profileName) + L"\",\n";
        json += L"    \"file\": \"" + EscapeJson(e.file) + L"\"\n";
        json += L"  }";
        if (i + 1 < entries.size()) json += L",";
        json += L"\n";
    }
    json += L"]\n";
    return json;
}

static std::vector<HistoryEntry> LoadMetadata() {
    std::ifstream file(GetHistoryMetaPath().c_str(), std::ios::binary);
    if (!file) return {};

    std::wstring json;
    file.seekg(0, std::ios::end);
    auto size = file.tellg();
    file.seekg(0, std::ios::beg);

    // Read as UTF-8 and convert
    std::string utf8(size, '\0');
    file.read(utf8.data(), size);
    file.close();

    // UTF-8 to wstring
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), NULL, 0);
    if (wlen <= 0) return {};
    json.resize(wlen);
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &json[0], wlen);

    return ParseHistoryJson(json);
}

static bool SaveMetadata(const std::vector<HistoryEntry>& entries) {
    std::wstring json = WriteHistoryJson(entries);

    // wstring to UTF-8
    int utf8len = WideCharToMultiByte(CP_UTF8, 0, json.c_str(), (int)json.size(), NULL, 0, NULL, NULL);
    if (utf8len <= 0) return false;
    std::string utf8(utf8len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, json.c_str(), (int)json.size(), &utf8[0], utf8len, NULL, NULL);

    std::wstring tmpPath = GetHistoryMetaPath() + L".tmp";
    std::ofstream file(tmpPath.c_str(), std::ios::binary);
    if (!file) return false;
    file.write(utf8.data(), utf8.size());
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
        // Delete oldest file
        std::wstring oldFile = GetHistoryDir() + entries.back().file;
        _wremove(oldFile.c_str());
        entries.pop_back();
    }

    return SaveMetadata(entries);
}

std::vector<HistoryEntry> HistoryGetEntries() {
    return LoadMetadata();
}

bool HistoryLoadEntry(const std::wstring& filename, std::vector<unsigned char>& data) {
    std::wstring filepath = GetHistoryDir() + filename;
    std::ifstream file(filepath.c_str(), std::ios::binary | std::ios::ate);
    if (!file) return false;

    auto size = file.tellg();
    file.seekg(0, std::ios::beg);
    data.resize((size_t)size);
    file.read(reinterpret_cast<char*>(data.data()), size);
    return file.good();
}

bool HistoryRestore(const std::wstring& filename, const std::wstring& profileName) {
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
            std::wstring filepath = GetHistoryDir() + it->file;
            _wremove(filepath.c_str());
            entries.erase(it);
            break;
        }
    }
    SaveMetadata(entries);
}

void HistoryCleanup() {
    auto entries = LoadMetadata();
    while (entries.size() > MAX_ENTRIES) {
        std::wstring filepath = GetHistoryDir() + entries.back().file;
        _wremove(filepath.c_str());
        entries.pop_back();
    }
    SaveMetadata(entries);
}
