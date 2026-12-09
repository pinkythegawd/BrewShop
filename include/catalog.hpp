// BrewShop - catalog.hpp
// Universal-DB catalog model: fetch result parsing (jansson), search,
// category filtering and sorting for the storefront views.
//
// Catalog source: https://db.universal-team.net/data/full.json
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace bsw {

// A single installable artifact exposed by an entry (.cia / .3dsx builds).
struct DownloadInfo {
    std::string url;
    bool isCia = false;
};

// One normalized homebrew entry from the Universal-DB catalog.
struct AppEntry {
    std::string title;
    std::string author;
    std::string description;
    std::string version;
    std::string iconUrl;

    int64_t updatedTs = 0;     // unix timestamp of the latest release
    std::string updatedText;   // preformatted "YYYY-MM-DD"

    int stars = 0;

    std::vector<std::string> categories;
    std::vector<DownloadInfo> downloads;

    // Local install state (kept in sync with installed.json by the App).
    bool installed = false;
    bool updateAvailable = false;
    std::string installedVersion;
};

enum SortMode { Stars, Recent, Alpha, SortModeCount };

// Bottom-screen storefront tabs.
enum CategoryId {
    Cat_Discover = 0,
    Cat_Games,
    Cat_Emulators,
    Cat_Tools,
    Cat_Installed,
    Cat_Count,
};

const char* CategoryName(int category);

class Catalog {
public:
    // Parses the raw full.json payload. All fields that are not required by
    // the UI are dropped immediately, then the jansson tree is released, so
    // Old-3DS memory pressure stays low (the raw JSON is never retained).
    bool ParseJson(const char* data, size_t len);

    void Clear();

    size_t Size() const { return m_apps.size(); }
    const std::vector<AppEntry>& Apps() const { return m_apps; }
    std::vector<AppEntry>& MutableApps() { return m_apps; }

    // Newest release timestamp found in the catalog (0 when unknown).
    int64_t LastUpdatedTs() const { return m_lastUpdated; }
    const std::string& LastUpdatedText() const { return m_lastUpdatedText; }

    // Called by the installer sync layer when a manifest record changes.
    void SetInstalledTitle(const std::string& title, const std::string& version);
    void ForgetAllForTitle(const std::string& title);

    // Recomputes per-entry installed/update flags from the known manifest.
    void RefreshStatus();

    // ---- Filter / search / sort engine ------------------------------------
    void UpdateFiltered(const std::string& query, int category, SortMode sort);
    const std::vector<size_t>& Filtered() const { return m_filtered; }
    size_t FilteredCount() const { return m_filtered.size(); }
    size_t FilteredToApp(size_t filteredIdx) const { return m_filtered[filteredIdx]; }

    // Maps a raw catalog entry onto one of the storefront buckets.
    CategoryId CategoryOf(const AppEntry& app) const;

private:
    std::vector<AppEntry> m_apps;
    std::vector<size_t> m_filtered;

    std::vector<std::pair<std::string, std::string>> m_installed; // title -> version

    int64_t m_lastUpdated = 0;
    std::string m_lastUpdatedText;
};

} // namespace bsw
