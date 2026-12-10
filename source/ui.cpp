// BrewShop - ui.cpp
// Citro2D eShop-style dual-screen storefront renderer.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "ui.hpp"

#include "app.hpp"
#include "catalog.hpp"
#include "logger.hpp"

#include <3ds.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bsw {

namespace {

constexpr float kLineH = 17.0f; // system-font line pitch at scale 1.0

float Clamp01(float v)
{
    if (v < 0.0f)
        return 0.0f;
    if (v > 1.0f)
        return 1.0f;
    return v;
}

const char* SortModeLabel(SortMode mode)
{
    switch (mode) {
    case Stars:  return "Sort: Stars";
    case Recent: return "Sort: Recent";
    default:     return "Sort: A-Z";
    }
}

} // namespace

// ---- formatting helpers -----------------------------------------------------

std::string FormatStars(int stars)
{
    if (stars <= 0)
        return "0";
    char buf[16];
    if (stars >= 1000000)
        snprintf(buf, sizeof(buf), "%.1fM", stars / 1000000.0f);
    else if (stars >= 1000)
        snprintf(buf, sizeof(buf), "%.1fk", stars / 1000.0f);
    else
        snprintf(buf, sizeof(buf), "%d", stars);
    return buf;
}

std::string FormatBytes(uint64_t bytes)
{
    char buf[32];
    if (bytes >= 1024ULL * 1024ULL * 1024ULL)
        snprintf(buf, sizeof(buf), "%.2f GB", bytes / (1024.0 * 1024.0 * 1024.0));
    else if (bytes >= 1024ULL * 1024ULL)
        snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024.0));
    else if (bytes >= 1024ULL)
        snprintf(buf, sizeof(buf), "%.1f KB", bytes / 1024.0);
    else
        snprintf(buf, sizeof(buf), "%llu B", (unsigned long long)bytes);
    return buf;
}

std::string FormatSpeed(uint64_t bytesPerSec)
{
    if (bytesPerSec == 0)
        return "-- KB/s";
    char buf[32];
    if (bytesPerSec >= 1024ULL * 1024ULL)
        snprintf(buf, sizeof(buf), "%.1f MB/s", bytesPerSec / (1024.0 * 1024.0));
    else
        snprintf(buf, sizeof(buf), "%.0f KB/s", bytesPerSec / 1024.0);
    return buf;
}

std::string FormatEta(uint64_t remaining, uint64_t bytesPerSec)
{
    if (bytesPerSec == 0 || remaining == 0)
        return "--:--";
    uint64_t secs = remaining / bytesPerSec;
    if (secs > 3599)
        secs = 3599;
    char buf[16];
    snprintf(buf, sizeof(buf), "%llu:%02llu", (unsigned long long)(secs / 60),
             (unsigned long long)(secs % 60));
    return buf;
}

// ---- touch geometry ----------------------------------------------------------

int uiTabAt(float x, float y)
{
    if (y < kTabY || y > kTabY + kTabH)
        return -1;
    for (int i = 0; i < Cat_Count; ++i) {
        float x0 = kTabX0 + i * (kTabW + kTabGap);
        float x1 = x0 + kTabW;
        if (x >= x0 && x <= x1)
            return i;
    }
    return -1;
}

int uiCardIndexAt(float x, float y, float scroll, size_t itemCount)
{
    if (y < kGridY)
        return -1;
    float localY = y - kGridY + scroll;
    if (localY < 0.0f)
        return -1;
    float pitch = kCardH + kCardGapY;
    int row = (int)floorf(localY / pitch);
    float within = localY - row * pitch;
    if (within > kCardH)
        return -1; // in the row gap

    int col = -1;
    if (x >= kGridX0 && x <= kGridX0 + kCardW)
        col = 0;
    else if (x >= kGridX0 + kCardW + kCardGapX && x <= kGridX0 + kCardW + kCardGapX + kCardW)
        col = 1;
    if (col < 0)
        return -1;

    int idx = row * 2 + col;
    if (idx < 0 || (size_t)idx >= itemCount)
        return -1;
    return idx;
}

float uiCardYForIndex(int index)
{
    int row = index < 0 ? 0 : index / 2;
    return kGridY + (float)row * (kCardH + kCardGapY);
}

float uiMaxScroll(size_t itemCount)
{
    size_t rows = (itemCount + 1) / 2;
    float total = (float)rows * (kCardH + kCardGapY) - kCardGapY;
    float max = total - kGridH;
    return max > 0.0f ? max : 0.0f;
}

