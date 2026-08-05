// SPDX-License-Identifier: GPL-3.0-only
#include "DP3264SBackend.h"

#include <hardware/irq.h>
#include <hardware/structs/bus_ctrl.h>
#include <pico/stdlib.h>

#include "DP3264SFrameEncoder.h"
#include "dp3264s_i75.pio.h"

DP3264SBackend *DP3264SBackend::instance_ = nullptr;

namespace {
constexpr uint8_t kMaxClockMhz = 15;
constexpr uint32_t kCyclesPerMicrosecond = F_CPU / 1000000ul;
static_assert(dp3264s_frame_encoder::kWidth == DP3264SBackend::Width);
static_assert(dp3264s_frame_encoder::kHeight == DP3264SBackend::Height);
static_assert(dp3264s_frame_encoder::kOutputBytes == DP3264SBackend::NativeFrameBytes);

void __not_in_flash_func(reinitSm)(PIO pio, uint sm, uint offset,
                                   const pio_sm_config *config)
{
    pio_sm_init(pio, sm, offset, config);
    pio_sm_exec(pio, sm, offset);
    pio_sm_set_enabled(pio, sm, true);
}
}

bool DP3264SBackend::begin(uint8_t brightnessShift)
{
    if (ready_) return true;
    if (instance_ != nullptr) return false;  // the exclusive ISR backend is singleton
    instance_ = this;
    if (!configurePioDma() || !configureHardwareMux()) {
        releasePioDma();
        instance_ = nullptr;
        return false;
    }
    bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS;
    irq_set_priority(PIO0_IRQ_0, 0);
    setBrightnessShift(brightnessShift);
    initializeChip();
    hotUpdateCapable_ = true;
    needsFullResync_ = false;
    ready_ = true;
    return true;
}

bool DP3264SBackend::present(const uint16_t *rgb565, size_t stridePixels)
{
    if (!ready_ || rgb565 == nullptr || stridePixels < Width) return false;
    if (!dp3264s_frame_encoder::encode(rgb565, stridePixels, nativeFrame_, sizeof(nativeFrame_))) return false;
    refreshGreyscaleData();
    return true;
}

uint8_t DP3264SBackend::setBrightnessShift(uint8_t shift)
{
    dimmingFactor_ = shift > (kGclkBits - kMinimumGclk) ? (kGclkBits - kMinimumGclk) : shift;
    return dimmingFactor_;
}

PanelDiagnostics DP3264SBackend::readDiagnostics(bool resetMinimum)
{
    PanelDiagnostics result = {uploadCount_, lastUploadIrqs_, minimumUploadIrqs_, lastUploadUs_,
                               lastWaitUs_, wrapIrqCount_, missedRowCorrections_,
                               lastVsyncCycle_, lastVsyncRow_};
    if (resetMinimum) minimumUploadIrqs_ = 0xffffffff;
    return result;
}

