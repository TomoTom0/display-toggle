#pragma once

#include <string>
#include <vector>

enum class HistoryAction {
    Overwrite,
    Delete
};

struct HistoryEntry {
    std::wstring id;          // timestamp_action_profilename
    std::wstring timestamp;   // ISO 8601
    HistoryAction action;
    std::wstring profileName;
    std::wstring file;        // filename in history/
};

// Initialize history directory and metadata
void HistoryInit();

// Save a snapshot before overwrite/delete
// Returns true if saved (false if duplicate of latest entry for same profile)
bool HistorySaveSnapshot(const std::wstring& profileName, HistoryAction action,
                         const std::vector<unsigned char>& data);

// Get all history entries (newest first)
std::vector<HistoryEntry> HistoryGetEntries();

// Load a history entry's binary data
bool HistoryLoadEntry(const std::wstring& filename, std::vector<unsigned char>& data);

// Restore a history entry as a profile (saves data to profiles/<name>.bin)
bool HistoryRestore(const std::wstring& filename, const std::wstring& profileName);

// Remove a history entry
void HistoryRemoveEntry(const std::wstring& id);

// Cleanup old entries beyond max count
void HistoryCleanup();
