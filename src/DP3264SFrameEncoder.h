// SPDX-License-Identifier: GPL-3.0-only
//
// RGB565-to-DP3264S RGB444 framebuffer encoder.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dp3264s_frame_encoder {

constexpr std::size_t kWidth = 128;
constexpr std::size_t kHeight = 64;
constexpr std::size_t kPlanes = 4;
constexpr std::size_t kPlaneBytes = kWidth * (kHeight / 2);
constexpr std::size_t kOutputBytes = kPlaneBytes * kPlanes;

// Encodes a 128×64 raster. `stride` is in pixels and may exceed `kWidth`.
// Requires `outputBytes >= kOutputBytes`; invalid arguments leave output unchanged.
bool encode(const uint16_t *rgb565, std::size_t stride, uint8_t *output,
            std::size_t outputBytes);

}  // namespace dp3264s_frame_encoder
