// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <Arduino.h>
#include <hardware/dma.h>
#include <hardware/pio.h>
#include <pico/platform.h>

#include "PanelBackend.h"

#if !defined(PICO_RP2350)
#error "DP3264SBackend requires an RP2350 target"
#endif

// Fixed Interstate 75 W / 128x64 DP3264S implementation.  This deliberately
// owns every PIO, DMA and framebuffer resource; it has no DMD inheritance.
class DP3264SBackend final : public PanelBackend {
public:
    static constexpr uint16_t Width = 128;
    static constexpr uint16_t Height = 64;
    static constexpr uint8_t Rows = 32;
    static constexpr uint8_t ColorPlanes = 4;
    static constexpr size_t NativeFrameBytes = 16384;

    PanelGeometry geometry() const override { return {Width, Height}; }
    bool begin(uint8_t brightnessShift) override;
    bool present(const uint16_t *rgb565, size_t stridePixels) override;
    void requestFullResync() override { needsFullResync_ = true; }
    uint8_t setBrightnessShift(uint8_t shift) override;
    PanelDiagnostics readDiagnostics(bool resetMinimum) override;

private:
    static constexpr uint8_t kClockPin = 11;
    static constexpr uint8_t kRed0Pin = 0;
    static constexpr uint8_t kLatchPin = 12;
    static constexpr uint8_t kRowPin = 13;  // DP3264S ROW/OE pulse train
    static constexpr uint8_t kMuxPinBase = 6;
    static constexpr uint8_t kMuxPinCount = 5;
    static constexpr uint8_t kDataPinCount = 6;
    static constexpr uint8_t kChunksPerRow = 16;
    static constexpr uint16_t kWordsPerChunk = Width + 1;

    bool configurePioDma();
    bool configureHardwareMux();
    void releasePioDma();
    void initializeChip();
    void __not_in_flash_func(loadConfigRegister)();
    void __not_in_flash_func(initMux)();
    void __not_in_flash_func(startDclk)();
    void __not_in_flash_func(stopGclk)();
    void __not_in_flash_func(sendClocks)(uint16_t clocks, uint8_t outState = 0);
    void __not_in_flash_func(sendLatches)(uint16_t latches);
    void __not_in_flash_func(sendOe)(uint16_t pulses);
    void __not_in_flash_func(sendVsync)();
    void __not_in_flash_func(sendVsyncHot)();
    void __not_in_flash_func(swapClockSource)(bool toData);
    void __not_in_flash_func(syncClockLow)();
    void __not_in_flash_func(dataTransfer)();
    void __not_in_flash_func(dataTransferHot)();
    void __not_in_flash_func(sendToAllRgb)(uint16_t data, uint16_t latches);
    uint32_t __not_in_flash_func(expandPlanes)(const volatile uint8_t *ptr) const;
    void __not_in_flash_func(refreshGreyscaleData)();
    void __not_in_flash_func(refreshGreyscaleDataFull)();
    void __not_in_flash_func(refreshGreyscaleDataHot)();
    void __not_in_flash_func(scanDmd)();
    static void __not_in_flash_func(scanIsr)();
    static void __not_in_flash_func(hwMuxWrapIsr)();

    static DP3264SBackend *instance_;

    bool ready_ = false;
    bool hotUpdateCapable_ = false;
    volatile bool needsFullResync_ = true;
    volatile bool oeScanFlag_ = false;
    volatile bool oeScanRes_ = false;
    bool clkLatOutPinIsLat_ = true;

    uint8_t dimmingFactor_ = 0;
    static constexpr uint8_t kGclkBits = 13;
    static constexpr uint8_t kMinimumGclk = 8;
    volatile uint8_t row_ = Rows - 1;
    volatile uint8_t w12Cycle_ = 0;
    uint32_t w12ControlParameter_ = 0;
    uint8_t configIndex_ = 13;
    uint16_t configRegisters_[13] = {
        0x1100, 0x021f, 0x033f, 0x043f, 0x0504, 0x0642, 0x0700,
        0x08BF, 0x0960, 0x0ABE, 0x0B90, 0x0CC8, 0x0D12,
    };

    // Native DMD wire layout, populated exclusively by DP3264SFrameEncoder.
    uint8_t nativeFrame_[NativeFrameBytes] = {};
    uint8_t dmaBytes_[Width * 2] = {};
    uint32_t dmaWords_[kWordsPerChunk * 2] = {};

    PIO pio_ = pio0;
    uint8_t dataSm_ = 0;
    uint8_t clockLatchSm_ = 0;
    uint8_t clockCountSm_ = 0;
    uint dataProgramOffset_ = 0;
    uint clockLatchProgramOffset_ = 0;
    uint clockCountProgramOffset_ = 0;
    pio_sm_config dataConfig_{};
    pio_sm_config clockLatchConfig_{};
    pio_sm_config clockCountConfig_{};
    int dmaChannel_ = -1;
    dma_channel_config dmaConfig_{};
    bool pioDmaConfigured_ = false;

    PIO hwMuxPio_ = nullptr;
    uint8_t hwMuxSm_ = 0;
    uint hwMuxProgramOffset_ = 0;
    pio_sm_config hwMuxConfig_{};
    bool hwMuxActive_ = false;

    volatile uint32_t scanIrqCount_ = 0;
    volatile uint32_t lastUploadIrqs_ = 0;
    volatile uint32_t minimumUploadIrqs_ = 0xffffffff;
    volatile uint32_t uploadCount_ = 0;
    volatile uint32_t lastUploadUs_ = 0;
    volatile uint32_t lastWaitUs_ = 0;
    volatile uint32_t wrapIrqCount_ = 0;
    volatile uint8_t lastVsyncCycle_ = 0;
    volatile uint8_t lastVsyncRow_ = 0;
    volatile uint32_t missedRowCorrections_ = 0;
};