bool DP3264SBackend::configurePioDma()
{
    int data = -1;
    int latch = -1;
    int count = -1;
    bool dataProgramAdded = false;
    bool latchProgramAdded = false;
    bool countProgramAdded = false;

    const auto cleanup = [&]() {
        if (count >= 0) {
            pio_sm_set_enabled(pio_, static_cast<uint>(count), false);
            if (countProgramAdded) {
                pio_remove_program(pio_, &clock_cnt2_program,
                                   clockCountProgramOffset_);
            }
            pio_sm_unclaim(pio_, static_cast<uint>(count));
        }
        if (latch >= 0) {
            pio_sm_set_enabled(pio_, static_cast<uint>(latch), false);
            if (latchProgramAdded) {
                pio_remove_program(pio_, &clock_latches_program,
                                   clockLatchProgramOffset_);
            }
            pio_sm_unclaim(pio_, static_cast<uint>(latch));
        }
        if (data >= 0) {
            pio_sm_set_enabled(pio_, static_cast<uint>(data), false);
            if (dataProgramAdded) {
                pio_remove_program(pio_, &dmd_out_spwm_program,
                                   dataProgramOffset_);
            }
            pio_sm_unclaim(pio_, static_cast<uint>(data));
        }
    };

    data = pio_claim_unused_sm(pio_, false);
    latch = pio_claim_unused_sm(pio_, false);
    count = pio_claim_unused_sm(pio_, false);
    if (data < 0 || latch < 0 || count < 0) {
        cleanup();
        return false;
    }
    dataSm_ = static_cast<uint8_t>(data);
    clockLatchSm_ = static_cast<uint8_t>(latch);
    clockCountSm_ = static_cast<uint8_t>(count);

    const int dataDivider = 1 + kCyclesPerMicrosecond / (kMaxClockMhz * 5);
    if (!pio_can_add_program(pio_, &dmd_out_spwm_program)) {
        cleanup();
        return false;
    }
    dataProgramOffset_ = pio_add_program(pio_, &dmd_out_spwm_program);
    dataProgramAdded = true;
    dataConfig_ = dmd_out_spwm_program_init(pio_, dataSm_, dataProgramOffset_, dataDivider,
                                             kRed0Pin, kDataPinCount, kLatchPin, kClockPin);
    const int latchDivider = 3 * dataDivider;
    if (!pio_can_add_program(pio_, &clock_latches_program)) {
        cleanup();
        return false;
    }
    clockLatchProgramOffset_ = pio_add_program(pio_, &clock_latches_program);
    latchProgramAdded = true;
    clockLatchConfig_ = clock_latches_prg_init(pio_, clockLatchSm_, clockLatchProgramOffset_,
                                                latchDivider, kLatchPin, kClockPin);
    if (!pio_can_add_program(pio_, &clock_cnt2_program)) {
        cleanup();
        return false;
    }
    clockCountProgramOffset_ = pio_add_program(pio_, &clock_cnt2_program);
    countProgramAdded = true;
    clockCountConfig_ = dmd_clk_cnt_program_init(pio_, clockCountSm_, clockCountProgramOffset_,
                                                   1, kClockPin, kRowPin);

    dmaChannel_ = dma_claim_unused_channel(false);
    if (dmaChannel_ < 0) {
        cleanup();
        return false;
    }
    dmaConfig_ = dma_channel_get_default_config(dmaChannel_);
    channel_config_set_transfer_data_size(&dmaConfig_, DMA_SIZE_8);
    channel_config_set_read_increment(&dmaConfig_, true);
    channel_config_set_dreq(&dmaConfig_, dataSm_ + DREQ_PIO0_TX0);
    channel_config_set_ring(&dmaConfig_, false, 4);
    dma_channel_configure(dmaChannel_, &dmaConfig_, &pio0_hw->txf[dataSm_], nullptr, Width, false);
    pio_set_irq0_source_enabled(pio_, pis_interrupt0, true);
    irq_set_exclusive_handler(PIO0_IRQ_0, scanIsr);
    irq_set_enabled(PIO0_IRQ_0, true);
    pioDmaConfigured_ = true;
    return true;
}

void DP3264SBackend::releasePioDma()
{
    if (!pioDmaConfigured_) return;
    irq_set_enabled(PIO0_IRQ_0, false);
    pio_set_irq0_source_enabled(pio_, pis_interrupt0, false);
    if (dmaChannel_ >= 0) {
        dma_channel_abort(dmaChannel_);
        dma_channel_unclaim(dmaChannel_);
        dmaChannel_ = -1;
    }
    pio_sm_set_enabled(pio_, clockCountSm_, false);
    pio_sm_set_enabled(pio_, clockLatchSm_, false);
    pio_sm_set_enabled(pio_, dataSm_, false);
    pio_remove_program(pio_, &clock_cnt2_program, clockCountProgramOffset_);
    pio_remove_program(pio_, &clock_latches_program, clockLatchProgramOffset_);
    pio_remove_program(pio_, &dmd_out_spwm_program, dataProgramOffset_);
    pio_sm_unclaim(pio_, clockCountSm_);
    pio_sm_unclaim(pio_, clockLatchSm_);
    pio_sm_unclaim(pio_, dataSm_);
    pioDmaConfigured_ = false;
}

