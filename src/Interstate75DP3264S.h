// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <atomic>

#if !defined(PICO_RP2350)
#error "Interstate75 DP3264S requires an RP2350 target"
#endif

#include "DP3264SBackend.h"

class Interstate75DP3264S : public GFXcanvas16 {
public:
    using Diagnostics = PanelDiagnostics;

    static constexpr uint16_t Width = DP3264SBackend::Width;
    static constexpr uint16_t Height = DP3264SBackend::Height;
    static constexpr uint8_t DefaultBrightnessShift = 2;

    Interstate75DP3264S();

    // Call from setup1(). The object owns the panel PIO, DMA and IRQ resources.
    // Returns false if the RGB565 canvas or a required hardware resource is
    // unavailable. Only one initialized instance is supported.
    bool begin(uint8_t brightnessShift = DefaultBrightnessShift);
    bool isReady() const;

    // Encodes and uploads the completed RGB565 canvas. The panel refreshes
    // autonomously; call only after the content changes.
    bool show();

    void requestFullResync();
    uint8_t setBrightnessShift(uint8_t shift);
    Diagnostics readDiagnostics(bool resetMinimum = true);

    // Compatibility spelling used by existing sketches. Returned colours are
    // standard RGB565 values understood by Adafruit GFX.
    static constexpr uint16_t Color888(uint8_t red, uint8_t green, uint8_t blue)
    {
        return static_cast<uint16_t>(((red & 0xf8u) << 8) |
                                     ((green & 0xfcu) << 3) |
                                     (blue >> 3));
    }

private:
    DP3264SBackend backend_;
    std::atomic<bool> ready_{false};
};
