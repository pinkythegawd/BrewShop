// BrewShop - image_decode.hpp
// Shared PNG/JPEG -> linear RGBA8888 decoder used by the icon cache and the
// UI icon spritesheet loader.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <3ds.h>

#include <cstdint>
#include <vector>

namespace bsw {

// Decodes a PNG or JPEG payload (sniffed by magic bytes) into a tightly
// packed RGBA8888 buffer. Returns false on any failure.
bool DecodeImage(const std::vector<uint8_t>& data, uint32_t* outW, uint32_t* outH,
                 std::vector<uint8_t>* outRgba);

} // namespace bsw
