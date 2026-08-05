// SPDX-License-Identifier: GPL-3.0-only
#include "DP3264SFrameEncoder.h"

#include <array>
#include <cassert>
#include <cstdint>

namespace {

using namespace dp3264s_frame_encoder;

constexpr uint8_t nativeByte(uint8_t red, uint8_t green, uint8_t blue,
                             std::size_t plane, bool lower)
{
    const uint8_t channels = static_cast<uint8_t>(((red >> plane) & 1u) |
                                                  (((green >> plane) & 1u) << 1u) |
                                                  (((blue >> plane) & 1u) << 2u));
    return static_cast<uint8_t>(0x40u | (lower ? channels << 3u : channels));
}

using Frame = std::array<uint8_t, kOutputBytes>;

void expectPixel(const Frame &encoded, std::size_t x, std::size_t y,
                 uint8_t red, uint8_t green, uint8_t blue)
{
    const std::size_t pixel = (y % (kHeight / 2)) * kWidth + x;
    const bool lower = y >= kHeight / 2;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
        assert(encoded[plane * kPlaneBytes + pixel] ==
               nativeByte(red, green, blue, plane, lower));
    }
}

void expectBlack(const Frame &encoded)
{
    for (uint8_t byte : encoded) assert(byte == 0x40);
}

}  // namespace

int main()
{
    constexpr std::size_t kStride = kWidth + 3;
    std::array<uint16_t, kStride * kHeight> source{};
    Frame encoded{};

    // Output size is exactly four 128x32 bitplanes, and black preserves the
    // mandatory DIRECT_OUTPUT bit in every byte.
    static_assert(kOutputBytes == 16384);
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    expectBlack(encoded);

    // RGB primaries and white each occupy the expected RGB bit in every plane.
    source.fill(0);
    source[0] = 0xffff;
    source[1] = 0xf800;
    source[2] = 0x07e0;
    source[3] = 0x001f;
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    expectPixel(encoded, 0, 0, 0x0f, 0x0f, 0x0f);
    expectPixel(encoded, 1, 0, 0x0f, 0x00, 0x00);
    expectPixel(encoded, 2, 0, 0x00, 0x0f, 0x00);
    expectPixel(encoded, 3, 0, 0x00, 0x00, 0x0f);

    // RGB565 discards the low 1/2/1 component bits while retaining RGB444.
    source.fill(0);
    source[4] = 0x96d3;  // RGB565 -> RGB444 0x9, 0xd, 0x9
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    expectPixel(encoded, 4, 0, 0x09, 0x0d, 0x09);

    // The matching lower-half pixel shares its byte but occupies bits 3..5.
    source.fill(0);
    source[19] = 0xf800;
    source[(kHeight / 2) * kStride + 19] = 0x07e0;
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
        assert(encoded[plane * kPlaneBytes + 19] == 0x51);
    }

    // Corner pixels prove row addressing, including the bottom-half mapping.
    source.fill(0);
    source[0] = 0xf800;
    source[kWidth - 1] = 0x07e0;
    source[(kHeight - 1) * kStride] = 0x001f;
    source[(kHeight - 1) * kStride + kWidth - 1] = 0xffff;
    assert(encode(source.data(), kStride, encoded.data(), encoded.size()));
    expectPixel(encoded, 0, 0, 0x0f, 0, 0);
    expectPixel(encoded, kWidth - 1, 0, 0, 0x0f, 0);
    expectPixel(encoded, 0, kHeight - 1, 0, 0, 0x0f);
    expectPixel(encoded, kWidth - 1, kHeight - 1, 0x0f, 0x0f, 0x0f);

    // A larger output buffer is accepted and bytes beyond the native frame
    // remain untouched. Invalid input leaves the destination untouched.
    std::array<uint8_t, kOutputBytes + 4> oversized{};
    oversized.fill(0xa5);
    assert(encode(source.data(), kStride, oversized.data(), oversized.size()));
    for (std::size_t i = kOutputBytes; i < oversized.size(); ++i)
        assert(oversized[i] == 0xa5);

    encoded.fill(0xa5);
    const Frame before = encoded;
    assert(!encode(nullptr, kStride, encoded.data(), encoded.size()));
    assert(!encode(source.data(), kWidth - 1, encoded.data(), encoded.size()));
    assert(!encode(source.data(), kStride, nullptr, encoded.size()));
    assert(!encode(source.data(), kStride, encoded.data(), encoded.size() - 1));
    assert(encoded == before);
}
