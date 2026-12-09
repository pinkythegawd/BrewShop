// BrewShop - installer.cpp
// .3dsx writer, native AM .cia installer, installed.json manifest.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "installer.hpp"

#include "logger.hpp"

#include <3ds.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>

#include <jansson.h>

namespace bsw {

namespace {

constexpr size_t kChunkSize = 64 * 1024; // 64 KB copy chunks

std::string NowStamp()
{
    time_t t = time(nullptr);
    struct tm* tmv = gmtime(&t);
    char buf[32];
    if (!tmv || !strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tmv))
        return "1970-01-01 00:00:00";
    return buf;
}

bool CopyFileWithProgress(const std::string& src, const std::string& dst,
                          const InstallProgressFn& progress, long* outResult)
{
    FILE* in = fopen(src.c_str(), "rb");
    if (!in) {
        Logger::Error("Install: cannot open source %s", src.c_str());
        if (outResult)
            *outResult = -1;
        return false;
    }

    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    fseek(in, 0, SEEK_SET);
    if (size <= 0) {
        Logger::Error("Install: empty source %s", src.c_str());
        fclose(in);
        if (outResult)
            *outResult = -1;
        return false;
    }

    FILE* out = fopen(dst.c_str(), "wb");
    if (!out) {
        Logger::Error("Install: cannot create target %s", dst.c_str());
        fclose(in);
        if (outResult)
            *outResult = -1;
        return false;
    }

    std::vector<unsigned char> buf(kChunkSize);
    long done = 0;
    bool ok = true;
    while (done < size) {
        size_t want = (size_t)((size - done > (long)kChunkSize) ? (long)kChunkSize : (size - done));
        size_t got = fread(buf.data(), 1, want, in);
        if (got == 0) {
            ok = false;
            Logger::Error("Install: short read on %s", src.c_str());
            break;
        }
        if (fwrite(buf.data(), 1, got, out) != got) {
            ok = false;
            Logger::Error("Install: write failed on %s", dst.c_str());
            break;
        }
        done += (long)got;
        if (progress && !progress((float)((double)done / (double)size))) {
            ok = false;
            Logger::Error("Install: aborted by user at %ld/%ld", done, size);
            break;
        }
    }

    fclose(out);
    fclose(in);

    if (!ok)
        std::remove(dst.c_str());
    if (outResult)
        *outResult = ok ? 0 : -1;
    return ok;
}

} // namespace

std::string SanitizeFileName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        unsigned char uc = (unsigned char)c;
        if (isalnum(uc) || c == '_' || c == '-' || c == ' ' || c == '.' || uc >= 0x80)
            out.push_back(c);
        else
            out.push_back('_');
    }
    if (out.size() > 63)
        out.resize(63);
    while (!out.empty() && (out.front() == ' ' || out.front() == '.'))
        out.erase(out.begin());
    if (out.empty())
        out = "Homebrew";
    return out;
}

bool Installer::Init(const std::string& baseDir)
{
    m_baseDir = baseDir;
    m_tmpDir = m_baseDir + "/tmp";
    m_iconsDir = m_baseDir + "/cache/icons";

    if (mkdir(m_baseDir.c_str(), 0777) != 0 && errno != EEXIST)
        Logger::Warn("mkdir failed for %s (errno %d)", m_baseDir.c_str(), errno);
    mkdir(m_tmpDir.c_str(), 0777);
    mkdir((m_baseDir + "/cache").c_str(), 0777);
    mkdir(m_iconsDir.c_str(), 0777);

    if (!LoadManifest())
        Logger::Warn("installed.json absent or invalid; starting a fresh manifest");
    return true;
}

