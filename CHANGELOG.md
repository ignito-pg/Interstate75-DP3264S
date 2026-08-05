# Changelog

## Unreleased

- Replaced the inherited DMD_STM32 class hierarchy with a standalone RP2350
  DP3264S backend and a small future-backend contract.
- Made `Interstate75DP3264S` a standard Adafruit `GFXcanvas16` with an RGB565
  drawing surface and standard cursor, font and `Print` APIs.
- Added a tested RGB565-to-DP3264S frame encoder and canonical PIO source.
- Removed STM32 code, generic panel templates, alternate LED-driver chips,
  software multiplexers and the DMD font/marquee subsystem.
- Changed `begin()` and `show()` to return success status. Existing calls may
  ignore the return value, but sketches should check `begin()`.
- Removed legacy DMD-only APIs such as `selectFont()`, `drawStringX()`, marquee
  operations and `setColorOrder()`. Use the corresponding Adafruit GFX APIs.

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
