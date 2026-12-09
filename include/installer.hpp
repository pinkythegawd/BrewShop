// BrewShop - installer.hpp
// .3dsx file installer (sdmc:/3ds/) and native .cia installer through the
// 3DS AM service (AM_StartCiaInstall -> FSFILE_Write -> AM_FinishCiaInstall),
// plus the local installed.json manifest used for "Update Available" badges.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include "catalog.hpp"

#include <functional>
#include <string>
#include <vector>

namespace bsw {

struct InstalledRecord {
    std::string title;       // Universal-DB title (catalog identity)
    std::string version;     // version installed
    std::string path;        // for .3dsx: full sdmc path ("" for .cia)
    std::string installedAt; // "YYYY-MM-DD HH:MM:SS"
    bool isCia = false;
};

// Progress callback: receives 0..1; return false to abort where supported.
using InstallProgressFn = std::function<bool(float)>;

class Installer {
public:
    // Creates sdmc:/3ds/BrewShop/, sdmc:/3ds/BrewShop/tmp/ and the icon
    // cache directory, then loads the existing manifest.
    bool Init(const std::string& baseDir);

    const std::string& BaseDir() const { return m_baseDir; }
    const std::string& TmpDir() const { return m_tmpDir; }
    const std::string& IconsDir() const { return m_iconsDir; }

    // ---- installed.json manifest ------------------------------------------
    bool LoadManifest();
    bool SaveManifest() const;
    const std::vector<InstalledRecord>& Records() const { return m_records; }
    bool GetRecord(const std::string& title, InstalledRecord* out) const;
    void UpsertRecord(const InstalledRecord& rec);
    bool RemoveRecord(const std::string& title);

    // Deletes the staging payloads (.part files included) after a cancelled
    // or failed download.
    void RemoveTmpFiles();

    // Pushes every manifest record into the catalog's install-status flags.
    void SyncCatalogStatus(Catalog& catalog) const;

    // ---- install routines (called on the main thread) ----------------------
    // Copies a fully downloaded .3dsx from srcPath to sdmc:/3ds/<name>.3dsx.
    bool Install3dsxFrom(const std::string& srcPath, const std::string& title,
                         const std::string& version, const InstallProgressFn& progress,
                         std::string& outPath, long* outResult);

    // Installs a fully downloaded .cia from srcPath through the AM service.
    bool InstallCiaFrom(const std::string& srcPath, const std::string& title,
                        const std::string& version, const InstallProgressFn& progress,
                        long* outResult);

    // Deletes a .3dsx payload + manifest record (CIAs are removed via
    // System Settings / FBI; AM title deletion needs title-ids we do not have).
    bool Uninstall3dsx(const std::string& title);

private:
    std::string m_baseDir;
    std::string m_tmpDir;
    std::string m_iconsDir;
    std::vector<InstalledRecord> m_records;
};

// Maps a catalog title to a safe SD filename component.
std::string SanitizeFileName(const std::string& name);

} // namespace bsw
