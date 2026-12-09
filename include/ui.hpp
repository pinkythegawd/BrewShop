// BrewShop - ui.hpp
// Citro2D eShop-style dual-screen storefront renderer with touch support.
//
// Top screen (400x240): header, showcase preview card, detail view,
//   install progress.
// Bottom screen (320x240): touch tabs, action bar, 2-column app grid,
//   install modal, live install progress.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <citro3d.h>
#include <citro2d.h>

#include <cstdint>
#include <string>

namespace bsw {

class Application; // defined in app.hpp

// ---- eShop dark storefront palette -----------------------------------------

constexpr u32 kColBg      = C2D_Color32(0x11, 0x13, 0x19, 0xFF); // Deep Obsidian
constexpr u32 kColSurface = C2D_Color32(0x1B, 0x1F, 0x2B, 0xFF); // Slate Card
constexpr u32 kColCardHi  = C2D_Color32(0x25, 0x2A, 0x3C, 0xFF); // selected card
constexpr u32 kColAccent  = C2D_Color32(0xFF, 0x3E, 0x8A, 0xFF); // Electric Pink
constexpr u32 kColAccentD = C2D_Color32(0x8A, 0x24, 0x54, 0xFF); // pink dim edge
constexpr u32 kColMint    = C2D_Color32(0x2E, 0xE5, 0x9D, 0xFF); // Install / mint
constexpr u32 kColMintDim = C2D_Color32(0x1D, 0x6F, 0x51, 0xFF);
constexpr u32 kColAmber   = C2D_Color32(0xFF, 0xB0, 0x20, 0xFF); // Update badge
constexpr u32 kColAmberD  = C2D_Color32(0x7A, 0x56, 0x0F, 0xFF);
constexpr u32 kColText    = C2D_Color32(0xF4, 0xF6, 0xFA, 0xFF); // primary text
constexpr u32 kColSubtle  = C2D_Color32(0x94, 0x9D, 0xB2, 0xFF); // secondary text
constexpr u32 kColLine    = C2D_Color32(0x2A, 0x30, 0x42, 0xFF); // hairlines
constexpr u32 kColShadow  = C2D_Color32(0x00, 0x00, 0x00, 0x50); // card shadow

// ---- bottom-screen touch geometry (320x240) ---------------------------------

constexpr float kTabX0 = 1.0f;
constexpr float kTabW  = 62.0f;
constexpr float kTabGap = 2.0f;
constexpr float kTabY = 2.0f;
constexpr float kTabH = 26.0f;

constexpr float kActionY = 30.0f, kActionH = 26.0f;
constexpr float kSearchX = 4.0f,   kSearchW = 84.0f;
constexpr float kSortX   = 92.0f,  kSortW   = 108.0f;
constexpr float kRefreshX= 204.0f, kRefreshW= 52.0f;

constexpr float kGridY   = 60.0f;
constexpr float kGridX0  = 4.0f;
constexpr float kCardW   = 150.0f;
constexpr float kCardH   = 76.0f;
constexpr float kCardGapX = 6.0f, kCardGapY = 6.0f;
constexpr float kGridH = 178.0f; // grid viewport height (kGridY .. 238)

// Detail-mode action buttons.
constexpr float kDetailBtnY = 96.0f, kDetailBtnH = 44.0f;
constexpr float kInstallX = 4.0f,   kInstallW = 152.0f;
constexpr float kBackX    = 164.0f, kBackW    = 152.0f;

// Installing-mode cancel button.
constexpr float kCancelX = 100.0f, kCancelY = 150.0f, kCancelW = 120.0f, kCancelH = 34.0f;

// Install modal (bottom screen).
constexpr float kModalX = 36.0f, kModalY = 54.0f, kModalW = 248.0f, kModalH = 132.0f;
constexpr float kModalBtnX = 52.0f, kModalBtnW = 216.0f, kModalBtnH = 26.0f;
constexpr float kModalBtn1Y = 104.0f;
constexpr float kModalBtn2Y = 140.0f;
constexpr float kModalCancelY = 196.0f; // compact cancel strip below the modal

// Overlay (loading/error) retry button.
constexpr float kRetryX = 100.0f, kRetryY = 148.0f, kRetryW = 120.0f, kRetryH = 34.0f;

// Which interactive page the bottom screen is currently showing.
enum UiMode : int {
    UM_Browse = 0,   // tabs + action bar + grid
    UM_Details,      // tabs + Install / Back
    UM_Installing,   // progress + Cancel
    UM_Modal,        // CIA / 3DSX choice modal
    UM_Overlay,      // loading or error overlay
};

// Bottom-screen hit classification (also serves tap detection).
enum TouchRegion : int {
    TR_None = 0,
    TR_Search,
    TR_Sort,
    TR_Refresh,
    TR_Tab,          // + category id (uiTabAt)
    TR_Grid,         // grid strip; precise card via uiCardIndexAt
    TR_InstallBtn,
    TR_BackBtn,
    TR_CancelInstall,
    TR_ModalBtn1,    // Install CIA
    TR_ModalBtn2,    // Download 3DSX
    TR_ModalCancel,
    TR_Retry,
};

TouchRegion uiTouchRegion(float x, float y, bool isDrag, UiMode mode);
int uiTabAt(float x, float y);
// Returns the visible grid card index under (x, y) given the current scroll,
// or -1 when the point is not over a card.
int uiCardIndexAt(float x, float y, float scroll, size_t itemCount);
// Top-edge Y of the grid cell for an item index (screen coords, no scroll).
float uiCardYForIndex(int index);
// Scroll clamp for a grid holding `itemCount` items.
float uiMaxScroll(size_t itemCount);

// ---- small formatting helpers -----------------------------------------------

std::string FormatStars(int stars);                 // 1234 -> "1.2k"
std::string FormatBytes(uint64_t bytes);            // 1536 -> "1.5 KB"
std::string FormatSpeed(uint64_t bytesPerSec);      // -> "142 KB/s"
std::string FormatEta(uint64_t remaining, uint64_t bytesPerSec); // -> "0:42"

// ---- renderer ---------------------------------------------------------------

class UI {
public:
    bool Init(); // creates render targets + text buffers
    void Shutdown();

