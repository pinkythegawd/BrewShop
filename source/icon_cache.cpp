// BrewShop - icon_cache.cpp
// Disk-backed LRU cache of C3D_Tex icon textures (see header for rules).
//
// The runtime pipeline is: URL -> worker thread fetch (SD cache first) ->
// raw PNG/JPEG bytes -> render-thread decode into a padded square GPU_RGBA8
// texture with the 8x8-tiled layout the PICA200 expects.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "icon_cache.hpp"

#include "downloader.hpp"
#include "image_decode.hpp"
#include "logger.hpp"

#include <3ds.h>

#include <exception>

/* decoders moved to image_decode.{hpp,cpp} */

namespace bsw {

namespace {

constexpr size_t kMaxTextures = 24;     // strict LRU texture budget
constexpr size_t kQueueLimit = 10;      // bounded download queue
constexpr u32 kMaxTexDim = 128;         // 128x128 covers app icons; 64KB each

// PICA200 textures must be square power-of-two dimensions for our use case.
u32 PaddedDim(u32 w, u32 h)
{
    u32 m = (w > h) ? w : h;
    u32 pad = 32;
    while (pad < m && pad < kMaxTexDim)
        pad <<= 1;
    if (pad < 32)
        pad = 32;
    return pad;
}

} // namespace

// ---- IconCache -------------------------------------------------------------

uint64_t IconCache::UrlHash(const std::string& url)
{
    uint64_t hash = 1469598103934665603ULL; // FNV-1a 64
    for (unsigned char c : url) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash ? hash : 1ULL; // avoid the 0 sentinel
}

std::string IconCache::HashHex(uint64_t hash)
{
    char buf[24];
    snprintf(buf, sizeof(buf), "%016llx.png", (unsigned long long)hash);
    return buf;
}

void IconCache::Init(const std::string& cacheDir)
{
    m_cacheDir = cacheDir;
    m_quit.store(false);
    try {
        m_worker = std::thread(&IconCache::WorkerMain, this);
        m_running = true;
    } catch (const std::exception& e) {
        m_running = false;
        m_quit.store(true);
        Logger::Error("Could not start icon worker: %s", e.what());
    }
}

void IconCache::Shutdown()
{
    m_quit.store(true);
    m_queueCv.notify_all();
    if (m_worker.joinable())
        m_worker.join();
    m_running = false;

    for (auto& kv : m_entries) {
        if (kv.second.image.tex) {
            C3D_TexDelete(kv.second.image.tex);
            free(kv.second.image.tex);
            free(const_cast<Tex3DS_SubTexture*>(kv.second.image.subtex));
        }
    }
    m_entries.clear();
    m_keys.clear();
    m_failures.clear();
    m_queue.clear();
    m_inFlight.clear();
    m_results.clear();
}

void IconCache::Request(uint64_t key, const std::string& url)
{
    if (url.empty() || !m_running)
        return;

    std::lock_guard<std::mutex> lock(m_queueMutex);

    // Already queued or in flight?
    for (uint64_t k : m_inFlight)
        if (k == key)
            return;
    // Previously failed (and not evicted since): do not retry-loop every frame.
    for (uint64_t k : m_failures)
        if (k == key)
            return;
    if (m_queue.size() >= kQueueLimit)
        return; // bounded queue: skip beyond a reasonable prefetch horizon
    m_queue.emplace_back(key, url);
    m_inFlight.push_back(key);
    m_queueCv.notify_one();
}

bool IconCache::IsPending(uint64_t key) const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    for (uint64_t k : m_inFlight)
        if (k == key)
            return true;
    return false;
}

bool IconCache::IsFailed(uint64_t key) const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    for (uint64_t k : m_failures)
        if (k == key)
            return true;
    return false;
}

size_t IconCache::LoadedCount() const
{
    return m_entries.size();
}

IconState IconCache::Get(uint64_t key)
{
    IconState st;
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        return st;

    it->second.lastUse = m_useClock.fetch_add(1);
    st.image = it->second.image;
    st.ready = true;
    return st;
}

