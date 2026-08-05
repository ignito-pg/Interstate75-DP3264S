// SPDX-License-Identifier: GPL-3.0-only
#include "DP3264SFrameEncoder.h"

#include <array>
#include <cassert>
#include <cstdint>

namespace {

using namespace dp3264s_frame_encoder;

void expectPixel(const std::array<uint8_t, kOutputBytes> &encoded,
                 std::size_t x, std::size_t y, uint8_t red, uint8_t green,
                 uint8_t blue)
{
    const std::size_t pixel = (y % (kHeight / 2)) * kWidth + x;
    const uint8_t shift = y < (kHeight / 2) ? 0 : 3;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
        const uint8_t expected = static_cast<uint8_t>(
            (((red >> plane) & 1u) | (((green >> plane) & 1u) << 1u) |
             (((blue >> plane) & 1u) << 2u))
            << shift);
        const uint8_t mask = static_cast<uint8_t>(0x07u << shift);
        const uint8_t actual = encoded[plane * kPlaneBytes + pixel];
        assert((actual & mask) == expected);
        assert((actual & 0x40u) != 0);
    }
}

}  // namespace

int main()
{
    constexpr std::size_t kStride = kWidth + 3;
    std::array<uint16_t, kStride * kHeight> source{};
    std::array<uint8_t, kOutputBytes> encoded{};

    // RGB565 values exercise all four retained bits of every component.
    source[5] = 0xf79e;
    source[47 * kStride + 5] = 0x4a69;
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    expectPixel(encoded, 5, 0, 0x0f, 0x0f, 0x0f);
    expectPixel(encoded, 5, 47, 0x04, 0x04, 0x04);

    // Other locations retain only the DIRECT_OUTPUT mask.
    assert(encoded[0] == 0x40);
    assert(encoded[kPlaneBytes + 1] == 0x40);

    const auto before = encoded;
    assert(!encode(nullptr, kStride, encoded.data(), encoded.size()));
    assert(!encode(source.data(), kWidth - 1, encoded.data(), encoded.size()));
    assert(!encode(source.data(), kStride, encoded.data(), encoded.size() - 1));
    assert(encoded == before);
}
