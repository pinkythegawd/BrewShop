// BrewShop - app.cpp
// Main application state machine.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "app.hpp"

#include "logger.hpp"

#include <3ds.h>
#include <3ds/romfs.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <sys/stat.h>

namespace bsw {

namespace {

const char* kCatalogUrl = "https://db.universal-team.net/data/full.json";

constexpr uint64_t kDoneHoldMs = 2200; // install result banner hold time

size_t ClampIndex(int v, size_t count)
{
    if (count == 0)
        return 0;
    if (v < 0)
        v = 0;
    if (v >= (int)count)
        v = (int)count - 1;
    return (size_t)v;
}

} // namespace

// ---- lifecycle -----------------------------------------------------------------

bool Application::Init()
{
    // Logger::Init needs its parent directory to exist. Installer::Init also
    // creates this path later, but it is too late for startup diagnostics.
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/BrewShop", 0777);
    Logger::Init("sdmc:/3ds/BrewShop/error.log");
    Logger::Info("BrewShop starting");

    gfxInitDefault();
    Logger::Info("stage: gfx ready");
    if (!ui.Init()) {
        Logger::Error("UI init failed");
        return false;
    }
    Logger::Info("stage: renderer ready");

    // Services.
    if (R_FAILED(amInit()))
        Logger::Warn("amInit failed: CIA installs will be unavailable");
    // 64 KB aligned context buffer for the SOC service (kept for the whole
    // app lifetime; freed implicitly on process exit).
    u32* socBuffer = (u32*)memalign(0x1000, 0x10000);
    if (socBuffer && R_FAILED(socInit(socBuffer, 0x10000))) {
        Logger::Warn("socInit failed: network features disabled");
        free(socBuffer);
    } else if (!socBuffer) {
        Logger::Warn("soc context allocation failed: network disabled");
    }
    CurlGlobalInit();
    Logger::Info("stage: network services ready");

    // Bundled UI icon sheet (romfs:/gfx/icons.png), user-overridable with an
    // icon pack at sdmc:/3ds/BrewShop/theme/icons.png.
    romfsInit(); // failure is fine: sheet falls back to text chrome
    sheet.Load("sdmc:/3ds/BrewShop/theme/icons.png", "romfs:/gfx/icons.png");
    Logger::Info("stage: icon sheet ready");

    // Cache dirs + installed.json manifest.
    installer.Init("sdmc:/3ds/BrewShop");
    icons.Init("sdmc:/3ds/BrewShop/cache/icons");
    installer.SyncCatalogStatus(catalog);
    Logger::Info("stage: storage and icon cache ready");

    // Kick off the initial catalog refresh.
    StartCatalogFetch(false);
    state = AppState::LoadingCatalog;
    Logger::Info("stage: initial catalog job started");
    m_lastFrameMs = osGetTime();
    return true;
}

void Application::Shutdown()
{
    catalogJob.Cancel();
    catalogJob.Join();
    installJob.Cancel();
    installJob.Join();
    icons.Shutdown();
    sheet.Shutdown();
    romfsExit();
    CurlGlobalShutdown();
    amExit();
    socExit();
    ui.Shutdown();
    gfxExit();
    Logger::Shutdown();
}

void Application::Run()
{
    Logger::Info("stage: main loop entered");
    u32 frames = 0;
    while (aptMainLoop() && !m_exit) {
        Tick();
        DrawFrame();

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();

        // Heartbeat: 5 s per ~300 frames makes the log a flight recorder.
        if (++frames % 300 == 0)
            Logger::Info("heartbeat: state=%d catalog=%zu frame=%u",
                         (int)state, catalog.Size(), frames);
    }
    Logger::Info("main loop exited");
}

// ---- per-frame tick ------------------------------------------------------------

void Application::Tick()
{
    hidScanInput();

    // Wi-Fi status (polled cheaply, mirrored for the UI).
    const u8 strength = osGetWifiStrength();
    m_lastWifiLevel = (strength == 0) ? -1 : (int)strength;
    m_lastWifiOk = strength > 0;

    uint64_t now = osGetTime();
    float dt = (float)(now - m_lastFrameMs) / 1000.0f;
    if (dt <= 0.0f)
        dt = 1.0f / 60.0f;
    if (dt > 0.25f)
        dt = 0.25f;
    m_lastFrameMs = now;

    HandleInput();
    HandleTouch();

    // Smooth-scroll the grid with a little inertia (Browse only).
    if (state == AppState::Browse) {
        scroll += scrollVelocity * dt;
        float maxScroll = uiMaxScroll(catalog.FilteredCount());
        if (scroll < 0.0f) {
            scroll = 0.0f;
            scrollVelocity = 0.0f;
        } else if (scroll > maxScroll) {
            scroll = maxScroll;
            scrollVelocity = 0.0f;
        } else {
            scrollVelocity *= 0.88f; // friction
        }
    }

    // Catalog job completion.
    if (catalogJob.Finished()) {
        if (catalogJob.Success()) {
            FinishCatalogFetch();
        } else if (state == AppState::LoadingCatalog || state == AppState::Browse) {
            errorMessage = catalogJob.Error();
            Logger::Error("Catalog refresh failed: %s", errorMessage.c_str());
            state = AppState::CatalogError;
        }
    }

    icons.Pump(2);

    PollInstall();
}

// ---- input -----------------------------------------------------------------------

void Application::HandleInput()
{
    u32 down = hidKeysDown();

    if (state == AppState::LoadingCatalog || state == AppState::CatalogError) {
        if (down & KEY_START)
            m_exit = true;
        if (state == AppState::CatalogError) {
            if ((down & KEY_Y) || (down & KEY_A))
                StartCatalogFetch(true);
            if (down & KEY_B)
                m_exit = true;
        }
        return;
    }

    if (state == AppState::Browse) {
        const size_t n = catalog.FilteredCount();

        // L/R shoulder = previous/next storefront tab.
        if (down & KEY_L)
            category = (category + Cat_Count - 1) % Cat_Count;
        if (down & KEY_R)
            category = (category + 1) % Cat_Count;

        if (down & (KEY_L | KEY_R)) {
            selected = 0;
            scroll = 0.0f;
            scrollVelocity = 0.0f;
            ApplyFilters();
        }

        if (down & KEY_SELECT) {
            m_touchDownFrames = 0; // swallow the stale stylus state after swkbd
            query = PromptSearch();
            m_touchDownFrames = 0;
            selected = 0;
            scroll = 0.0f;
            ApplyFilters();
        }
        if (down & KEY_X) {
            sortMode = (SortMode)((sortMode + 1) % SortModeCount);
            Logger::Info("Sort mode -> %d", (int)sortMode);
            ApplyFilters();
        }
        if (down & KEY_Y)
            StartCatalogFetch(true);

        if (catalogJob.Running() && (down & KEY_B))
            catalogJob.Cancel(); // cancel an in-flight refresh

        if (n > 0) {
            int sel = (int)selected;
            if (down & KEY_UP)
                sel = (sel >= 1) ? sel - 1 : (int)n - 1;
            if (down & KEY_DOWN)
                sel = (sel + 1 < (int)n) ? sel + 1 : 0;
            if ((down & KEY_LEFT) && sel >= 2)
                sel -= 2;
            if ((down & KEY_RIGHT) && sel + 2 < (int)n)
                sel += 2;

            if (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
                selected = ClampIndex(sel, n);
                EnsureSelectionVisible();
            }

            if ((down & KEY_A) && (state == AppState::Browse))
                OpenDetails(selected);
        }

        if (down & KEY_START)
            m_exit = true;
        return;
    }

    if (state == AppState::Details) {
        if (down & KEY_B) {
            state = AppState::Browse;
            return;
        }
        const AppEntry* e = DetailEntry();
        if ((down & KEY_A) && e && !e->downloads.empty())
            BeginInstallPrompt();
        if (down & KEY_START)
            m_exit = true;
        return;
    }

    if (state == AppState::InstallPrompt) {
        const AppEntry* e = DetailEntry();
        if (down & KEY_LEFT)
            modalChoice = 0;
        if (down & KEY_RIGHT)
            modalChoice = 1;
        if (down & KEY_B) {
            state = AppState::Details;
            return;
        }
        if ((down & KEY_A) && e) {
            for (const DownloadInfo& d : e->downloads) {
                if ((modalChoice == 0 && d.isCia) || (modalChoice == 1 && !d.isCia)) {
                    BeginInstall(*e, d);
                    break;
                }
            }
        }
        if (down & KEY_START)
            m_exit = true;
        return;
    }

    if (state == AppState::Installing) {
        if ((down & KEY_B) && installPhase == InstallPhase::Download) {
            Logger::Info("Install download cancelled by user");
            installJob.Cancel();
            installJob.Join();
            installer.RemoveTmpFiles();
            installStatus.clear();
            state = AppState::Details;
        }
        return;
    }
}

void Application::HandleTouch()
{
    touchPosition t{};
    hidTouchRead(&t);
    const bool touching = (hidKeysHeld() & KEY_TOUCH) != 0;
    const bool justTouched = (hidKeysDown() & KEY_TOUCH) != 0;
    const bool justReleased = !touching && m_touchDownFrames > 0;
    const float x = (float)t.px;
    const float y = (float)t.py;

    if (justTouched) {
        m_dragStartY = y;
        m_dragLastY = y;
        m_dragMoved = false;
        m_touchDownFrames = 1;
        return;
    }
    if (justReleased) {
        UiMode mode = UM_Browse;
        switch (state) {
        case AppState::Details:
            mode = UM_Details;
            break;
        case AppState::InstallPrompt:
            mode = UM_Modal;
            break;
        case AppState::Installing:
            mode = UM_Installing;
            break;
        case AppState::CatalogError:
        case AppState::LoadingCatalog:
            mode = UM_Overlay;
            break;
        default:
            mode = UM_Browse;
            break;
        }

        // A tap only counts when the stylus did not scroll.
        if (m_dragMoved) {
            m_touchDownFrames = 0;
            return;
        }

        TouchRegion reg = uiTouchRegion(x, y, false, mode);
        switch (reg) {
        case TR_Tab: {
            int tab = uiTabAt(x, y);
            if (state == AppState::Browse || state == AppState::Details) {
                category = (tab >= 0 && tab < Cat_Count) ? tab : Cat_Discover;
                selected = 0;
                scroll = 0.0f;
                scrollVelocity = 0.0f;
                ApplyFilters();
                state = AppState::Browse;
            }
            break;
        }
        case TR_Search:
            m_touchDownFrames = 0; // swallow the stale stylus state after swkbd
            query = PromptSearch();
            m_touchDownFrames = 0;
            selected = 0;
            scroll = 0.0f;
            ApplyFilters();
            break;
        case TR_Sort:
            sortMode = (SortMode)((sortMode + 1) % SortModeCount);
            ApplyFilters();
            break;
        case TR_Refresh:
            StartCatalogFetch(true);
            break;
        case TR_Grid: {
            int idx = uiCardIndexAt(x, y, scroll, catalog.FilteredCount());
            if (idx >= 0) {
                selected = (size_t)idx;
                OpenDetails(selected);
            }
            break;
        }
        case TR_InstallBtn:
            BeginInstallPrompt();
            break;
        case TR_BackBtn:
            state = AppState::Browse;
            break;
        case TR_CancelInstall:
            if (state == AppState::Installing && installPhase == InstallPhase::Download) {
                Logger::Info("Install download cancelled by touch");
                installJob.Cancel();
                installJob.Join();
                installer.RemoveTmpFiles();
                installStatus.clear();
                state = AppState::Details;
            }
            break;
        case TR_ModalBtn1:
        case TR_ModalBtn2: {
            const AppEntry* e = DetailEntry();
            if (!e)
                break;
            modalChoice = (reg == TR_ModalBtn1) ? 0 : 1;
            const bool wantCia = (modalChoice == 0);
            const DownloadInfo* pick = nullptr;
            for (const DownloadInfo& d : e->downloads) {
                if (d.isCia == wantCia) {
                    pick = &d;
                    break;
                }
            }
            if (!pick && !e->downloads.empty())
                pick = &e->downloads.front();
            if (pick)
                BeginInstall(*e, *pick);
            break;
        }
        case TR_ModalCancel:
            state = AppState::Details;
            break;
        case TR_Retry:
            if (state == AppState::CatalogError)
                StartCatalogFetch(true);
            break;
        default:
            break;
        }
        m_touchDownFrames = 0;
        return;
    }
    if (!touching) {
        m_touchDownFrames = 0;
        return;
    }

    // Held: scroll the grid with the stylus (Browse mode only).
    m_touchDownFrames++;
    if (state != AppState::Browse)
        return;

    const float dy = m_dragLastY - y;
    m_dragLastY = y;
    if (fabsf(dy) > 2.0f)
        m_dragMoved = true;
    if (m_dragMoved && y >= kGridY) {
        scroll += dy; // stylus up == reveal lower content
        float maxScroll = uiMaxScroll(catalog.FilteredCount());
        if (scroll < 0.0f)
            scroll = 0.0f;
        if (scroll > maxScroll)
            scroll = maxScroll;
        scrollVelocity = dy * 60.0f * 0.35f; // seed inertia from the last drag delta
    }
}

// ---- catalog ---------------------------------------------------------------------

void Application::StartCatalogFetch(bool manual)
{
    if (catalogJob.Running())
        return;
    Logger::Info(manual ? "Manual catalog refresh" : "Initial catalog fetch");
    catalogJob.Start(kCatalogUrl, "", true);
}

void Application::FinishCatalogFetch()
{
    std::vector<uint8_t> data = catalogJob.TakeData();
    if (data.empty()) {
        errorMessage = "The downloaded catalog was empty.";
        state = AppState::CatalogError;
        return;
    }

    if (!catalog.ParseJson((const char*)data.data(), data.size())) {
        errorMessage = "The catalog could not be parsed (corrupt or unsupported JSON).";
        state = AppState::CatalogError;
        return;
    }

    installer.SyncCatalogStatus(catalog);
    selected = 0;
    scroll = 0.0f;
    ApplyFilters();
    state = AppState::Browse;
    Logger::Info("Catalog ready: %zu entries (updated %s)", catalog.Size(),
                 catalog.LastUpdatedText().c_str());
}

void Application::ApplyFilters()
{
    if (category < 0 || category >= Cat_Count)
        category = Cat_Discover;
    catalog.UpdateFiltered(query, category, sortMode);
    if (catalog.FilteredCount() > 0) {
        if (selected >= catalog.FilteredCount())
            selected = 0;
    } else {
        selected = 0;
    }
    EnsureSelectionVisible();
}

void Application::EnsureSelectionVisible()
{
    float topY = uiCardYForIndex((int)selected) - scroll;
    float bottomY = topY + kCardH;

    if (topY < kGridY)
        scroll -= (kGridY - topY);
    else if (bottomY > kGridY + kGridH)
        scroll += (bottomY - (kGridY + kGridH));

    float maxScroll = uiMaxScroll(catalog.FilteredCount());
    if (scroll < 0.0f)
        scroll = 0.0f;
    if (scroll > maxScroll)
        scroll = maxScroll;
}

std::string Application::PromptSearch()
{
    SwkbdState swkbd;
    swkbdInit(&swkbd, SWKBD_TYPE_WESTERN, 2, 63);
    swkbdSetHintText(&swkbd, "Search homebrew...");
    swkbdSetInitialText(&swkbd, query.c_str());
    swkbdSetValidation(&swkbd, SWKBD_ANYTHING, 0, 0);

    char buf[64];
    memset(buf, 0, sizeof(buf));
    SwkbdButton btn = swkbdInputText(&swkbd, buf, sizeof(buf));

    if (btn != SWKBD_BUTTON_CONFIRM) {
        Logger::Info("Search cancelled");
        return query; // keep the previous query when cancelled
    }
    Logger::Info("Search query: '%s'", buf);
    return std::string(buf);
}

// ---- details / install flow ------------------------------------------------------

void Application::OpenDetails(size_t filteredIndex)
{
    if (filteredIndex >= catalog.FilteredCount())
        return;
    detailApp = catalog.FilteredToApp(filteredIndex);
    modalChoice = 0;
    state = AppState::Details;

    // Warm the icon for the showcase card immediately.
    const AppEntry& e = catalog.MutableApps()[detailApp];
    icons.Request(IconCache::UrlHash(e.iconUrl), e.iconUrl);
}

const AppEntry* Application::DetailEntry()
{
    if (detailApp >= catalog.Size())
        return nullptr;
    return &catalog.MutableApps()[detailApp];
}

void Application::BeginInstallPrompt()
{
    const AppEntry* e = DetailEntry();
    if (!e || e->downloads.empty())
        return;

    bool hasCia = false, has3dsx = false;
    for (const DownloadInfo& d : e->downloads) {
        if (d.isCia)
            hasCia = true;
        else
            has3dsx = true;
    }

    // Single-format apps skip the modal and go straight to the download.
    if (!(hasCia && has3dsx)) {
        modalChoice = hasCia ? 0 : 1;
        BeginInstall(*e, e->downloads.front());
        return;
    }

    modalChoice = 0;
    state = AppState::InstallPrompt;
}

void Application::BeginInstall(const AppEntry& app, const DownloadInfo& dl)
{
    const std::string dst =
        installer.TmpDir() + "/" + (dl.isCia ? "install.cia" : "install.3dsx");
    std::remove(dst.c_str());
    std::remove((dst + ".part").c_str());

    installStatus = "Connecting to the release server...";
    installPhase = InstallPhase::Download;
    installSuccess = false;
    installDoneAtMs = 0;

    if (!installJob.Start(dl.url, dst, false)) {
        FailInstall("Another download is already active.");
        return;
    }
    state = AppState::Installing;
    Logger::Info("Install started: %s v%s (%s)", app.title.c_str(), app.version.c_str(),
                 dl.isCia ? "CIA" : "3DSX");
}

void Application::PollInstall()
{
    if (state != AppState::Installing)
        return;

    if (installPhase == InstallPhase::Download) {
        if (installJob.Running()) {
            uint64_t recv = installJob.ReceivedBytes();
            uint64_t total = installJob.TotalBytes();
            installStatus = (total > 0) ? FormatBytes(recv) + " of " + FormatBytes(total)
                                        : FormatBytes(recv);
            return;
        }

        if (!installJob.Success()) {
            FailInstall(installJob.Error());
            return;
        }

        // Download complete: apply it here on the main thread (AM / FS calls
        // are kept off the worker thread for service-call safety).
        installPhase = InstallPhase::Apply;
        installProgress = 0.0f;
        installStatus = "Preparing installation...";

        std::string src = installer.TmpDir() + "/install.cia";
        FILE* probe = fopen(src.c_str(), "rb");
        const bool isCia = (probe != nullptr);
        if (probe)
            fclose(probe);
        if (!isCia)
            src = installer.TmpDir() + "/install.3dsx";

        const AppEntry* e = DetailEntry();
        if (!e) {
            FailInstall("The selected app disappeared from the catalog.");
            return;
        }

        long result = 0;
        bool ok = false;
        std::string outPath;

        auto progressFn = [this](float p) -> bool {
            installProgress = p;
            return true; // apply phase is not user-cancellable
        };

        if (isCia)
            ok = installer.InstallCiaFrom(src, e->title, e->version, progressFn, &result);
        else
            ok = installer.Install3dsxFrom(src, e->title, e->version, progressFn, outPath,
                                           &result);

        std::remove(src.c_str());
        std::remove((src + ".part").c_str());

        if (!ok) {
            char code[16];
            snprintf(code, sizeof(code), "0x%08lX", (unsigned long)result);
            FailInstall(std::string(isCia ? "CIA install failed (" : "3DSX install failed (") +
                        code + ")");
            return;
        }

        installSuccess = true;
        installPhase = InstallPhase::Done;
        installStatus = "Installed v" + e->version +
                        (isCia ? " to the Home Menu!" : " to sdmc:/3ds!");
        installer.SyncCatalogStatus(catalog);
        ApplyFilters();
        installDoneAtMs = osGetTime() + kDoneHoldMs;
        Logger::Info("Install pipeline completed for %s", e->title.c_str());
        return;
    }

    if (installPhase == InstallPhase::Done && osGetTime() >= installDoneAtMs) {
        installJob.Join();
        state = AppState::Details;
    }
}

void Application::FailInstall(const std::string& why)
{
    installSuccess = false;
    installPhase = InstallPhase::Done;
    installStatus = why;
    installDoneAtMs = osGetTime() + kDoneHoldMs;
    Logger::Error("Install failed: %s", why.c_str());
}

// ---- draw -------------------------------------------------------------------------

void Application::DrawFrame()
{
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    ui.DrawTop(*this);
    ui.DrawBottom(*this);
    C3D_FrameEnd(0);
}

} // namespace bsw
