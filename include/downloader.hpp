// BrewShop - downloader.hpp
// Threaded libcurl HTTPS downloader with live progress and cancellation,
// redirect support (GitHub Releases) and mbedtls TLS backend.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <curl/curl.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bsw {

// A single cancellable network transfer running on its own worker thread.
// Mode "Memory" accumulates the payload in RAM (catalog JSON, icons);
// mode "File" streams to disk in chunks (large .3dsx / .cia payloads) via a
// ".part" side-file that is renamed on success.
class DownloadJob {
public:
    DownloadJob() = default;
    ~DownloadJob(); // joins the thread

    DownloadJob(const DownloadJob&) = delete;
    DownloadJob& operator=(const DownloadJob&) = delete;

    // Starts the transfer. Returns false if a job is already running.
    bool Start(const std::string& url, const std::string& destPath, bool toMemory);

    // Requests cancellation; takes effect at the next progress tick (~1s max).
    void Cancel();

    // Marks cancel as no-op and joins the worker thread.
    void Join();

    bool Started() const { return m_started.load(); }
    bool Running() const { return m_running.load(); }
    bool Finished() const { return m_started.load() && !m_running.load(); }
    bool Success() const { return m_started.load() && !m_running.load() && m_ok.load(); }

    // 0..1 coverage; total may be 0 (unknown size) in which case use bytes.
    float Progress() const;
    uint64_t ReceivedBytes() const { return m_received.load(); }
    uint64_t TotalBytes() const { return m_total.load(); }
    uint64_t SpeedBytesPerSec() const { return m_speed.load(); }

    const std::string& Error() const
    {
        std::lock_guard<std::mutex> lock(m_errorMutex);
        return m_error;
    }

    // Memory-mode payload (moved out). Only meaningful after Success().
    std::vector<uint8_t> TakeData();

private:
    struct CurlContext {
        DownloadJob* job;
        std::vector<uint8_t>* buf;
        FILE* file;
        curl_off_t lastNow;  // bytes on the wire at the last speed sample
        uint64_t lastTickMs; // wall clock of the last speed sample
        double speedEma;     // exponentially smoothed bytes/sec estimate
    };

    static void ThreadMain(DownloadJob* self, std::string url, std::string destPath, bool toMemory);
    static size_t WriteMemCb(char* ptr, size_t size, size_t nmemb, void* userdata);
    static size_t WriteFileCb(char* ptr, size_t size, size_t nmemb, void* userdata);
    static int ProgressCb(void* clientp, curl_off_t dlTotal, curl_off_t dlNow, curl_off_t ulTotal, curl_off_t ulNow);

    void SetError(const std::string& msg);

    std::thread m_thread;
    std::atomic<bool> m_started{false};
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_ok{false};

    std::atomic<uint64_t> m_received{0};
    std::atomic<uint64_t> m_total{0};
    std::atomic<uint64_t> m_speed{0};

    std::vector<uint8_t> m_data;
    mutable std::mutex m_errorMutex;
    std::string m_error;
    mutable std::mutex m_dataMutex;
};

// One-time global libcurl bootstrap (curl_global_init / cleanup).
void CurlGlobalInit();
void CurlGlobalShutdown();

} // namespace bsw
