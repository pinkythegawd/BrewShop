// BrewShop - icon_sheet.hpp
// UI chrome spritesheet: a single texture of 16x16 white glyphs that are
// recolored at draw time via a citro2d image tint.
//
// The sheet is bundled in romfs (romfs:/gfx/icons.png) and can be overridden
// by a user "icon pack" at sdmc:/3ds/BrewShop/theme/icons.png. Any sheet
// must be a square power-of-two PNG (RGBA), with 16x16 cells; cell order
// matches the IconId enum below (see .github/gen_icons.py).
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <citro3d.h>
#include <citro2d.h>

#include <string>

namespace bsw {

enum IconId : int {
    Ico_Discover = 0,
    Ico_Games,
    Ico_Emulators,
    Ico_Tools,
    Ico_Installed,
    Ico_Search,
    Ico_Sort,
    Ico_Refresh,
    Ico_Star,
    Ico_Cia,
    Ico_Smdx,
    Ico_Wifi0,
    Ico_Wifi1,
    Ico_Wifi2,
    Ico_Wifi3,
    Ico_Update,
    Ico_Back,
    Ico_Download,
    Ico_Cancel,
    Ico_Placeholder,
    Ico_Folder,
    Ico_Count,
};

class IconSheet {
public:
    // Tries the SD override pack first, then falls back to the bundled
    // romfs sheet. Safe to call when neither exists (stays unready and the
    // UI falls back to text-only chrome).
    bool Load(const std::string& overridePath, const std::string& bundledPath);
    void Shutdown();

    bool Ready() const { return m_ready; }

    // Glyph cell size in pixels (16).
    static constexpr float Cell() { return 16.0f; }

    // Draws glyph `id` at (x, y) scaled by `scale`, recolored to `color`.
    // No-op when the sheet is not ready.
    void Draw(int id, float x, float y, float scale, u32 color) const;

private:
    C3D_Tex* m_tex = nullptr;
    C2D_Image m_images[Ico_Count]{};
    int m_cols = 0;
    bool m_ready = false;
};

} // namespace bsw
