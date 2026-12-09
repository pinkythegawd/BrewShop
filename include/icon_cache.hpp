// BrewShop - icon_cache.hpp
// Disk-backed LRU cache of C3D_Tex icon textures.
//
// Hardware safety rules enforced here:
//  - At most kMaxTextures (24) GPU textures live at once; the least recently
//    used is evicted (C3D_TexDelete + free) when the budget is exceeded.
//  - PNG/JPEG payloads are cached on SD under
//    sdmc:/3ds/BrewShop/cache/icons/<url-hash>.png, so restarts are offline.
//  - Downloads run on a dedicated worker thread; texture *creation* happens
//    on the render thread inside Pump().
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <citro3d.h>
#include <citro2d.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bsw {

struct IconState {
    C2D_Image image{};
    bool ready = false;
    bool pending = false;
    bool failed = false;
};

class IconCache {
public:
    // cacheDir must already exist (installer creates it).
    void Init(const std::string& cacheDir);
    void Shutdown();

    // Starts a fetch (worker thread) for the icon if it is not cached yet.
    void Request(uint64_t key, const std::string& url);

    // Current state; Get() also refreshes LRU usage order.
    IconState Get(uint64_t key);

    bool IsPending(uint64_t key) const;
    bool IsFailed(uint64_t key) const;
    size_t LoadedCount() const;

    // Decodes at most `budget` newly downloaded icons into GPU textures.
    // Must be called once per frame from the render thread.
    void Pump(size_t budget = 2);

    // 64-bit FNV-1a of the URL; also used as the disk cache file name stem.
    static uint64_t UrlHash(const std::string& url);
    static std::string HashHex(uint64_t hash);

private:
    struct PendingResult {
        uint64_t key;
        bool ok;
        std::vector<uint8_t> data;
    };

    static void WorkerMain(IconCache* self);

    bool MakeTexture(const std::vector<uint8_t>& data, uint64_t key, C2D_Image* outImage);
    void EvictIfNeeded();

    std::string m_cacheDir;

    struct Entry {
        C2D_Image image{};
        uint64_t lastUse = 0;
    };
    std::map<uint64_t, Entry> m_entries; // key -> texture + LRU stamp

    std::deque<uint64_t> m_keys;
    std::deque<uint64_t> m_failures;

    // worker thread
    std::thread m_worker;
    mutable std::mutex m_queueMutex; // locked by const readiness probes
    std::condition_variable m_queueCv;
    std::deque<std::pair<uint64_t, std::string>> m_queue; // download queue
    std::deque<uint64_t> m_inFlight;                       // queued or downloading
    std::atomic<bool> m_quit{false};

    std::mutex m_resultsMutex;
    std::deque<PendingResult> m_results;

    std::atomic<uint64_t> m_useClock{1};
    bool m_running = false;
};

} // namespace bsw
