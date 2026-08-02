// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <Arduino.h>
#include <atomic>

#if !defined(PICO_RP2350)
#error "Interstate75 DP3264S requires an RP2350 target"
#endif

#include "DMD_SPWM_Driver_RP.h"

class Interstate75DP3264S
    : public DMD_RGB_DP3264<RGB128x64plainS32, COLOR_4BITS> {
public:
    struct Diagnostics {
        uint32_t uploads;
        uint32_t lastRowIrqs;
        uint32_t minimumRowIrqs;
        uint32_t uploadUs;
        uint32_t frameWaitUs;
        uint32_t muxWraps;
        uint32_t rowCorrections;
        uint8_t vsyncCycle;
        uint8_t vsyncRow;
    };

    static constexpr uint8_t Width = 128;
    static constexpr uint8_t Height = 64;
    static constexpr uint8_t DefaultBrightnessShift = 2;

    Interstate75DP3264S();

    // Call from setup1(). This library owns the panel PIO and IRQ resources.
    void begin(uint8_t brightnessShift = DefaultBrightnessShift);
    bool isReady() const;

    // Uploads the completed framebuffer. The panel refreshes autonomously;
    // call only when the content changes, not continuously from loop1().
    void show();

    // Makes the next show() use the visible stop/reinitialize recovery path.
    void requestFullResync();

    uint8_t setBrightnessShift(uint8_t shift);

    // Call on core 1 only. Publish the returned value to core 0 through an
    // SPSC mailbox if it is needed for logging or network telemetry.
    Diagnostics readDiagnostics(bool resetMinimum = true);

private:
    using Matrix = DMD_RGB_DP3264<RGB128x64plainS32, COLOR_4BITS>;

    static uint8_t *muxPins();
    static uint8_t *rgbPins();

    std::atomic<bool> ready_{false};

    using Matrix::enable_hw_mux;
    using Matrix::init;
    using Matrix::request_full_resync;
    using Matrix::shiftColorBrightnessDown;
    using Matrix::swapBuffers;
};