bool Installer::LoadManifest()
{
    m_records.clear();

    json_error_t err;
    json_t* root = json_load_file((m_baseDir + "/installed.json").c_str(), 0, &err);
    if (!root) {
        if (err.line != 0)
            Logger::Error("installed.json parse error (line %d): %s", err.line, err.text);
        return false;
    }

    if (json_is_array(root)) {
        size_t i;
        json_t* item;
        json_array_foreach(root, i, item) {
            if (!json_is_object(item))
                continue;
            InstalledRecord rec;
            json_t* t = json_object_get(item, "title");
            json_t* v = json_object_get(item, "version");
            json_t* p = json_object_get(item, "path");
            json_t* a = json_object_get(item, "installedAt");
            json_t* c = json_object_get(item, "isCia");
            if (!json_is_string(t) || !json_is_string(v))
                continue;
            rec.title = json_string_value(t);
            rec.version = json_string_value(v);
            rec.path = (p && json_is_string(p)) ? json_string_value(p) : "";
            rec.installedAt = (a && json_is_string(a)) ? json_string_value(a) : "";
            rec.isCia = c && json_is_true(c);
            if (rec.title.empty())
                continue;
            m_records.push_back(std::move(rec));
        }
    }

    json_decref(root);
    Logger::Info("Manifest loaded: %zu records", m_records.size());
    return true;
}

bool Installer::SaveManifest() const
{
    json_t* root = json_array();
    for (const InstalledRecord& rec : m_records) {
        json_t* item = json_object();
        json_object_set_new(item, "title", json_string(rec.title.c_str()));
        json_object_set_new(item, "version", json_string(rec.version.c_str()));
        json_object_set_new(item, "path", json_string(rec.path.c_str()));
        json_object_set_new(item, "installedAt", json_string(rec.installedAt.c_str()));
        json_object_set_new(item, "isCia", json_boolean(rec.isCia));
        json_array_append_new(root, item);
    }

    const std::string path = m_baseDir + "/installed.json";
    if (json_dump_file(root, path.c_str(), JSON_INDENT(2) | JSON_ESCAPE_SLASH) != 0) {
        json_decref(root);
        Logger::Error("Failed writing %s", path.c_str());
        return false;
    }
    json_decref(root);
    return true;
}

bool Installer::GetRecord(const std::string& title, InstalledRecord* out) const
{
    for (const InstalledRecord& rec : m_records) {
        if (rec.title == title) {
            if (out)
                *out = rec;
            return true;
        }
    }
    return false;
}

void Installer::UpsertRecord(const InstalledRecord& rec)
{
    for (InstalledRecord& r : m_records) {
        if (r.title == rec.title) {
            r = rec;
            return;
        }
    }
    m_records.push_back(rec);
}

bool Installer::RemoveRecord(const std::string& title)
{
    for (auto it = m_records.begin(); it != m_records.end(); ++it) {
        if (it->title == title) {
            m_records.erase(it);
            return true;
        }
    }
    return false;
}

bool Installer::Install3dsxFrom(const std::string& srcPath, const std::string& title,
                                const std::string& version, const InstallProgressFn& progress,
                                std::string& outPath, long* outResult)
{
    const std::string dst = "/3ds/" + SanitizeFileName(title) + ".3dsx";
    outPath = "sdmc:" + dst;

    Logger::Info("Installing 3dsx '%s' v%s -> %s", title.c_str(), version.c_str(), outPath.c_str());
    if (!CopyFileWithProgress(srcPath, outPath, progress, outResult)) {
        Logger::Error("3DSX install failed for %s", title.c_str());
        return false;
    }

    InstalledRecord rec;
    rec.title = title;
    rec.version = version;
    rec.path = outPath;
    rec.installedAt = NowStamp();
    rec.isCia = false;
    UpsertRecord(rec);
    SaveManifest();
    Logger::Info("3DSX install complete: %s", outPath.c_str());
    return true;
}

