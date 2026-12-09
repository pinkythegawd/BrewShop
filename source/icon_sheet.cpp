// BrewShop - icon_sheet.cpp
// UI chrome spritesheet loader (see header).
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "icon_sheet.hpp"

#include "image_decode.hpp"
#include "logger.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace bsw {

namespace {

constexpr u32 kCell = 16;

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>* out)
{
    if (path.empty())
        return false;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > (long)(2 * 1024 * 1024)) {
        fclose(f);
        return false;
    }
    out->resize((size_t)size);
    bool ok = fread(out->data(), 1, out->size(), f) == out->size();
    fclose(f);
    return ok;
}

bool IsPow2(u32 v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

} // namespace

void IconSheet::Shutdown()
{
    for (C2D_Image& img : m_images) {
        if (img.tex && img.subtex)
            free(const_cast<Tex3DS_SubTexture*>(img.subtex));
        img.tex = nullptr;
        img.subtex = nullptr;
    }
    if (m_tex) {
        C3D_TexDelete(m_tex);
        free(m_tex);
        m_tex = nullptr;
    }
    m_ready = false;
    m_cols = 0;
}

bool IconSheet::Load(const std::string& overridePath, const std::string& bundledPath)
{
    Shutdown();

    std::vector<uint8_t> file;
    const char* source = nullptr;
    if (ReadFileBytes(overridePath, &file)) {
        source = "SD icon pack";
    } else if (ReadFileBytes(bundledPath, &file)) {
        source = "bundled sheet";
    } else {
        Logger::Warn("No icon sheet found (SD pack or romfs); using text chrome");
        return false;
    }

    u32 w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!DecodeImage(file, &w, &h, &rgba)) {
        Logger::Error("Icon sheet (%s) could not be decoded", source);
        return false;
    }
    if (w != h || !IsPow2(w) || w < 16 || w > 512) {
        Logger::Error("Icon sheet (%s) must be a square power-of-two PNG", source);
        return false;
    }

    C3D_Tex* tex = (C3D_Tex*)malloc(sizeof(C3D_Tex));
    if (!tex)
        return false;
    memset(tex, 0, sizeof(C3D_Tex));
    if (!C3D_TexInit(tex, (u16)w, (u16)h, GPU_RGBA8)) {
        free(tex);
        Logger::Error("Icon sheet (%s): C3D_TexInit failed", source);
        return false;
    }
    memset(tex->data, 0, tex->size);

    // 8x8-tiled PICA200 upload.
    const uint8_t* src = rgba.data();
    uint8_t* base = (uint8_t*)tex->data;
    for (u32 j = 0; j < h; ++j) {
        for (u32 i = 0; i < w; ++i) {
            const uint8_t* p = src + ((size_t)j * w + i) * 4;
            const uint32_t v = ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) |
                               ((uint32_t)p[1] << 8) | (uint32_t)p[0];
            const u32 dst = ((((j >> 3) * (w >> 3) + (i >> 3)) << 6) +
                             ((i & 1) | ((j & 1) << 1) | ((i & 2) << 1) |
                              ((j & 2) << 2) | ((i & 4) << 2) | ((j & 4) << 3))) * 4;
            memcpy(base + dst, &v, sizeof(u32));
        }
    }

    C3D_TexSetFilter(tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    m_tex = tex;
    m_cols = (int)(w / kCell);
    const int rows = (int)(h / kCell);

    for (int id = 0; id < Ico_Count; ++id) {
        const int col = id % m_cols;
        const int row = id / m_cols;
        if (row >= rows)
            break; // pack provides fewer glyphs: rest stay text-only

        Tex3DS_SubTexture* subtex =
            (Tex3DS_SubTexture*)malloc(sizeof(Tex3DS_SubTexture));
        if (!subtex)
            continue;
        subtex->width = kCell;
        subtex->height = kCell;
        subtex->left = (float)(col * kCell) / (float)w;
        subtex->top = 1.0f - (float)(row * kCell) / (float)h;
        subtex->right = (float)((col + 1) * kCell) / (float)w;
        subtex->bottom = 1.0f - (float)((row + 1) * kCell) / (float)h;

        m_images[id].tex = tex;
        m_images[id].subtex = subtex;
    }

    m_ready = true;
    Logger::Info("Icon sheet loaded (%s): %ux%u, %d cells", source, w, h, m_cols * rows);
    return true;
}

void IconSheet::Draw(int id, float x, float y, float scale, u32 color) const
{
    if (!m_ready || id < 0 || id >= Ico_Count)
        return;
    const C2D_Image& img = m_images[id];
    if (!img.tex || !img.subtex)
        return;

    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, 1.0f);
    C2D_DrawImageAt(img, x, y, 0.48f, &tint, scale, scale);
}

} // namespace bsw