    void DrawTop(Application& app);    // call inside C3D_FrameBegin/End
    void DrawBottom(Application& app);

    float MeasureWidth(const std::string& text, float scale);
    std::string FitToWidth(const std::string& text, float maxW, float scale);

private:
    // Rounded rectangle assembled from two side bands, one full-height band
    // and four corner ellipses (citro2d has no corner-radius primitive).
    void RoundedRect(float x, float y, float w, float h, u32 fill, float radius = 6.0f);
    void Text(const std::string& str, float x, float y, float scale, u32 color,
              u32 align = C2D_AlignLeft);
    void TextWrappedClipped(const std::string& str, float x, float y, float wrapW,
                            int maxLines, float scale, u32 color);
    void Card(float x, float y, float w, float h, u32 fill, float radius = 6.0f);
    void Pill(float x, float y, float w, float h, const std::string& label,
              u32 bg, u32 fg, float scale = 0.42f);
    void WifiBars(Application& app, float x, float y, int level);
    void ProgressBar(float x, float y, float w, float h, float frac, u32 fill = kColAccent);
    void DrawPlaceholderIcon(Application& app, float x, float y, float size, const std::string& title);
    void DrawIconOrPlaceholder(Application& app, size_t appIdx, float x, float y,
                               float fitSize);
    void DrawHeader(Application& app);
    void DrawTabs(Application& app);
    void DrawGrid(Application& app);
    void DrawInstallButtons(Application& app);

    C3D_RenderTarget* m_top = nullptr;
    C3D_RenderTarget* m_bottom = nullptr;
    C2D_TextBuf m_buf = nullptr;     // draw buffer
    C2D_TextBuf m_measure = nullptr; // measure buffer
};

} // namespace bsw