bool Installer::InstallCiaFrom(const std::string& srcPath, const std::string& title,
                               const std::string& version, const InstallProgressFn& progress,
                               long* outResult)
{
    FILE* src = fopen(srcPath.c_str(), "rb");
    if (!src) {
        Logger::Error("CIA install: cannot open %s", srcPath.c_str());
        if (outResult)
            *outResult = -1;
        return false;
    }

    fseek(src, 0, SEEK_END);
    long size = ftell(src);
    fseek(src, 0, SEEK_SET);
    if (size <= 0) {
        Logger::Error("CIA install: empty payload %s", srcPath.c_str());
        fclose(src);
        if (outResult)
            *outResult = -1;
        return false;
    }
    Logger::Info("Installing CIA '%s' v%s (%ld bytes)", title.c_str(), version.c_str(), size);

    Handle ciaHandle = 0;
    Result res = AM_StartCiaInstall(MEDIATYPE_SD, &ciaHandle);
    if (R_FAILED(res)) {
        Logger::Error("AM_StartCiaInstall failed: 0x%08lX", (unsigned long)res);
        fclose(src);
        if (outResult)
            *outResult = (long)res;
        return false;
    }

    std::vector<unsigned char> buf(kChunkSize);
    long done = 0;
    bool ok = true;
    while (done < size) {
        size_t want = (size_t)((size - done > (long)kChunkSize) ? (long)kChunkSize : (size - done));
        size_t got = fread(buf.data(), 1, want, src);
        if (got == 0) {
            ok = false;
            Logger::Error("CIA install: short read at %ld/%ld", done, size);
            break;
        }

        u32 written = 0;
        res = FSFILE_Write(ciaHandle, &written, (u64)done, buf.data(), (u32)got, FS_WRITE_FLUSH);
        if (R_FAILED(res) || written != got) {
            ok = false;
            Logger::Error("FSFILE_Write failed: 0x%08lX (%zu of %zu)", (unsigned long)res,
                          written, got);
            break;
        }

        done += (long)got;
        if (progress && !progress((float)((double)done / (double)size))) {
            ok = false;
            Logger::Error("CIA install: aborted by user at %ld/%ld", done, size);
            break;
        }
    }
    fclose(src);

    if (ok) {
        res = AM_FinishCiaInstall(ciaHandle);
        if (R_FAILED(res)) {
            ok = false;
            Logger::Error("AM_FinishCiaInstall failed: 0x%08lX", (unsigned long)res);
        }
    } else {
        res = AM_CancelCIAInstall(ciaHandle);
        if (R_FAILED(res))
            Logger::Error("AM_CancelCiaInstall failed: 0x%08lX", (unsigned long)res);
    }

    if (outResult)
        *outResult = ok ? 0 : (long)res;

    if (!ok)
        return false;

    InstalledRecord rec;
    rec.title = title;
    rec.version = version;
    rec.path.clear();
    rec.installedAt = NowStamp();
    rec.isCia = true;
    UpsertRecord(rec);
    SaveManifest();
    Logger::Info("CIA install complete: %s", title.c_str());
    return true;
}

void Installer::RemoveTmpFiles()
{
    std::remove((m_tmpDir + "/install.cia.part").c_str());
    std::remove((m_tmpDir + "/install.cia").c_str());
    std::remove((m_tmpDir + "/install.3dsx.part").c_str());
    std::remove((m_tmpDir + "/install.3dsx").c_str());
}

void Installer::SyncCatalogStatus(Catalog& catalog) const
{
    for (const InstalledRecord& rec : m_records)
        catalog.SetInstalledTitle(rec.title, rec.version);
}

bool Installer::Uninstall3dsx(const std::string& title)
{
    InstalledRecord rec;
    if (!GetRecord(title, &rec))
        return false;
    if (rec.isCia)
        return false; // managed by System Settings / FBI

    if (!rec.path.empty())
        std::remove(rec.path.c_str());
    RemoveRecord(title);
    SaveManifest();
    Logger::Info("Uninstalled 3dsx: %s", title.c_str());
    return true;
}

} // namespace bsw