TouchRegion uiTouchRegion(float x, float y, bool isDrag, UiMode mode)
{
    if (isDrag)
        return TR_None;

    // Tabs stay live in every mode except while installing / modal overlays.
    if (mode == UM_Browse || mode == UM_Details) {
        int tab = uiTabAt(x, y);
        if (tab >= 0)
            return TR_Tab;
    }

    switch (mode) {
    case UM_Browse:
        if (y >= kActionY && y <= kActionY + kActionH) {
            if (x >= kSearchX && x <= kSearchX + kSearchW)
                return TR_Search;
            if (x >= kSortX && x <= kSortX + kSortW)
                return TR_Sort;
            if (x >= kRefreshX && x <= kRefreshX + kRefreshW)
                return TR_Refresh;
        }
        if (y >= kGridY)
            return TR_Grid;
        break;

    case UM_Details:
        if (y >= kDetailBtnY && y <= kDetailBtnY + kDetailBtnH) {
            if (x >= kInstallX && x <= kInstallX + kInstallW)
                return TR_InstallBtn;
            if (x >= kBackX && x <= kBackX + kBackW)
                return TR_BackBtn;
        }
        break;

    case UM_Installing:
        if (x >= kCancelX && x <= kCancelX + kCancelW && y >= kCancelY &&
            y <= kCancelY + kCancelH)
            return TR_CancelInstall;
        break;

    case UM_Modal:
        if (x >= kModalBtnX && x <= kModalBtnX + kModalBtnW) {
            if (y >= kModalBtn1Y && y <= kModalBtn1Y + kModalBtnH)
                return TR_ModalBtn1;
            if (y >= kModalBtn2Y && y <= kModalBtn2Y + kModalBtnH)
                return TR_ModalBtn2;
            if (y >= kModalCancelY && y <= kModalCancelY + kModalBtnH)
                return TR_ModalCancel;
        }
        break;

    case UM_Overlay:
        if (x >= kRetryX && x <= kRetryX + kRetryW && y >= kRetryY && y <= kRetryY + kRetryH)
            return TR_Retry;
        break;
    }

    return TR_None;
}

// ---- renderer -----------------------------------------------------------------

bool UI::Init()
{
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        Logger::Error("C3D_Init failed");
        return false;
    }
    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS)) {
        Logger::Error("C2D_Init failed");
        C3D_Fini();
        return false;
    }
    C2D_Prepare();

    m_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    m_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (!m_top || !m_bottom) {
        Logger::Error("C2D_CreateScreenTarget failed");
        C2D_Fini();
        C3D_Fini();
        return false;
    }

    m_buf = C2D_TextBufNew(4096);
    m_measure = C2D_TextBufNew(4096);
    if (!m_buf || !m_measure) {
        Logger::Error("C2D_TextBufNew failed");
        if (m_buf) {
            C2D_TextBufDelete(m_buf);
            m_buf = nullptr;
        }
        if (m_measure) {
            C2D_TextBufDelete(m_measure);
            m_measure = nullptr;
        }
        C2D_Fini();
        C3D_Fini();
        return false;
    }
    return true;
}

void UI::Shutdown()
{
    if (m_buf) {
        C2D_TextBufDelete(m_buf);
        m_buf = nullptr;
    }
    if (m_measure) {
        C2D_TextBufDelete(m_measure);
        m_measure = nullptr;
    }
    C2D_Fini();
    C3D_Fini();
}

float UI::MeasureWidth(const std::string& text, float scale)
{
    C2D_TextBufClear(m_measure);
    C2D_Text t{};
    C2D_TextParse(&t, m_measure, text.c_str());
    float w = 0.0f, h = 0.0f;
    C2D_TextGetDimensions(&t, scale, scale, &w, &h);
    return w;
}

std::string UI::FitToWidth(const std::string& text, float maxW, float scale)
{
    if (MeasureWidth(text, scale) <= maxW)
        return text;
    std::string s = text;
    while (!s.empty() && MeasureWidth(s + "...", scale) > maxW)
        s.pop_back();
    while (!s.empty() && s.back() == ' ')
        s.pop_back();
    return s.empty() ? std::string("...") : s + "...";
}

void UI::Text(const std::string& str, float x, float y, float scale, u32 color,
              u32 align)
{
    C2D_TextBufClear(m_buf);
    C2D_Text t{};
    if (!C2D_TextParse(&t, m_buf, str.c_str()))
        return;
    C2D_DrawText(&t, C2D_WithColor | align, x, y, 0.5f, scale, scale, color);
}

// Rounded rectangle assembled from cheap rect primitives plus four corner
// ellipses; the union matches the shape of a corner-radius card exactly.
void UI::RoundedRect(float x, float y, float w, float h, u32 fill, float radius)
{
    float r = radius;
    if (r > w * 0.5f)
        r = w * 0.5f;
    if (r > h * 0.5f)
        r = h * 0.5f;

    if (r < 1.0f) {
        C2D_DrawRectangle(x, y, 0.50f, w, h, fill, fill, fill, fill);
        return;
    }

    const float d = 2.0f * r;
    C2D_DrawRectangle(x + r, y, 0.50f, w - d, h, fill, fill, fill, fill);
    C2D_DrawRectangle(x, y + r, 0.50f, r, h - d, fill, fill, fill, fill);
    C2D_DrawRectangle(x + w - r, y + r, 0.50f, r, h - d, fill, fill, fill, fill);

    C2D_DrawEllipse(x, y, 0.50f, d, d, fill, fill, fill, fill);          // top-left
    C2D_DrawEllipse(x + w - d, y, 0.50f, d, d, fill, fill, fill, fill);  // top-right
    C2D_DrawEllipse(x, y + h - d, 0.50f, d, d, fill, fill, fill, fill);  // bottom-left
    C2D_DrawEllipse(x + w - d, y + h - d, 0.50f, d, d, fill, fill, fill, fill);
}

