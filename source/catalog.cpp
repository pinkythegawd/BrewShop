// BrewShop - catalog.cpp
// Universal-DB parsing, search, filter and sort engine.
//
// We only keep the handful of fields the storefront needs; everything else is
// discarded before json_decref to keep peak memory low on the Old 3DS.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "catalog.hpp"

#include "logger.hpp"

#include <jansson.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <utility>

namespace bsw {

const char* CategoryName(int category)
{
    switch (category) {
    case Cat_Discover:  return "Discover";
    case Cat_Games:     return "Games";
    case Cat_Emulators: return "Emulators";
    case Cat_Tools:     return "Tools";
    case Cat_Installed: return "Installed";
    default:            return "";
    }
}

namespace {

std::string JsonToString(json_t* value)
{
    if (!value)
        return std::string();
    const char* str = json_string_value(value);
    return str ? std::string(str) : std::string();
}

void ToLowerInPlace(std::string& s)
{
    for (char& c : s)
        c = (char)tolower((unsigned char)c);
}

std::string ToLower(std::string s)
{
    ToLowerInPlace(s);
    return s;
}

// Parses "YYYY-MM-DD" style ISO stamps without relying on strptime (missing
// from newlib). Returns a UTC unix timestamp, or 0 on failure.
int64_t ParseIsoDate(const std::string& str)
{
    int y = 0, mo = 0, d = 0;
    if (str.size() < 10 || sscanf(str.c_str(), "%d-%d-%d", &y, &mo, &d) != 3)
        return 0;
    if (y < 2000 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31)
        return 0;

    // Days since epoch (Howard Hinnant's algorithm).
    int64_t yy = y;
    yy -= mo <= 2;
    const int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
    const unsigned yoe = (unsigned)(yy - era * 400);
    const unsigned doy = (153u * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = era * 146097 + (int64_t)doe - 719468;
    return days * 86400;
}

std::string FormatDate(int64_t ts)
{
    if (ts <= 0)
        return "Unknown";
    time_t t = (time_t)ts;
    struct tm* tmv = gmtime(&t);
    if (!tmv)
        return "Unknown";
    char buf[32];
    if (!strftime(buf, sizeof(buf), "%Y-%m-%d", tmv))
        return "Unknown";
    return buf;
}

std::string Trim(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && isspace((unsigned char)s[b]))
        ++b;
    while (e > b && isspace((unsigned char)s[e - 1]))
        --e;
    return s.substr(b, e - b);
}

class JsonFreeGuard {
public:
    explicit JsonFreeGuard(json_t*& root) : m_root(root) {}
    ~JsonFreeGuard()
    {
        if (m_root) {
            json_decref(m_root);
            m_root = nullptr;
        }
    }
    JsonFreeGuard(const JsonFreeGuard&) = delete;
    JsonFreeGuard& operator=(const JsonFreeGuard&) = delete;

private:
    json_t*& m_root;
};

} // namespace

void Catalog::Clear()
{
    m_apps.clear();
    m_apps.shrink_to_fit();
    m_filtered.clear();
    m_lastUpdated = 0;
    m_lastUpdatedText.clear();
}

bool Catalog::ParseJson(const char* data, size_t len)
{
    json_error_t err;
    json_t* root = json_loadb(data, len, 0, &err);
    if (!root) {
        Logger::Error("JSON parse failed (line %d col %d): %s", err.line, err.column, err.text);
        return false;
    }
    JsonFreeGuard guard(root);

    if (!json_is_array(root)) {
        Logger::Error("full.json: unexpected root (expected array)");
        return false;
    }

    std::vector<AppEntry> apps;
    apps.reserve(json_array_size(root));

    size_t i;
    json_t* value;
    json_array_foreach(root, i, value) {
        if (!json_is_object(value))
            continue;

        // Only 3DS-family entries are relevant for this storefront.
        json_t* systems = json_object_get(value, "systems");
        if (json_is_array(systems)) {
            bool is3ds = false;
            size_t j;
            json_t* sys;
            json_array_foreach(systems, j, sys) {
                const char* sysStr = json_string_value(sys);
                if (sysStr && strcmp(sysStr, "3ds") == 0) {
                    is3ds = true;
                    break;
                }
            }
            if (!is3ds)
                continue;
        }

        AppEntry app;

        app.title = Trim(JsonToString(json_object_get(value, "title")));
        if (app.title.empty())
            app.title = "Untitled";
        app.author = Trim(JsonToString(json_object_get(value, "author")));

        app.description = Trim(JsonToString(json_object_get(value, "description")));
        if (app.description.empty())
            app.description = Trim(JsonToString(json_object_get(value, "short_description")));
        if (app.description.empty())
            app.description = "No description available.";

        app.version = Trim(JsonToString(json_object_get(value, "version")));
        app.iconUrl = Trim(JsonToString(json_object_get(value, "icon")));

        json_t* starsJson = json_object_get(value, "stars");
        if (json_is_integer(starsJson))
            app.stars = (int)json_integer_value(starsJson);
        else if (json_is_real(starsJson))
            app.stars = (int)json_number_value(starsJson);

        json_t* updatedJson = json_object_get(value, "updated");
        if (json_is_integer(updatedJson)) {
            app.updatedTs = (int64_t)json_integer_value(updatedJson);
        } else if (json_is_string(updatedJson)) {
            app.updatedTs = ParseIsoDate(JsonToString(updatedJson));
        } else if (json_is_string(json_object_get(value, "updated_at"))) {
            app.updatedTs = ParseIsoDate(JsonToString(json_object_get(value, "updated_at")));
        }
        app.updatedText = FormatDate(app.updatedTs);

        // Version fallback: date-ish stamp so the update detector still works.
        if (app.version.empty())
            app.version = app.updatedTs ? app.updatedText : std::string("0.0.0");

        json_t* cats = json_object_get(value, "categories");
        if (json_is_array(cats)) {
            size_t j;
            json_t* cat;
            json_array_foreach(cats, j, cat) {
                std::string c = Trim(JsonToString(cat));
                if (!c.empty())
                    app.categories.push_back(c);
            }
        }

        json_t* dls = json_object_get(value, "downloads");
        if (json_is_array(dls)) {
            size_t j;
            json_t* dl;
            json_array_foreach(dls, j, dl) {
                if (!json_is_object(dl))
                    continue;
                std::string url = Trim(JsonToString(json_object_get(dl, "url")));
                std::string type = Trim(JsonToString(json_object_get(dl, "type")));
                if (url.empty())
                    continue;

                std::string low = ToLower(url + " " + type);
                bool isCia = low.find(".cia") != std::string::npos;
                bool is3dsx = low.find(".3dsx") != std::string::npos;
                if (!isCia && !is3dsx)
                    continue; // skip .zip / .bin / citra-only artifacts

                DownloadInfo info;
                info.url = url;
                info.isCia = isCia;
                app.downloads.push_back(info);
            }
        }

        // Keep at most one format of each kind (first win).
        bool hasCia = false, has3dsx = false;
        std::vector<DownloadInfo> kept;
        kept.reserve(app.downloads.size());
        for (const DownloadInfo& d : app.downloads) {
            if ((d.isCia && hasCia) || (!d.isCia && has3dsx))
                continue;
            kept.push_back(d);
            if (d.isCia)
                hasCia = true;
            else
                has3dsx = true;
        }
        app.downloads = std::move(kept);

        if (app.updatedTs > m_lastUpdated) {
            m_lastUpdated = app.updatedTs;
            m_lastUpdatedText = app.updatedText;
        }

        apps.push_back(std::move(app));
    }

    if (apps.empty()) {
        Logger::Error("full.json parsed to 0 3DS entries");
        return false;
    }

    m_apps.swap(apps);
    RefreshStatus();
    Logger::Info("Catalog parsed: %zu 3DS entries", m_apps.size());
    return true;
}

void Catalog::SetInstalledTitle(const std::string& title, const std::string& version)
{
    for (auto& rec : m_installed) {
        if (rec.first == title) {
            rec.second = version;
            RefreshStatus();
            return;
        }
    }
    m_installed.emplace_back(title, version);
    RefreshStatus();
}

void Catalog::ForgetAllForTitle(const std::string& title)
{
    for (auto it = m_installed.begin(); it != m_installed.end(); ++it) {
        if (it->first == title) {
            m_installed.erase(it);
            RefreshStatus();
            return;
        }
    }
}

void Catalog::RefreshStatus()
{
    for (AppEntry& app : m_apps) {
        app.installed = false;
        app.updateAvailable = false;
        app.installedVersion.clear();

        for (auto& rec : m_installed) {
            if (rec.first == app.title) {
                app.installed = true;
                app.installedVersion = rec.second;
                app.updateAvailable = !app.version.empty() && rec.second != app.version;
                break;
            }
        }
    }
}

CategoryId Catalog::CategoryOf(const AppEntry& app) const
{
    std::string tags;
    for (const std::string& c : app.categories)
        tags += c + " ";
    tags += ToLower(app.title);
    // author is irrelevant for bucketing; keep the lower cost.

    if (tags.find("emul") != std::string::npos)
        return Cat_Emulators;

    if (tags.find("game") != std::string::npos)
        return Cat_Games;

    // Everything else (utilities, themes, media, shortcuts, ...) is "Tools".
    return Cat_Tools;
}

void Catalog::UpdateFiltered(const std::string& query, int category, SortMode sort)
{
    const std::string q = ToLower(Trim(query));
    m_filtered.clear();
    m_filtered.reserve(m_apps.size());

    for (size_t i = 0; i < m_apps.size(); ++i) {
        const AppEntry& app = m_apps[i];

        if (category == Cat_Installed && !app.installed)
            continue;
        if (category != Cat_Discover && category != Cat_Installed && CategoryOf(app) != category)
            continue;

        if (!q.empty()) {
            if (ToLower(app.title).find(q) == std::string::npos &&
                ToLower(app.author).find(q) == std::string::npos &&
                ToLower(app.description).find(q) == std::string::npos) {
                continue;
            }
        }

        m_filtered.push_back(i);
    }

    auto cmpStars = [this](size_t a, size_t b) {
        if (m_apps[a].stars != m_apps[b].stars)
            return m_apps[a].stars > m_apps[b].stars;
        return ToLower(m_apps[a].title) < ToLower(m_apps[b].title);
    };
    auto cmpRecent = [this](size_t a, size_t b) {
        if (m_apps[a].updatedTs != m_apps[b].updatedTs)
            return m_apps[a].updatedTs > m_apps[b].updatedTs;
        return ToLower(m_apps[a].title) < ToLower(m_apps[b].title);
    };
    auto cmpAlpha = [this](size_t a, size_t b) {
        return ToLower(m_apps[a].title) < ToLower(m_apps[b].title);
    };

    switch (sort) {
    case Stars:
        std::sort(m_filtered.begin(), m_filtered.end(), cmpStars);
        break;
    case Recent:
        std::sort(m_filtered.begin(), m_filtered.end(), cmpRecent);
        break;
    case Alpha:
    default:
        std::sort(m_filtered.begin(), m_filtered.end(), cmpAlpha);
        break;
    }
}

} // namespace bsw
