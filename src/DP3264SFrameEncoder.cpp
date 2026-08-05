// SPDX-License-Identifier: GPL-3.0-only
//
// See DP3264SFrameEncoder.h for the provenance of this layout.
#include "DP3264SFrameEncoder.h"

#include <cstring>

namespace dp3264s_frame_encoder {
namespace {

// DMD_Config.h enables DIRECT_OUTPUT. Its clock/data packing reserves bit 6
// in every native byte, including black pixels.
constexpr uint8_t kOutputMask = 0x40;

}  // namespace

bool encode(const uint16_t *rgb565, std::size_t stride, uint8_t *output,
            std::size_t outputBytes)
{
    if (rgb565 == nullptr || output == nullptr || stride < kWidth ||
        outputBytes < kOutputBytes) {
        return false;
    }

    // Each physical byte carries one pixel from the top half in bits 0..2 and
    // its matching bottom-half pixel in bits 3..5. Start with the mandatory
    // DIRECT_OUTPUT bit and OR all colour planes into the cleared fields.
    std::memset(output, kOutputMask, kOutputBytes);

    for (std::size_t y = 0; y < kHeight; ++y) {
        const uint16_t *source = rgb565 + y * stride;
        const std::size_t row = y % (kHeight / 2);
        const uint8_t channelShift = y < (kHeight / 2) ? 0 : 3;

        for (std::size_t x = 0; x < kWidth; ++x) {
            const uint16_t color = source[x];
            // This is DMD_RGB_BASE::extractColors() with its default RGB
            // channel order: reduce RGB565 to the panel's RGB444 precision.
            const uint8_t red = static_cast<uint8_t>(color >> 12);
            const uint8_t green = static_cast<uint8_t>((color >> 7) & 0x0f);
            const uint8_t blue = static_cast<uint8_t>((color >> 1) & 0x0f);
            const std::size_t pixel = row * kWidth + x;

            for (std::size_t plane = 0; plane < kPlanes; ++plane) {
                uint8_t packed = 0;
                const uint8_t componentBit = static_cast<uint8_t>(1u << plane);
                if ((red & componentBit) != 0) packed |= 0x01;
                if ((green & componentBit) != 0) packed |= 0x02;
                if ((blue & componentBit) != 0) packed |= 0x04;
                output[plane * kPlaneBytes + pixel] |=
                    static_cast<uint8_t>(packed << channelShift);
            }
        }
    }

    return true;
}

}  // namespace dp3264s_frame_encoder
