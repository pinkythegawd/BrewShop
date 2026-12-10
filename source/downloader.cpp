// BrewShop - downloader.cpp
// Threaded libcurl HTTPS downloader with progress + cancellation.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "downloader.hpp"

#include "logger.hpp"

#include <3ds.h>

#include <curl/curl.h>

#include <cstdio>
#include <cstring>
#include <exception>

namespace bsw {

namespace {

uint64_t NowMs()
{
    return (uint64_t)(osGetTime() & 0x0000FFFFFFFFFFFFULL);
}

} // namespace

void CurlGlobalInit()
{
    curl_global_init(CURL_GLOBAL_ALL);
    Logger::Info("libcurl %s initialized", curl_version());
}

void CurlGlobalShutdown()
{
    curl_global_cleanup();
}

DownloadJob::~DownloadJob()
{
    Join();
}

bool DownloadJob::Start(const std::string& url, const std::string& destPath, bool toMemory)
{
    if (m_running.load())
        return false;
    Join();

    m_started.store(true);
    m_running.store(true);
    m_cancel.store(false);
    m_ok.store(false);
    m_received.store(0);
    m_total.store(0);
    m_speed.store(0);
    {
        std::lock_guard<std::mutex> lock(m_errorMutex);
        m_error.clear();
    }
    {
        std::lock_guard<std::mutex> lock(m_dataMutex);
        m_data.clear();
        m_data.shrink_to_fit();
    }

    try {
        m_thread = std::thread(ThreadMain, this, url, destPath, toMemory);
    } catch (const std::exception& e) {
        SetError(std::string("Could not start download thread: ") + e.what());
        m_started.store(true);
        m_ok.store(false);
        m_running.store(false);
        return false;
    }
    return true;
}

void DownloadJob::Cancel()
{
    m_cancel.store(true);
}

void DownloadJob::Join()
{
    if (m_thread.joinable()) {
        m_cancel.store(true);
        m_thread.join();
    }
    m_running.store(false);
}

float DownloadJob::Progress() const
{
    uint64_t total = m_total.load();
    uint64_t recv = m_received.load();
    if (total == 0)
        return 0.0f;
    if (recv >= total)
        return 1.0f;
    return (float)((double)recv / (double)total);
}

std::vector<uint8_t> DownloadJob::TakeData()
{
    std::lock_guard<std::mutex> lock(m_dataMutex);
    std::vector<uint8_t> out;
    out.swap(m_data);
    return out;
}

void DownloadJob::SetError(const std::string& msg)
{
    std::lock_guard<std::mutex> lock(m_errorMutex);
    m_error = msg;
}

size_t DownloadJob::WriteMemCb(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    CurlContext* ctx = (CurlContext*)userdata;
    size_t bytes = size * nmemb;

    // Guard the heap (the Old 3DS has a cramped application heap).
    if (ctx->buf->size() + bytes > (size_t)96 * 1024 * 1024) {
        ctx->job->SetError("Payload exceeds the 96 MB memory ceiling");
        return 0; // aborts the transfer
    }
    ctx->buf->insert(ctx->buf->end(), ptr, ptr + bytes);
    ctx->job->m_received.fetch_add(bytes);
    return bytes;
}

size_t DownloadJob::WriteFileCb(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    CurlContext* ctx = (CurlContext*)userdata;
    size_t bytes = size * nmemb;
    if (fwrite(ptr, 1, bytes, ctx->file) != bytes) {
        ctx->job->SetError("Disk write failed during download");
        return 0; // aborts the transfer
    }
    ctx->job->m_received.fetch_add(bytes);
    return bytes;
}

int DownloadJob::ProgressCb(void* clientp, curl_off_t dlTotal, curl_off_t dlNow,
                            curl_off_t /*ulTotal*/, curl_off_t /*ulNow*/)
{
    CurlContext* ctx = (CurlContext*)clientp;
    DownloadJob* self = ctx->job;

    if (self->m_cancel.load())
        return 1; // CURLE_ABORTED_BY_CALLBACK

    if (dlTotal > 0)
        self->m_total.store((uint64_t)dlTotal);

    uint64_t nowMs = NowMs();
    if (ctx->lastTickMs == 0) {
        ctx->lastTickMs = nowMs;
        ctx->lastNow = dlNow;
        return 0;
    }

    // Recompute an exponentially smoothed speed roughly once per second.
    uint64_t dt = nowMs - ctx->lastTickMs;
    if (dt >= 800) {
        curl_off_t delta = dlNow - ctx->lastNow;
        if (delta < 0)
            delta = 0;
        const double inst = (double)delta * 1000.0 / (double)dt;
        ctx->speedEma = ctx->speedEma * 0.5 + inst * 0.5;
        self->m_speed.store((uint64_t)ctx->speedEma);
        ctx->lastTickMs = nowMs;
        ctx->lastNow = dlNow;
    }

    return 0;
}

void DownloadJob::ThreadMain(DownloadJob* self, std::string url, std::string destPath, bool toMemory)
{
    curl_off_t recv = 0;
    CurlContext ctx{};
    ctx.job = self;
    ctx.buf = nullptr;
    ctx.file = nullptr;
    ctx.lastNow = 0;
    ctx.lastTickMs = 0;
    ctx.speedEma = 0.0;

    std::vector<uint8_t> buffer;
    FILE* file = nullptr;

    CURL* easy = curl_easy_init();
    if (!easy) {
        self->SetError("curl_easy_init failed");
        self->m_ok.store(false);
        self->m_running.store(false);
        return;
    }

    char errBuf[CURL_ERROR_SIZE];
    memset(errBuf, 0, sizeof(errBuf));

    curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(easy, CURLOPT_USERAGENT, "BrewShop/1.0 (+https://github.com/pinkythegawd)");
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(easy, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 512L);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);