bool DP3264SBackend::configureHardwareMux()
{
    const PIO candidates[] = {pio1, pio2};
    for (PIO candidate : candidates) {
        if (!pio_can_add_program(candidate, &dmd_hw_mux_program)) continue;
        const int sm = pio_claim_unused_sm(candidate, false);
        if (sm < 0) continue;
        hwMuxPio_ = candidate;
        hwMuxSm_ = static_cast<uint8_t>(sm);
        break;
    }
    if (hwMuxPio_ == nullptr) return false;
    hwMuxProgramOffset_ = pio_add_program(hwMuxPio_, &dmd_hw_mux_program);
    hwMuxConfig_ = pio_get_default_sm_config();
    sm_config_set_wrap(&hwMuxConfig_, hwMuxProgramOffset_ + dmd_hw_mux_wrap_target,
                       hwMuxProgramOffset_ + dmd_hw_mux_wrap);
    sm_config_set_clkdiv(&hwMuxConfig_, 1);
    sm_config_set_out_pins(&hwMuxConfig_, kMuxPinBase, kMuxPinCount);
    sm_config_set_in_pins(&hwMuxConfig_, kRowPin);
    for (uint8_t pin = 0; pin < kMuxPinCount; ++pin) pio_gpio_init(hwMuxPio_, kMuxPinBase + pin);
    pio_sm_set_consecutive_pindirs(hwMuxPio_, hwMuxSm_, kMuxPinBase, kMuxPinCount, true);
    pio_sm_init(hwMuxPio_, hwMuxSm_, hwMuxProgramOffset_, &hwMuxConfig_);
    pio_set_irq0_source_enabled(hwMuxPio_, pis_interrupt0, true);
    const uint irq = hwMuxPio_ == pio1 ? PIO1_IRQ_0 : PIO2_IRQ_0;
    irq_set_exclusive_handler(irq, hwMuxWrapIsr);
    irq_set_priority(irq, 0);
    irq_set_enabled(irq, true);
    hwMuxActive_ = true;
    return true;
}

void DP3264SBackend::initializeChip()
{
    memset(nativeFrame_, 0, sizeof(nativeFrame_));
    for (size_t i = 0; i < sizeof(configRegisters_) / sizeof(configRegisters_[0]); ++i) {
        refreshGreyscaleDataFull();
        delay(30);
    }
}

void DP3264SBackend::loadConfigRegister()
{
    if (++configIndex_ >= sizeof(configRegisters_) / sizeof(configRegisters_[0])) configIndex_ = 0;
    sendClocks(16);
    sendLatches(14);
    initMux();
    pio_sm_set_enabled(pio_, clockLatchSm_, false);
    startDclk();
    sendToAllRgb(configRegisters_[configIndex_], 5);
}

void DP3264SBackend::sendClocks(uint16_t clocks, uint8_t outState)
{
    if (!clocks) return;
    while (clocks--) {
        pio_sm_put_blocking(pio_, clockLatchSm_, outState);
        pio_sm_tx_fifo_stall_clear(pio_, clockLatchSm_);
    }
    while (!pio_sm_is_tx_fifo_stall(pio_, clockLatchSm_)) {}
    if (outState) pio_sm_exec(pio_, clockLatchSm_, 0xa003);
}

void DP3264SBackend::sendLatches(uint16_t latches)
{
    if (!clkLatOutPinIsLat_) {
        sm_config_any_pins(pio_, clockLatchSm_, &clockLatchConfig_, OUT_PINS, kLatchPin, 1);
        reinitSm(pio_, clockLatchSm_, clockLatchProgramOffset_, &clockLatchConfig_);
        clkLatOutPinIsLat_ = true;
    }
    sendClocks(latches, 1);
}

void DP3264SBackend::sendOe(uint16_t pulses)
{
    if (clkLatOutPinIsLat_) {
        sm_config_any_pins(pio_, clockLatchSm_, &clockLatchConfig_, OUT_PINS, kRowPin, 1);
        reinitSm(pio_, clockLatchSm_, clockLatchProgramOffset_, &clockLatchConfig_);
        clkLatOutPinIsLat_ = false;
    }
    sendClocks(pulses, 1);
}

void DP3264SBackend::sendVsync()
{
    if (!clkLatOutPinIsLat_) {
        sm_config_any_pins(pio_, clockLatchSm_, &clockLatchConfig_, OUT_PINS, kLatchPin, 1);
        reinitSm(pio_, clockLatchSm_, clockLatchProgramOffset_, &clockLatchConfig_);
        clkLatOutPinIsLat_ = true;
    }
    pio_sm_put_blocking(pio_, clockLatchSm_, 0);
    sendLatches(3);
}