void UI::TextWrappedClipped(const std::string& str, float x, float y, float wrapW,
                            int maxLines, float scale, u32 color)
{
    if (maxLines <= 0 || str.empty())
        return;

    std::vector<std::string> words;
    {
        std::string cur;
        for (char c : str) {
            if (c == ' ' || c == '\n' || c == '\r') {
                if (!cur.empty())
                    words.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty())
            words.push_back(cur);
    }

    std::string out;
    std::string line;
    int lines = 0;
    bool cut = false;
    for (const std::string& word : words) {
        std::string candidate = line.empty() ? word : line + " " + word;
        if (MeasureWidth(candidate, scale) <= wrapW) {
            line = candidate;
            continue;
        }
        if (!line.empty()) {
            out += line + "\n";
            ++lines;
            line.clear();
            if (lines >= maxLines) {
                cut = true;
                break;
            }
        }
        // Word longer than a whole line: hard-truncate it.
        std::string w = word;
        while (!w.empty() && MeasureWidth(w, scale) > wrapW)
            w.pop_back();
        if (w.empty())
            continue;
        if (lines + 1 >= maxLines) {
            cut = true;
            break;
        }
        line = w;
    }
    if (!cut && !line.empty()) {
        out += line;
        ++lines;
    }
    if (cut || lines == maxLines)
        out += "...";

    Text(out, x, y, scale, color, C2D_AlignLeft);
}

void UI::Card(float x, float y, float w, float h, u32 fill, float radius)
{
    // Soft drop shadow, then the card on top.
    RoundedRect(x, y + 1.5f, w, h, kColShadow, radius);
    RoundedRect(x, y, w, h, fill, radius);
}

void UI::Pill(float x, float y, float w, float h, const std::string& label, u32 bg, u32 fg,
              float scale)
{
    RoundedRect(x, y, w, h, bg, h * 0.5f);
    Text(label, x + w * 0.5f, y + (h - kLineH * scale) * 0.5f, scale, fg, C2D_AlignCenter);
}

void UI::WifiBars(Application& app, float x, float y, int level)
{
    if (app.sheet.Ready()) {
        const int id = level <= 0 ? Ico_Wifi0
                                  : (level == 1 ? Ico_Wifi1 : (level == 2 ? Ico_Wifi2 : Ico_Wifi3));
        app.sheet.Draw(id, x, y, 0.75f, level <= 0 ? kColAmber : kColMint);
        return;
    }
    if (level < 0) {
        Text("offline", x - 40.0f, y + 3.0f, 0.40f, kColSubtle, C2D_AlignLeft);
        return;
    }
    const u32 on = kColMint;
    const u32 off = C2D_Color32(0x3A, 0x41, 0x55, 0xFF);
    const float gains[3] = {4.0f, 7.0f, 10.0f};
    for (int i = 0; i < 3; ++i) {
        float bx = x + i * 5.0f;
        float bh = gains[i];
        C2D_DrawRectSolid(bx, y + 14.0f - bh, 0.50f, 3.5f, bh, (level >= i + 1) ? on : off);
    }
}

void UI::ProgressBar(float x, float y, float w, float h, float frac, u32 fill)
{
    frac = Clamp01(frac);
    RoundedRect(x, y, w, h, C2D_Color32(0x0C, 0x0E, 0x14, 0xFF), h * 0.5f);
    float fw = w * frac;
    if (fw >= 6.0f)
        RoundedRect(x + 1.5f, y + 1.5f, fw - 3.0f, h - 3.0f, fill, (h - 3.0f) * 0.5f);
}

void UI::DrawPlaceholderIcon(Application& app, float x, float y, float size, const std::string& title)
{
    RoundedRect(x, y, size, size, kColCardHi, 8.0f);
    RoundedRect(x, y, size * 0.5f, size, kColAccentD, 8.0f);
    if (app.sheet.Ready()) {
        // Glyph placeholder centred in the tile.
        const float gs = size * 0.62f;
        app.sheet.Draw(Ico_Placeholder, x + (size - gs) * 0.5f,
                       y + (size - gs) * 0.5f, gs / IconSheet::Cell(), kColText);
        return;
    }
    char initial = ' ';
    for (char c : title) {
        if (isalpha((unsigned char)c)) {
            initial = (char)toupper((unsigned char)c);
            break;
        }
    }
    if (initial != ' ') {
        char buf[2] = {initial, '\0'};
        Text(buf, x + size * 0.5f, y + size * 0.5f - kLineH * 0.62f * 0.5f, 0.62f, kColText,
             C2D_AlignCenter);
    }
}

void UI::DrawIconOrPlaceholder(Application& app, size_t appIdx, float x, float y, float fitSize)
{
    if (appIdx >= app.catalog.Size())
        return;
    const AppEntry& entry = app.catalog.MutableApps()[appIdx];

    const uint64_t key = IconCache::UrlHash(entry.iconUrl);
    app.icons.Request(key, entry.iconUrl);
    IconState st = app.icons.Get(key);

    float scale = 1.0f;
    if (st.ready && st.image.tex) {
        float w = st.image.tex->width;
        float h = st.image.tex->height;
        float sw = st.image.subtex ? (float)st.image.subtex->width : w;
        float sh = st.image.subtex ? (float)st.image.subtex->height : h;
        (void)w;
        (void)h;
        scale = fitSize / ((sw > sh) ? sw : sh);
        C2D_DrawImageAt(st.image, x, y, 0.45f, nullptr, scale, scale);
    } else {
        DrawPlaceholderIcon(app, x, y, fitSize, entry.title);
    }
}

// ---- shared chrome ---------------------------------------------------------------

void UI::DrawHeader(Application& app)
{
    C2D_DrawRectSolid(0.0f, 0.0f, 0.40f, 400.0f, 26.0f, kColSurface);

    Text("BrewShop", 10.0f, 4.0f, 0.55f, kColAccent);
    if (app.state == AppState::Browse && app.query.empty()) {
        std::string cat = CategoryName(app.category);
        Text(FitToWidth(cat, 120.0f, 0.45f), 130.0f, 7.0f, 0.45f, kColSubtle);
    } else if (app.state == AppState::Browse) {
        std::string q = "Search: " + app.query;
        Text(FitToWidth(q, 180.0f, 0.45f), 110.0f, 7.0f, 0.45f, kColText);
    }

    const std::string updated = "Catalog: " + app.catalog.LastUpdatedText();
    Text(FitToWidth(updated, 130.0f, 0.38f), 330.0f, 9.0f, 0.38f, kColSubtle, C2D_AlignRight);
    WifiBars(app, 358.0f, 5.0f, app.WifiLevel());
}

void UI::DrawTabs(Application& app)
{
    for (int i = 0; i < Cat_Count; ++i) {
        float x = kTabX0 + i * (kTabW + kTabGap);
        bool active = (i == app.category);
        u32 bg = active ? kColAccentD : kColSurface;
        RoundedRect(x, kTabY, kTabW, kTabH, bg, 5.0f);
        if (active)
            C2D_DrawRectSolid(x + 8.0f, kTabY + kTabH - 2.5f, 0.42f, kTabW - 16.0f, 2.5f,
                              kColAccent);

        static const int glyphs[Cat_Count] = {Ico_Discover, Ico_Games, Ico_Emulators,
                                              Ico_Tools, Ico_Installed};
        std::string label = CategoryName(i);
        float scale = 0.44f;
        u32 fg = active ? kColText : kColSubtle;
        if (app.sheet.Ready()) {
            const float gs = 12.0f;
            const float glyphX = x + 6.0f;
            app.sheet.Draw(glyphs[i], glyphX,
                           kTabY + (kTabH - gs) * 0.5f, gs / IconSheet::Cell(),
                           active ? kColAccent : kColSubtle);
            const float labelX = glyphX + gs + 4.0f;
            const float maxW = kTabW - (labelX - x) - 6.0f;
            if (MeasureWidth(label, scale) > maxW)
                label = FitToWidth(label, maxW, scale);
            Text(label, labelX, kTabY + (kTabH - kLineH * scale) * 0.5f, scale, fg);
        } else {
            if (MeasureWidth(label, scale) > kTabW - 8.0f)
                label = FitToWidth(label, kTabW - 8.0f, scale);
            Text(label, x + kTabW * 0.5f, kTabY + (kTabH - kLineH * scale) * 0.5f, scale,
                 fg, C2D_AlignCenter);
        }
    }
}

void UI::DrawGrid(Application& app)
{
    const size_t n = app.catalog.FilteredCount();

    if (n == 0) {
        std::string msg = app.query.empty()
                              ? "Nothing installed yet.\nDiscover something below!"
                              : "No results for \"" + app.query + "\".";
        if (app.sheet.Ready())
            app.sheet.Draw(Ico_Folder, 152.0f, 100.0f, 1.0f, kColSubtle);
        Text(msg, 160.0f, 126.0f, 0.45f, kColSubtle, C2D_AlignCenter);
        return;
    }

    const float pitch = kCardH + kCardGapY;
    int firstRow = (int)(app.scroll / pitch);
    if (firstRow > 0)
        --firstRow; // allow the partially visible row above

    int row = firstRow;
    for (;; ++row) {
        float y = kGridY + (float)row * pitch - app.scroll;
        if (y >= 240.0f)
            break;

        for (int col = 0; col < 2; ++col) {
            int idx = row * 2 + col;
            if (idx < 0 || (size_t)idx >= n)
                continue;

            size_t appIdx = app.catalog.FilteredToApp((size_t)idx);
            const AppEntry& entry = app.catalog.MutableApps()[appIdx];

            float x = kGridX0 + (float)col * (kCardW + kCardGapX);
            u32 fill = ((size_t)idx == app.selected) ? kColCardHi : kColSurface;
            Card(x, y, kCardW, kCardH, fill);

            DrawIconOrPlaceholder(app, appIdx, x + 6.0f, y + 10.0f, 40.0f);

            const float textX = x + 54.0f;
            const float textW = kCardW - 60.0f;
            TextWrappedClipped(entry.title, textX, y + 8.0f, textW, 2, 0.45f, kColText);

            if (app.sheet.Ready()) {
                app.sheet.Draw(Ico_Star, textX + 2.0f, y + 43.0f, 9.0f / IconSheet::Cell(),
                               kColAccent);
                Text(FormatStars(entry.stars), textX + 13.0f, y + 42.0f, 0.40f, kColSubtle);
            } else {
                std::string meta = "* " + FormatStars(entry.stars);
                Text(meta, textX, y + 42.0f, 0.40f, kColSubtle);
            }

            if (entry.updateAvailable)
                Pill(x + kCardW - 58.0f, y + kCardH - 20.0f, 52.0f, 15.0f, "Update",
                     kColAmberD, kColAmber);
            else if (entry.installed)
                Pill(x + kCardW - 58.0f, y + kCardH - 20.0f, 52.0f, 15.0f, "Installed",
                     kColMintDim, kColMint);
        }
    }

    // Slim scrollbar on the right edge.
    float contentH = uiMaxScroll(n) + kGridH;
    if (contentH > kGridH) {
        float barH = kGridH * (kGridH / contentH);
        if (barH < 18.0f)
            barH = 18.0f;
        float maxScroll = uiMaxScroll(n);
        float frac = maxScroll > 0.0f ? Clamp01(app.scroll / maxScroll) : 0.0f;
        float by = kGridY + (kGridH - barH) * frac;
        C2D_DrawRectSolid(316.0f, by, 0.5f, 3.0f, barH, kColAccentD);
    }
}

void UI::DrawInstallButtons(Application& app)
{
    Card(kInstallX, kDetailBtnY, kInstallW, kDetailBtnH, kColMintDim);
    Text("Install", kInstallX + kInstallW * 0.5f + 5.0f,
         kDetailBtnY + (kDetailBtnH - kLineH * 0.5f) * 0.5f, 0.50f, kColMint,
         C2D_AlignCenter);
    if (app.sheet.Ready())
        app.sheet.Draw(Ico_Download, kInstallX + kInstallW * 0.5f - 34.0f,
                       kDetailBtnY + (kDetailBtnH - 12.0f) * 0.5f, 0.75f, kColMint);

    Card(kBackX, kDetailBtnY, kBackW, kDetailBtnH, kColSurface);
    Text("Back", kBackX + kBackW * 0.5f + 5.0f,
         kDetailBtnY + (kDetailBtnH - kLineH * 0.5f) * 0.5f, 0.50f, kColSubtle,
         C2D_AlignCenter);
    if (app.sheet.Ready())
        app.sheet.Draw(Ico_Back, kBackX + kBackW * 0.5f - 32.0f,
                       kDetailBtnY + (kDetailBtnH - 12.0f) * 0.5f, 0.75f, kColSubtle);
}

// ---- top screen ------------------------------------------------------------------

void UI::DrawTop(Application& app)
{
    C2D_TargetClear(m_top, kColBg);
    C2D_SceneBegin(m_top);
    DrawHeader(app);

    if (app.state == AppState::LoadingCatalog) {
        Text("BrewShop", 200.0f, 66.0f, 0.90f, kColAccent, C2D_AlignCenter);
        Text("Loading the Universal-DB catalog...", 200.0f, 116.0f, 0.48f, kColText,
             C2D_AlignCenter);
        float p = app.catalogJob.Started() ? app.catalogJob.Progress() : 0.0f;
        ProgressBar(60.0f, 142.0f, 280.0f, 10.0f, p > 0.02f ? p : 0.02f);
        Text(FormatBytes(app.catalogJob.ReceivedBytes()), 200.0f, 160.0f, 0.40f, kColSubtle,
             C2D_AlignCenter);
        return;
    }

    if (app.state == AppState::CatalogError) {
        Text("Connection failed", 200.0f, 70.0f, 0.70f, kColAmber, C2D_AlignCenter);
        TextWrappedClipped(FitToWidth(app.errorMessage, 340.0f, 0.42f), 30.0f, 110.0f, 340.0f, 3,
                           0.42f, kColSubtle);
        Text("Check your Wi-Fi connection, then tap Retry.", 200.0f, 170.0f, 0.42f, kColText,
             C2D_AlignCenter);
        return;
    }

    const AppEntry* entry = app.DetailEntry();

    if (app.state == AppState::Browse || !entry) {
        // Showcase preview of the highlighted list item.
        size_t selectedApp = 0;
        if (app.catalog.FilteredCount() > 0) {
            size_t sel = app.selected < app.catalog.FilteredCount() ? app.selected : 0;
            selectedApp = app.catalog.FilteredToApp(sel);
        }
        if (app.catalog.Size() == 0)
            return;

        const AppEntry& e = app.catalog.MutableApps()[selectedApp];
        Card(10.0f, 32.0f, 380.0f, 178.0f, kColSurface);

        DrawIconOrPlaceholder(app, selectedApp, 26.0f, 50.0f, 48.0f);

        std::string title = FitToWidth(e.title, 200.0f, 0.55f);
        Text(title, 88.0f, 44.0f, 0.55f, kColText);
        Text(FitToWidth("by " + e.author, 200.0f, 0.45f), 88.0f, 70.0f, 0.45f, kColSubtle);

        std::string stars = FormatStars(e.stars) + " stars";
        if (app.sheet.Ready()) {
            app.sheet.Draw(Ico_Star, 88.0f, 91.0f, 0.75f, kColAccent);
            Text(stars, 103.0f, 90.0f, 0.45f, kColAccent);
        } else {
            Text("* " + stars, 88.0f, 90.0f, 0.45f, kColAccent);
        }
        if (e.updatedTs > 0)
            Text("Updated " + e.updatedText, 88.0f, 108.0f, 0.45f, kColSubtle);

        // Version + install-state column on the right.
        Pill(312.0f, 44.0f, 66.0f, 17.0f, "v" + FitToWidth(e.version, 50.0f, 0.40f), kColLine,
             kColText, 0.40f);
        if (e.updateAvailable)
            Pill(312.0f, 66.0f, 66.0f, 17.0f, "Update", kColAmberD, kColAmber);
        else if (e.installed)
            Pill(312.0f, 66.0f, 66.0f, 17.0f, "Installed", kColMintDim, kColMint);

        // Formats row.
        float fx = 88.0f;
        for (const DownloadInfo& d : e.downloads) {
            Pill(fx, 128.0f, 44.0f, 16.0f, d.isCia ? ".CIA" : ".3DSX", kColLine, kColText, 0.40f);
            fx += 50.0f;
            if (fx > 300.0f)
                break;
        }

        TextWrappedClipped(e.description, 26.0f, 150.0f, 348.0f, 3, 0.45f, kColText);
        Text("A: Details   X: Sort   Y: Refresh   SELECT: Search", 200.0f, 200.0f, 0.40f,
             kColSubtle, C2D_AlignCenter);
        return;
    }

    // ---- Details / InstallPrompt / Installing ----------------------------------
    Card(10.0f, 30.0f, 380.0f, 182.0f, kColSurface);

    DrawIconOrPlaceholder(app, app.detailApp, 26.0f, 46.0f, 96.0f);

    const float colX = 140.0f;
    const float colW = 240.0f;
    std::string title = FitToWidth(entry->title, colW, 0.58f);
    Text(title, colX, 42.0f, 0.58f, kColText);
    Text(FitToWidth("by " + entry->author, colW, 0.45f), colX, 72.0f, 0.45f, kColSubtle);
    if (app.sheet.Ready()) {
        app.sheet.Draw(Ico_Star, colX + 2.0f, 93.0f, 0.75f, kColAccent);
        Text(FormatStars(entry->stars) + " stars", colX + 16.0f, 92.0f, 0.45f, kColAccent);
    } else {
        Text("* " + FormatStars(entry->stars) + " stars", colX, 92.0f, 0.45f, kColAccent);
    }
    if (entry->updatedTs > 0)
        Text("Updated " + entry->updatedText, colX, 110.0f, 0.45f, kColSubtle);

    // Version + available formats as pills.
    float px = colX;
    Pill(px, 132.0f, 64.0f, 17.0f, "v" + FitToWidth(entry->version, 48.0f, 0.40f), kColLine,
         kColText, 0.40f);
    px += 70.0f;
    for (const DownloadInfo& d : entry->downloads) {
        Pill(px, 132.0f, 48.0f, 17.0f, d.isCia ? ".CIA" : ".3DSX",
             d.isCia ? kColMintDim : kColLine, d.isCia ? kColMint : kColText, 0.40f);
        px += 54.0f;
    }

    TextWrappedClipped(entry->description, 26.0f, 154.0f, 348.0f, 3, 0.45f, kColText);

    if (app.state == AppState::Details) {
        if (entry->installed)
            Text("Installed v" + entry->installedVersion +
                     (entry->updateAvailable ? "  -  Update available!" : ""),
                 26.0f, 200.0f, 0.42f, entry->updateAvailable ? kColAmber : kColMint);
        Text("A: Install   B: Back", 374.0f, 200.0f, 0.42f, kColSubtle, C2D_AlignRight);
    } else if (app.state == AppState::Installing) {
        const float bx = 26.0f, by = 196.0f, bw = 348.0f;
        Text("Installing " + entry->title + " ...", bx, 190.0f, 0.45f, kColText);
        float p = app.installPhase == InstallPhase::Download
                      ? app.installJob.Progress()
                      : (app.installPhase == InstallPhase::Apply ? app.installProgress : 1.0f);
        ProgressBar(bx, by + 16.0f, bw, 12.0f, p,
                    app.installSuccess ? kColMint : kColAccent);
        uint64_t recv = app.installJob.ReceivedBytes();
        uint64_t total = app.installJob.TotalBytes();
        std::string line = app.installPhase == InstallPhase::Download
                               ? FormatBytes(recv) + " / " +
                                     (total ? FormatBytes(total) : "network stream") + "   " +
                                     FormatSpeed(app.installJob.SpeedBytesPerSec()) + "   ETA " +
                                     FormatEta(total > recv ? total - recv : 0,
                                               app.installJob.SpeedBytesPerSec())
                               : app.installStatus;
        Text(line, bx, by + 32.0f, 0.40f, kColSubtle);
        if (app.installPhase != InstallPhase::Done)
            Text("B: Cancel", 374.0f, 214.0f, 0.42f, kColSubtle, C2D_AlignRight);
    } else if (app.state == AppState::InstallPrompt) {
        // Keep the detail visible; the modal lives on the bottom screen.
        Text("Choose a format on the touch screen...", 200.0f, 206.0f, 0.42f, kColSubtle,
             C2D_AlignCenter);
    }
}

// ---- bottom screen -----------------------------------------------------------------

void UI::DrawBottom(Application& app)
{
    C2D_TargetClear(m_bottom, kColBg);
    C2D_SceneBegin(m_bottom);

    switch (app.state) {
    case AppState::LoadingCatalog: {
        DrawTabs(app);
        Text("Fetching catalog...", 160.0f, 90.0f, 0.50f, kColText, C2D_AlignCenter);
        float p = app.catalogJob.Started() ? app.catalogJob.Progress() : 0.0f;
        ProgressBar(40.0f, 120.0f, 240.0f, 10.0f, p > 0.02f ? p : 0.02f);
        Text("Please keep the console connected to Wi-Fi.", 160.0f, 150.0f, 0.40f, kColSubtle,
             C2D_AlignCenter);
        break;
    }

    case AppState::CatalogError: {
        Text("Catalog unavailable", 160.0f, 70.0f, 0.55f, kColAmber, C2D_AlignCenter);
        Text("Tap Retry once your Wi-Fi is back.", 160.0f, 110.0f, 0.45f, kColText,
             C2D_AlignCenter);
        Card(kRetryX, kRetryY, kRetryW, kRetryH, kColMintDim);
        Text("Retry", kRetryX + kRetryW * 0.5f, kRetryY + (kRetryH - kLineH * 0.5f) * 0.5f,
             0.50f, kColMint, C2D_AlignCenter);
        Text("Y: Retry   B: Exit", 160.0f, 200.0f, 0.42f, kColSubtle, C2D_AlignCenter);
        break;
    }

    case AppState::Browse: {
        DrawTabs(app);

        // Action bar.
        const bool icons = app.sheet.Ready();
        Card(kSearchX, kActionY, kSearchW, kActionH, kColSurface);
        if (icons) {
            app.sheet.Draw(Ico_Search, kSearchX + 6.0f, kActionY + 5.5f, 0.75f,
                           app.query.empty() ? kColSubtle : kColAccent);
        }
        Text(app.query.empty() ? "Search" : "Search: " + FitToWidth(app.query, 40.0f, 0.40f),
             kSearchX + (icons ? 20.0f : 10.0f),
             kActionY + (kActionH - kLineH * 0.45f) * 0.5f, 0.45f,
             app.query.empty() ? kColSubtle : kColAccent);

        Card(kSortX, kActionY, kSortW, kActionH, kColSurface);
        if (icons) {
            app.sheet.Draw(Ico_Sort, kSortX + 6.0f, kActionY + 5.5f, 0.75f, kColSubtle);
        }
        Text(SortModeLabel(app.sortMode), kSortX + (icons ? 20.0f : 10.0f),
             kActionY + (kActionH - kLineH * 0.45f) * 0.5f, 0.45f, kColText);

        Card(kRefreshX, kActionY, kRefreshW, kActionH, kColSurface);
        if (icons) {
            app.sheet.Draw(Ico_Refresh,
                           kRefreshX + (kRefreshW - 12.0f) * 0.5f, kActionY + 5.5f,
                           0.75f, kColSubtle);
        }
        Text("REFRESH", kRefreshX + kRefreshW * 0.5f,
             kActionY + (icons ? 17.5f : (kActionH - kLineH * 0.40f) * 0.5f), 0.40f,
             kColSubtle, C2D_AlignCenter);

        size_t n = app.catalog.FilteredCount();
        Text(std::to_string(n) + " apps", 316.0f, kActionY + (kActionH - kLineH * 0.42f) * 0.5f,
             0.42f, kColSubtle, C2D_AlignRight);

        DrawGrid(app);
        break;
    }

    case AppState::Details:
    case AppState::InstallPrompt:
    default: {
        DrawTabs(app);
        if (app.state == AppState::InstallPrompt)
            C2D_DrawRectSolid(0.0f, 0.0f, 0.44f, 320.0f, 240.0f,
                              C2D_Color32(0x00, 0x00, 0x00, 0x90));

        if (app.state == AppState::InstallPrompt) {
            // Modal card.
            const AppEntry* e = app.DetailEntry();
            Card(kModalX, kModalY, kModalW, kModalH, kColSurface);
            std::string t = e ? FitToWidth(e->title, kModalW - 24.0f, 0.48f) : std::string();
            Text(t, kModalX + kModalW * 0.5f, kModalY + 12.0f, 0.48f, kColText, C2D_AlignCenter);
            Text("How would you like to install?", kModalX + kModalW * 0.5f, kModalY + 36.0f,
                 0.42f, kColSubtle, C2D_AlignCenter);

            bool hasCia = false, has3dsx = false;
            if (e) {
                for (const DownloadInfo& d : e->downloads) {
                    if (d.isCia)
                        hasCia = true;
                    else
                        has3dsx = true;
                }
            }
            if (hasCia && has3dsx) {
                const bool icons = app.sheet.Ready();
                Card(kModalBtnX, kModalBtn1Y, kModalBtnW, kModalBtnH, kColMintDim);
                Text("Install CIA (Home Menu)", kModalBtnX + kModalBtnW * 0.5f + 6.0f,
                     kModalBtn1Y + (kModalBtnH - kLineH * 0.44f) * 0.5f, 0.44f, kColMint,
                     C2D_AlignCenter);
                if (icons)
                    app.sheet.Draw(Ico_Cia, kModalBtnX + 16.0f, kModalBtn1Y + 9.0f, 0.75f,
                                   kColMint);
                Card(kModalBtnX, kModalBtn2Y, kModalBtnW, kModalBtnH, kColSurface);
                Text("Download 3DSX (Homebrew Launcher)",
                     kModalBtnX + kModalBtnW * 0.5f + 6.0f,
                     kModalBtn2Y + (kModalBtnH - kLineH * 0.44f) * 0.5f, 0.44f, kColText,
                     C2D_AlignCenter);
                if (icons)
                    app.sheet.Draw(Ico_Smdx, kModalBtnX + 16.0f, kModalBtn2Y + 9.0f, 0.75f,
                                   kColSubtle);
            } else {
                // Only one format: the same button carries both roles.
                Card(kModalBtnX, kModalBtn1Y, kModalBtnW, kModalBtnH, kColMintDim);
                std::string label = hasCia ? "Install CIA" : "Download 3DSX";
                Text(label, kModalBtnX + kModalBtnW * 0.5f,
                     kModalBtn1Y + (kModalBtnH - kLineH * 0.44f) * 0.5f, 0.44f,
                     hasCia ? kColMint : kColText, C2D_AlignCenter);
            }
            Card(kModalBtnX, kModalCancelY, kModalBtnW, kModalBtnH, kColLine);
            Text("Cancel", kModalBtnX + kModalBtnW * 0.5f + 6.0f,
                 kModalCancelY + (kModalBtnH - kLineH * 0.44f) * 0.5f, 0.44f, kColSubtle,
                 C2D_AlignCenter);
            if (app.sheet.Ready())
                app.sheet.Draw(Ico_Cancel, kModalBtnX + 16.0f, kModalCancelY + 9.0f, 0.75f,
                               kColSubtle);
        } else {
            DrawInstallButtons(app);
            const AppEntry* e = app.DetailEntry();
            if (e && e->installed) {
                Text("Already installed - reinstalling will update it.", 160.0f, 164.0f, 0.42f,
                     kColSubtle, C2D_AlignCenter);
            }
            Text("A: Install   B: Back", 160.0f, 210.0f, 0.42f, kColSubtle, C2D_AlignCenter);
        }
        break;
    }

    case AppState::Installing: {
        const AppEntry* e = app.DetailEntry();
        std::string title = e ? e->title : "package";

        Text("Installing " + title, 160.0f, 48.0f, 0.50f, kColText, C2D_AlignCenter);

        float p = app.installPhase == InstallPhase::Download
                      ? app.installJob.Progress()
                      : (app.installPhase == InstallPhase::Apply ? app.installProgress : 1.0f);
        ProgressBar(24.0f, 84.0f, 272.0f, 14.0f, p, app.installSuccess ? kColMint : kColAccent);

        uint64_t recv = app.installJob.ReceivedBytes();
        uint64_t total = app.installJob.TotalBytes();
        if (app.installPhase == InstallPhase::Download) {
            Text(FormatBytes(recv) + " / " +
                     (total ? FormatBytes(total) : "network stream") + "   " +
                     FormatSpeed(app.installJob.SpeedBytesPerSec()) + "   ETA " +
                     FormatEta(total > recv ? total - recv : 0, app.installJob.SpeedBytesPerSec()),
                 160.0f, 108.0f, 0.42f, kColSubtle, C2D_AlignCenter);
        } else {
            Text(app.installStatus, 160.0f, 108.0f, 0.42f, kColSubtle, C2D_AlignCenter);
        }

        if (app.installPhase == InstallPhase::Download) {
            Card(kCancelX, kCancelY, kCancelW, kCancelH, kColSurface);
            Text("Cancel", kCancelX + kCancelW * 0.5f,
                 kCancelY + (kCancelH - kLineH * 0.48f) * 0.5f, 0.48f, kColSubtle,
                 C2D_AlignCenter);
        }
        break;
    }
    }
}

} // namespace bsw
