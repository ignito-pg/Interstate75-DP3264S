// SPDX-License-Identifier: GPL-3.0-only
#include "Interstate75DP3264S.h"

Interstate75DP3264S::Interstate75DP3264S()
    : GFXcanvas16(Width, Height)
{
}

bool Interstate75DP3264S::begin(uint8_t brightnessShift)
{
    if (ready_.load(std::memory_order_acquire)) return true;
    if (getBuffer() == nullptr || !backend_.begin(brightnessShift)) return false;
    ready_.store(true, std::memory_order_release);
    return true;
}

bool Interstate75DP3264S::isReady() const
{
    return ready_.load(std::memory_order_acquire);
}

bool Interstate75DP3264S::show()
{
    if (!isReady() || getBuffer() == nullptr) return false;
    return backend_.present(getBuffer(), Width);
}

void Interstate75DP3264S::requestFullResync()
{
    backend_.requestFullResync();
}

uint8_t Interstate75DP3264S::setBrightnessShift(uint8_t shift)
{
    return backend_.setBrightnessShift(shift);
}

Interstate75DP3264S::Diagnostics
Interstate75DP3264S::readDiagnostics(bool resetMinimum)
{
    return backend_.readDiagnostics(resetMinimum);
}
