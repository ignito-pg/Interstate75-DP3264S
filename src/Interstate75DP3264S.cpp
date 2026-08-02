// SPDX-License-Identifier: GPL-3.0-only
#include "Interstate75DP3264S.h"

#include <hardware/irq.h>
#include <hardware/structs/bus_ctrl.h>

namespace {
constexpr uint8_t kLatchPin = 12;
constexpr uint8_t kOutputEnablePin = 13;
}  // namespace

uint8_t *Interstate75DP3264S::muxPins()
{
    static uint8_t pins[] = {6, 7, 8, 9, 10};
    return pins;
}

uint8_t *Interstate75DP3264S::rgbPins()
{
    // CLK, R0, G0, B0, R1, G1, B1
    static uint8_t pins[] = {11, 0, 1, 2, 3, 4, 5};
    return pins;
}

Interstate75DP3264S::Interstate75DP3264S()
    : Matrix(muxPins(), kOutputEnablePin, kLatchPin, rgbPins(), 1, 1, false)
{
}

void Interstate75DP3264S::begin(uint8_t brightnessShift)
{
    // The mux SM must be selected before the base driver allocates PIO state.
    enable_hw_mux(muxPins()[0], 5);
    init();

    bus_ctrl_hw->priority =
        BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS;
    irq_set_priority(PIO0_IRQ_0, 0);
    setBrightnessShift(brightnessShift);
    ready_.store(true, std::memory_order_release);
}

bool Interstate75DP3264S::isReady() const
{
    return ready_.load(std::memory_order_acquire);
}

void Interstate75DP3264S::show()
{
    swapBuffers(true);
}

void Interstate75DP3264S::requestFullResync()
{
    request_full_resync();
}

uint8_t Interstate75DP3264S::setBrightnessShift(uint8_t shift)
{
    return shiftColorBrightnessDown(shift);
}

Interstate75DP3264S::Diagnostics
Interstate75DP3264S::readDiagnostics(bool resetMinimum)
{
    Diagnostics result = {
        upload_count,
        last_upload_irqs,
        min_upload_irqs,
        last_upload_us,
        last_wait_us,
        wrap_irq_count,
        missed_row_corrections,
        last_vsync_cycle,
        last_vsync_row,
    };
    if (resetMinimum) min_upload_irqs = 0xffffffff;
    return result;
}
