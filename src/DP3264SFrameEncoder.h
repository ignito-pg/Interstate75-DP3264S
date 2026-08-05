// SPDX-License-Identifier: GPL-3.0-only
//
// RGB565-to-DP3264S native framebuffer encoder.
//
// The native layout is derived from DMD_RGB_BASE::drawPixel() for
// RGB128x64plainS32 with COLOR_4BITS and DIRECT_OUTPUT enabled.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dp3264s_frame_encoder {

constexpr std::size_t kWidth = 128;
constexpr std::size_t kHeight = 64;
constexpr std::size_t kPlanes = 4;
constexpr std::size_t kPlaneBytes = kWidth * (kHeight / 2);
constexpr std::size_t kOutputBytes = kPlaneBytes * kPlanes;

// Encodes a 128x64 RGB565 raster into the DP3264S native 4-bit-per-channel
// bitplane layout. Stride is measured in uint16_t pixels and may exceed
// kWidth. outputBytes must be at least kOutputBytes. Returns false and leaves
// output untouched when an argument is invalid.
bool encode(const uint16_t *rgb565, std::size_t stride, uint8_t *output,
            std::size_t outputBytes);

}  // namespace dp3264s_frame_encoder
