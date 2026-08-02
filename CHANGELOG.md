# Changelog

## 0.1.0 - 2026-08-02

First release. A panel-specific fork of DMD_STM32 for a DP3264S 128x64 HUB75
panel on the Pimoroni Interstate 75 W (RP2350).

- Fixed Interstate 75 W facade with a core-affinity API.
- Continuous-DCLK 32-bit DMA uploads with falling-edge clock handoffs.
- Self-counting PIO row multiplexer with rising-edge row selection.
- Periodic W12 anchoring and a frame-boundary trailing VSYNC.
- Interrupt and upload chain resident in SRAM.
- Deterministic upload completion from the PIO FIFO and program counter.
- DP3264S shadow-vanishing level 16, the highest floor-safe value on the
  verified panel, suppressing dark-pixel sparkles on animated high-contrast
  content without lifting the black level.
- Optional `readDiagnostics()` counters for panel bring-up.
- Examples: BasicShapes, RetroShowcase and RadioLoadMonitor.