void DP3264SBackend::initMux()
{
    pio_sm_set_enabled(hwMuxPio_, hwMuxSm_, false);
    pio_sm_init(hwMuxPio_, hwMuxSm_, hwMuxProgramOffset_, &hwMuxConfig_);
    pio_sm_exec(hwMuxPio_, hwMuxSm_, 0xe000);
    pio_sm_exec(hwMuxPio_, hwMuxSm_, 0xe03e);
    pio_sm_exec(hwMuxPio_, hwMuxSm_, pio_encode_jmp(hwMuxProgramOffset_ + 1));
    pio_sm_set_enabled(hwMuxPio_, hwMuxSm_, true);
    w12Cycle_ = 0;
    row_ = 1;
    sendOe(12);
    sendClocks(88);
}

void DP3264SBackend::startDclk()
{
    reinitSm(pio_, clockCountSm_, clockCountProgramOffset_, &clockCountConfig_);
    constexpr uint8_t d1 = 28, d2 = 4, d3 = 96;
    uint32_t steady = d3 - 1;
    steady = (steady << 9) | (1 << 8) | (d2 - 1);
    steady = (steady << 9) | (d1 - 1);
    pio_sm_put_blocking(pio_, clockCountSm_, steady);
    const uint8_t d3w12 = d1 + d2 + d3 - d1 - 12;
    uint32_t w12 = d3w12 - 1;
    w12 = (w12 << 9) | (1 << 8) | (12 - 1);
    w12ControlParameter_ = (w12 << 9) | (d1 - 1);
    w12Cycle_ = 0;
    oeScanFlag_ = true;
}

void DP3264SBackend::stopGclk()
{
    if (oeScanFlag_) {
        noInterrupts();
        oeScanFlag_ = false;
        oeScanRes_ = true;
        interrupts();
        while (oeScanRes_) {}
    }
    pio_sm_set_enabled(pio_, clockLatchSm_, false);
    pio_sm_exec(pio_, clockLatchSm_, clockLatchProgramOffset_);
    pio_sm_set_enabled(pio_, clockCountSm_, false);
    pio_sm_init(pio_, clockLatchSm_, clockLatchProgramOffset_, &clockLatchConfig_);
    pio_sm_set_enabled(pio_, clockLatchSm_, true);
    delayMicroseconds(10);
}

uint32_t DP3264SBackend::expandPlanes(const volatile uint8_t *ptr) const
{
    uint32_t result = 0;
    for (uint8_t plane = 0; plane < ColorPlanes; ++plane) {
        result = (result << 8) | *ptr;
        ptr += Width * Rows;
    }
    return result;
}

void DP3264SBackend::dataTransfer()
{
    const uint8_t sections = Width / 16;
    uint8_t selected = 0;
    uint8_t *forward = dmaBytes_;
    uint8_t *backward = dmaBytes_ + Width;
    bool first = true;
    const uint32_t control = ((Width - 2) << 16) | (Width - 1);
    const uint8_t gclkMsb = kGclkBits - dimmingFactor_;
    for (uint8_t y = 0; y < Rows; ++y) {
        const volatile uint8_t *row = nativeFrame_ + y * Width;
        for (uint8_t x = 0; x < kChunksPerRow; ++x) {
            const volatile uint8_t *source = row + x;
            uint16_t index = 0;
            for (uint8_t section = 0; section < sections; ++section) {
                const uint32_t gray = expandPlanes(source);
                memset(backward + index, 0, 16 - gclkMsb);
                memcpy(backward + index + 16 - gclkMsb, &gray, sizeof(gray));
                memset(backward + index + 20 - gclkMsb, 0, gclkMsb - 4);
                source += 16;
                index += 16;
            }
            selected = 1 - selected;
            forward = dmaBytes_ + selected * Width;
            backward = dmaBytes_ + (1 - selected) * Width;
            if (first) {
                first = false;
                channel_config_set_ring(&dmaConfig_, false, 0);
                dma_channel_set_config(dmaChannel_, &dmaConfig_, false);
                pio_sm_set_enabled(pio_, clockCountSm_, true);
            } else {
                dma_channel_wait_for_finish_blocking(dmaChannel_);
                while (!pio_interrupt_get(pio_, 7)) {}
                pio_interrupt_clear(pio_, 7);
            }
            pio_sm_set_enabled(pio_, dataSm_, false);
            reinitSm(pio_, dataSm_, dataProgramOffset_, &dataConfig_);
            pio_sm_put_blocking(pio_, dataSm_, control);
            dma_channel_set_read_addr(dmaChannel_, forward, true);
        }
    }
    dma_channel_wait_for_finish_blocking(dmaChannel_);
}

