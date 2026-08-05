// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

struct PanelGeometry {
    uint16_t width;
    uint16_t height;
};

struct PanelDiagnostics {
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

class PanelBackend {
public:
    virtual ~PanelBackend() = default;

    virtual PanelGeometry geometry() const = 0;
    virtual bool begin(uint8_t brightnessShift) = 0;
    virtual bool present(const uint16_t *rgb565, size_t stridePixels) = 0;
    virtual void requestFullResync() = 0;
    virtual uint8_t setBrightnessShift(uint8_t shift) = 0;
    virtual PanelDiagnostics readDiagnostics(bool resetMinimum) = 0;
};
