// BrewShop - app.hpp
// Main application state machine: glues catalog, downloader, installer,
// icon cache and UI into the storefront loop.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include "catalog.hpp"
#include "downloader.hpp"
#include "icon_cache.hpp"
#include "icon_sheet.hpp"
#include "installer.hpp"
#include "ui.hpp"

#include <string>
#include <vector>

namespace bsw {

enum class AppState {
    LoadingCatalog,  // initial full.json fetch in progress
    CatalogError,    // offline / parse failure, retry allowed
    Browse,          // storefront grid + showcase preview
    Details,         // full-screen showcase for one app
    InstallPrompt,   // CIA vs 3DSX modal
    Installing,      // live download + install progress
};

enum class InstallPhase {
    Download,   // network fetch to tmp dir
    Apply,      // copy / AM install on the main thread
    Done,       // report + auto-dismiss
};

class Application {
public:
    bool Init();
    void Run();
    void Shutdown();

    // ---- shared state (read by the UI renderer) ---------------------------
    Catalog catalog;
    Installer installer;
    IconCache icons;
    IconSheet sheet; // UI chrome glyphs (bundled romfs sheet or SD icon pack)

    AppState state = AppState::LoadingCatalog;

    // browse state
    int category = Cat_Discover;
    SortMode sortMode = SortMode::Stars;
    std::string query;
    size_t selected = 0;  // index into catalog.Filtered()
    float scroll = 0.0f;
    float scrollVelocity = 0.0f;

    // detail / install state
    size_t detailApp = 0;  // index into catalog.Apps()
    int modalChoice = 0;   // 0 = highlighted button

    InstallPhase installPhase = InstallPhase::Download;
    float installProgress = 0.0f; // Apply-phase progress (copy / AM install)
    std::string installStatus;
    bool installSuccess = false;
    uint64_t installDoneAtMs = 0; // auto-dismiss timer for Done phase

    std::string errorMessage;

    int WifiLevel() const { return m_lastWifiLevel; }
    bool WifiOk() const { return m_lastWifiOk; }
    const AppEntry* DetailEntry();

    DownloadJob catalogJob;   // full.json fetch
    DownloadJob installJob;   // active artifact download

    UI ui;

private:
    void Tick();
    void HandleInput();
    void HandleTouch();
    void StartCatalogFetch(bool manual);
    void FinishCatalogFetch();
    void ApplyFilters();
    void EnsureSelectionVisible();
    void OpenDetails(size_t filteredIndex);
    void BeginInstallPrompt();
    void BeginInstall(const AppEntry& app, const DownloadInfo& dl);
    void PollInstall();
    void FailInstall(const std::string& why);
    std::string PromptSearch();
    void DrawFrame();

    bool m_exit = false;

    // touch bookkeeping
    unsigned m_touchDownFrames = 0;
    float m_dragStartY = 0.0f;
    float m_dragLastY = 0.0f;
    bool m_dragMoved = false;

    uint64_t m_lastFrameMs = 0;
    bool m_lastWifiOk = false;
    int m_lastWifiLevel = 0;
};

} // namespace bsw