void DP3264SBackend::sendToAllRgb(uint16_t data, uint16_t latches)
{
    alignas(16) uint8_t registerBits[16];
    for (uint8_t i = 0; i < 16; ++i) { registerBits[i] = (data & 0x8000) ? 0xff : 0; data <<= 1; }
    reinitSm(pio_, dataSm_, dataProgramOffset_, &dataConfig_);
    pio_sm_put_blocking(pio_, dataSm_, ((Width - (latches + 1)) << 16) | (Width - 1));
    dma_channel_set_read_addr(dmaChannel_, registerBits, true);
    dma_channel_wait_for_finish_blocking(dmaChannel_);
    while (!pio_interrupt_get(pio_, 7)) {}
    pio_interrupt_clear(pio_, 7);
}

void DP3264SBackend::swapClockSource(bool toData)
{
    const uint32_t dataBit = 1u << dataSm_;
    const uint32_t latchBit = 1u << clockLatchSm_;
    uint32_t control = pio_->ctrl;
    if (toData) control = (control | dataBit) & ~latchBit;
    else control = (control | latchBit) & ~dataBit;
    pio_->ctrl = control;
}

void DP3264SBackend::syncClockLow()
{
    for (uint32_t i = 0; i < 256 && !gpio_get(kClockPin); ++i) {}
    for (uint32_t i = 0; i < 256 && gpio_get(kClockPin); ++i) {}
}

void DP3264SBackend::dataTransferHot()
{
    const uint8_t sections = Width / 16;
    uint8_t selected = 0;
    uint32_t *forward = dmaWords_;
    uint32_t *backward = dmaWords_ + kWordsPerChunk;
    bool first = true;
    const uint32_t control = ((Width - 2) << 16) | (Width - 1);
    const uint8_t gclkMsb = kGclkBits - dimmingFactor_;
    for (uint8_t y = 0; y < Rows; ++y) {
        const volatile uint8_t *row = nativeFrame_ + y * Width;
        for (uint8_t x = 0; x < kChunksPerRow; ++x) {
            const volatile uint8_t *source = row + x;
            backward[0] = control;
            uint32_t *word = backward + 1;
            for (uint8_t section = 0; section < sections; ++section) {
                const uint32_t gray = expandPlanes(source);
                uint8_t k = 0;
                for (; k < 16 - gclkMsb; ++k) word[k] = 0;
                word[k++] = gray & 0xff; word[k++] = (gray >> 8) & 0xff;
                word[k++] = (gray >> 16) & 0xff; word[k++] = (gray >> 24) & 0xff;
                for (; k < 16; ++k) word[k] = 0;
                word += 16;
                source += 16;
            }
            selected = 1 - selected;
            forward = dmaWords_ + selected * kWordsPerChunk;
            backward = dmaWords_ + (1 - selected) * kWordsPerChunk;
            if (first) {
                first = false;
                channel_config_set_ring(&dmaConfig_, false, 0);
                channel_config_set_transfer_data_size(&dmaConfig_, DMA_SIZE_32);
                dma_channel_set_config(dmaChannel_, &dmaConfig_, false);
                dma_channel_set_trans_count(dmaChannel_, kWordsPerChunk, false);
                pio_sm_set_enabled(pio_, clockCountSm_, true);
                pio_sm_init(pio_, dataSm_, dataProgramOffset_, &dataConfig_);
                dma_channel_set_read_addr(dmaChannel_, forward, true);
                syncClockLow();
                swapClockSource(true);
                continue;
            }
            dma_channel_wait_for_finish_blocking(dmaChannel_);
            dma_channel_set_read_addr(dmaChannel_, forward, true);
        }
    }
    dma_channel_wait_for_finish_blocking(dmaChannel_);
    while (!pio_sm_is_tx_fifo_empty(pio_, dataSm_) || pio_sm_get_pc(pio_, dataSm_) != dataProgramOffset_) {}
    pio_interrupt_clear(pio_, 7);
    channel_config_set_transfer_data_size(&dmaConfig_, DMA_SIZE_8);
    dma_channel_set_config(dmaChannel_, &dmaConfig_, false);
    dma_channel_set_trans_count(dmaChannel_, Width, false);
}