void IconCache::Pump(size_t budget)
{
    if (!m_running)
        return;

    for (size_t n = 0; n < budget; ++n) {
        PendingResult res;
        {
            std::lock_guard<std::mutex> lock(m_resultsMutex);
            if (m_results.empty())
                return;
            res = m_results.front();
            m_results.pop_front();
        }
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            for (auto it = m_inFlight.begin(); it != m_inFlight.end(); ++it) {
                if (*it == res.key) {
                    m_inFlight.erase(it);
                    break;
                }
            }
        }

        if (!res.ok || res.data.empty()) {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_failures.push_back(res.key);
            while (m_failures.size() > 64)
                m_failures.pop_front();
            continue;
        }

        C2D_Image img{};
        if (!MakeTexture(res.data, res.key, &img)) {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_failures.push_back(res.key);
            continue;
        }

        Entry entry;
        entry.image.tex = img.tex;
        entry.image.subtex = img.subtex;
        entry.lastUse = m_useClock.fetch_add(1);
        m_entries[res.key] = entry;
        EvictIfNeeded();
    }
}

bool IconCache::MakeTexture(const std::vector<uint8_t>& data, uint64_t key, C2D_Image* outImage)
{
    u32 w = 0, h = 0;
    std::vector<uint8_t> rgba;

    if (!DecodeImage(data, &w, &h, &rgba))
        return false;

    // Downscale oversized icons into the 128px texture budget so the padded
    // texture always covers the full image (box-filtered, factor 2/4/...).
    if (w > kMaxTexDim || h > kMaxTexDim) {
        const u32 factor = ((w > h ? w : h) + kMaxTexDim - 1) / kMaxTexDim;
        const u32 nw = (w + factor - 1) / factor;
        const u32 nh = (h + factor - 1) / factor;
        std::vector<uint8_t> small;
        small.reserve((size_t)nw * 4 * nh);
        for (u32 j = 0; j < nh; ++j) {
            for (u32 i = 0; i < nw; ++i) {
                u32 sr = 0, sg = 0, sb = 0, sa = 0, count = 0;
                for (u32 dj = 0; dj < factor && j * factor + dj < h; ++dj) {
                    for (u32 di = 0; di < factor && i * factor + di < w; ++di) {
                        const uint8_t* px = rgba.data() +
                            ((size_t)(j * factor + dj) * w + (i * factor + di)) * 4;
                        sr += px[0]; sg += px[1]; sb += px[2]; sa += px[3];
                        ++count;
                    }
                }
                if (count == 0)
                    count = 1;
                uint8_t out[4] = {(uint8_t)(sr / count), (uint8_t)(sg / count),
                                  (uint8_t)(sb / count), (uint8_t)(sa / count)};
                small.insert(small.end(), out, out + 4);
            }
        }
        rgba.swap(small);
        w = nw;
        h = nh;
        Logger::Info("Icon %016llx downscaled to %ux%u", (unsigned long long)key, w, h);
    }

    const u32 pad = PaddedDim(w, h);
    C3D_Tex* tex = (C3D_Tex*)malloc(sizeof(C3D_Tex));
    if (!tex)
        return false;
    memset(tex, 0, sizeof(C3D_Tex));

    if (!C3D_TexInit(tex, (u16)pad, (u16)pad, GPU_RGBA8)) {
        free(tex);
        Logger::Error("Icon %016llx: C3D_TexInit failed", (unsigned long long)key);
        return false;
    }

    memset(tex->data, 0, tex->size);

    // Fill the padded square with the 8x8-tiled layout the PICA200 expects.
    const uint8_t* src = rgba.data();
    uint8_t* base = (uint8_t*)tex->data;
    const u32 pw = pad;
    for (u32 j = 0; j < h; ++j) {
        for (u32 i = 0; i < w; ++i) {
            const uint8_t* px = src + ((size_t)j * w + i) * 4;
            const uint32_t v = ((uint32_t)px[3] << 24) | ((uint32_t)px[2] << 16) |
                               ((uint32_t)px[1] << 8) | (uint32_t)px[0];
            u32 dst = ((((j >> 3) * (pw >> 3) + (i >> 3)) << 6) +
                       ((i & 1) | ((j & 1) << 1) | ((i & 2) << 1) | ((j & 2) << 2) |
                        ((i & 4) << 2) | ((j & 4) << 3))) * 4;
            memcpy(base + dst, &v, sizeof(u32));
        }
    }

    C3D_TexSetFilter(tex, GPU_LINEAR, GPU_NEAREST);
    C3D_TexSetWrap(tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    Tex3DS_SubTexture* subtex = (Tex3DS_SubTexture*)malloc(sizeof(Tex3DS_SubTexture));
    if (!subtex) {
        C3D_TexDelete(tex);
        free(tex);
        return false;
    }
    subtex->width = (u16)w;
    subtex->height = (u16)h;
    // citro2d expects normalized coordinates; v axis is inverted (v=1 top).
    subtex->left = 0.0f;
    subtex->top = 1.0f;
    subtex->right = (float)w / (float)pad;
    subtex->bottom = 1.0f - ((float)h / (float)pad);

    outImage->tex = tex;
    outImage->subtex = subtex;
    Logger::Info("Icon %016llx loaded (%ux%u)", (unsigned long long)key, w, h);
    return true;
}

void IconCache::EvictIfNeeded()
{
    while (m_entries.size() > kMaxTextures) {
        uint64_t victim = 0;
        uint64_t bestStamp = UINT64_MAX;
        for (auto& kv : m_entries) {
            if (kv.second.lastUse < bestStamp) {
                bestStamp = kv.second.lastUse;
                victim = kv.first;
            }
        }
        auto it = m_entries.find(victim);
        if (it == m_entries.end())
            break;

        C3D_TexDelete(it->second.image.tex);
        free(it->second.image.tex);
        free(const_cast<Tex3DS_SubTexture*>(it->second.image.subtex));
        m_entries.erase(it);
        Logger::Info("Icon %016llx evicted (LRU)", (unsigned long long)victim);

        // Allow it to be queued again in the future.
        std::lock_guard<std::mutex> lock(m_queueMutex);
        for (auto f = m_failures.begin(); f != m_failures.end(); ++f) {
            if (*f == victim) {
                m_failures.erase(f);
                break;
            }
        }
    }
}

void IconCache::WorkerMain(IconCache* self)
{
    for (;;) {
        std::pair<uint64_t, std::string> job;
        {
            std::unique_lock<std::mutex> lock(self->m_queueMutex);
            self->m_queueCv.wait(lock, [self] {
                return self->m_quit.load() || !self->m_queue.empty();
            });
            if (self->m_quit.load() && self->m_queue.empty())
                return;
            job = self->m_queue.front();
            self->m_queue.pop_front();
        }

        // 1) SD disk cache fast path.
        const std::string path = self->m_cacheDir + "/" + HashHex(job.first);
        PendingResult res;
        res.key = job.first;

        FILE* f = fopen(path.c_str(), "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (sz > 0 && sz < (1024 * 1024)) {
                res.data.resize((size_t)sz);
                if (fread(res.data.data(), 1, res.data.size(), f) == res.data.size())
                    res.ok = true;
            }
            fclose(f);
        }

        // 2) Network fetch on miss.
        if (!res.ok) {
            DownloadJob jobDl;
            jobDl.Start(job.second, "", /*toMemory=*/true);
            while (jobDl.Running())
                svcSleepThread(10 * 1000 * 1000); // 10 ms while the UI runs free

            std::vector<uint8_t> data = jobDl.TakeData();
            if (jobDl.Success() && !data.empty() && data.size() < (1024 * 1024)) {
                res.data.swap(data);
                res.ok = true;

                FILE* out = fopen(path.c_str(), "wb");
                if (out) {
                    fwrite(res.data.data(), 1, res.data.size(), out);
                    fclose(out);
                }
            } else {
                res.ok = false;
                Logger::Warn("Icon fetch failed (%s): %s",
                             jobDl.Error().c_str(), job.second.c_str());
            }
        }

        {
            std::lock_guard<std::mutex> lock(self->m_resultsMutex);
            self->m_results.push_back(std::move(res));
        }
    }
}

} // namespace bsw