    // Full certificate verification is impractical on stock 3DS clocks/TLS
    // stores; homebrew clients universally relax this. Traffic stays TLS
    // encrypted end-to-end, we just skip the CA chain check.
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYHOST, 0L);

    if (toMemory) {
        ctx.buf = &buffer;
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, WriteMemCb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &ctx);
    } else {
        std::string partPath = destPath + ".part";
        file = fopen(partPath.c_str(), "wb");
        if (!file) {
            self->SetError("Cannot open " + partPath + " for writing");
            curl_easy_cleanup(easy);
            self->m_ok.store(false);
            self->m_running.store(false);
            return;
        }
        ctx.file = file;
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, WriteFileCb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &ctx);
    }

    curl_easy_setopt(easy, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(easy, CURLOPT_XFERINFOFUNCTION, ProgressCb);
    curl_easy_setopt(easy, CURLOPT_XFERINFODATA, &ctx);

    CURLcode res = curl_easy_perform(easy);

    curl_off_t total = 0;
    curl_easy_getinfo(easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &total);
    curl_easy_getinfo(easy, CURLINFO_SIZE_DOWNLOAD_T, &recv);
    self->m_received.store((uint64_t)recv);
    if (total > 0)
        self->m_total.store((uint64_t)total);

    long httpCode = 0;
    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_easy_cleanup(easy);

    if (file) {
        if (fclose(file) != 0 && res == CURLE_OK) {
            res = CURLE_WRITE_ERROR;
            self->SetError("fclose failed after download");
        }
        file = nullptr;
    }

    bool ok = (res == CURLE_OK);
    if (ok && httpCode >= 400) {
        ok = false;
        self->SetError("HTTP " + std::to_string(httpCode) + " for " + url);
    }
    if (!ok && self->Error().empty()) {
        if (res == CURLE_ABORTED_BY_CALLBACK)
            self->SetError("Download cancelled");
        else
            self->SetError(std::string("curl: ") + curl_easy_strerror(res));
    }

    if (ok && !toMemory) {
        std::string partPath = destPath + ".part";
        std::remove(destPath.c_str());
        if (std::rename(partPath.c_str(), destPath.c_str()) != 0) {
            ok = false;
            self->SetError("Cannot promote .part file to " + destPath);
            std::remove(partPath.c_str());
        }
    }

    if (ok && toMemory) {
        std::lock_guard<std::mutex> lock(self->m_dataMutex);
        self->m_data.swap(buffer);
    }

    self->m_ok.store(ok);
    if (ok)
        Logger::Info("GET %s OK (%u bytes)", url.c_str(), (unsigned)self->m_received.load());
    else
        Logger::Error("GET %s failed: %s", url.c_str(), self->Error().c_str());
    self->m_running.store(false);
}

} // namespace bsw