void DP3264SBackend::sendVsyncHot()
{
    alignas(16) static uint8_t zeros[16] = {};
    channel_config_set_ring(&dmaConfig_, false, 4);
    dma_channel_set_config(dmaChannel_, &dmaConfig_, false);
    pio_sm_init(pio_, dataSm_, dataProgramOffset_, &dataConfig_);
    pio_sm_put(pio_, dataSm_, ((Width - 4) << 16) | (Width - 1));
    dma_channel_set_read_addr(dmaChannel_, zeros, true);
    syncClockLow();
    swapClockSource(true);
    dma_channel_wait_for_finish_blocking(dmaChannel_);
    pio_sm_init(pio_, clockLatchSm_, clockLatchProgramOffset_ + clock_latches_wrap + 1, &clockLatchConfig_);
    while (!pio_interrupt_get(pio_, 7)) {}
    pio_interrupt_clear(pio_, 7);
    swapClockSource(false);
}

void DP3264SBackend::refreshGreyscaleData()
{
    if (!hotUpdateCapable_ || needsFullResync_) {
        refreshGreyscaleDataFull();
        if (hotUpdateCapable_) needsFullResync_ = false;
        return;
    }
    refreshGreyscaleDataHot();
}

void DP3264SBackend::refreshGreyscaleDataFull()
{
    stopGclk();
    channel_config_set_ring(&dmaConfig_, false, 4);
    dma_channel_set_config(dmaChannel_, &dmaConfig_, false);
    loadConfigRegister();
    dataTransfer();
    while (!pio_interrupt_get(pio_, 7)) {}
    pio_interrupt_clear(pio_, 7);
    pio_sm_set_enabled(pio_, dataSm_, false);
    sendVsync();
    pio_sm_init(pio_, clockLatchSm_, clockLatchProgramOffset_ + clock_latches_wrap + 1, &clockLatchConfig_);
    pio_sm_set_enabled(pio_, clockLatchSm_, true);
}

void DP3264SBackend::refreshGreyscaleDataHot()
{
    const uint32_t start = micros();
    const uint32_t before = scanIrqCount_;
    dataTransferHot();
    lastUploadIrqs_ = scanIrqCount_ - before;
    if (lastUploadIrqs_ < minimumUploadIrqs_) minimumUploadIrqs_ = lastUploadIrqs_;
    ++uploadCount_;
    if (lastUploadIrqs_ < 512) {
        const uint8_t missed = static_cast<uint8_t>(512 - lastUploadIrqs_);
        const uint32_t saved = save_and_disable_interrupts();
        row_ = static_cast<uint8_t>((row_ + missed) % Rows);
        restore_interrupts(saved);
        missedRowCorrections_ += missed;
    }
    pio_sm_init(pio_, clockLatchSm_, clockLatchProgramOffset_ + clock_latches_wrap + 1, &clockLatchConfig_);
    swapClockSource(false);
    const uint32_t waitStart = micros();
    while (w12Cycle_ != 62) {}
    lastWaitUs_ = micros() - waitStart;
    lastVsyncCycle_ = w12Cycle_;
    lastVsyncRow_ = row_;
    sendVsyncHot();
    lastUploadUs_ = micros() - start;
}

void DP3264SBackend::scanIsr()
{
    instance_->scanDmd();
}

void DP3264SBackend::scanDmd()
{
    pio_interrupt_clear(pio_, 0);
    ++scanIrqCount_;
    if (row_ == 0 && !oeScanFlag_) {
        pio_sm_set_enabled(pio_, clockCountSm_, false);
        pio_sm_set_enabled(pio_, clockLatchSm_, false);
        oeScanRes_ = false;
        return;
    }
    ++row_;
    if (row_ >= Rows) row_ = 0;
}

void DP3264SBackend::hwMuxWrapIsr()
{
    DP3264SBackend *self = instance_;
    pio_interrupt_clear(self->hwMuxPio_, 0);
    ++self->wrapIrqCount_;
    if (!self->oeScanFlag_) return;
    if (++self->w12Cycle_ >= 64) {
        self->w12Cycle_ = 0;
        pio_sm_put(self->pio_, self->clockCountSm_, self->w12ControlParameter_);
    }
}
