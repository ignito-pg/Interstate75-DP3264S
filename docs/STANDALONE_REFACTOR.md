# Standalone Adafruit GFX refactor

## Status

The software migration and automated validation described here were completed
on the `refactor/standalone-gfx-backend` branch. The final hardware validation
gate remains mandatory before merging because continuous-clock behaviour,
panel page switching, and radio/XIP contention cannot be proven by a host or
compiler test.

## Objective

Replace the inherited DMD_STM32 class hierarchy with a focused RP2350 driver
for the Interstate 75 W and DP3264S-compatible 128x64 panels. The public
drawing API should follow Adafruit GFX, while a small backend contract leaves a
clear path for adding genuinely different panel protocols later.

This is an architectural refactor, not a timing redesign. The verified panel
waveforms and synchronization rules remain the source of truth.

## Scope

The completed library will contain:

- an Adafruit GFX-compatible RGB565 drawing surface;
- a small panel-backend contract used only at initialization and presentation
  boundaries;
- one concrete RP2350/DP3264S backend;
- one DP3264S frame encoder;
- only the PIO programs used by that backend;
- the existing recovery and diagnostic facilities;
- compile and on-hardware validation for every supported example.

The completed library will not contain:

- STM32 register, timer, DMA, or compatibility code;
- generic DMD panel templates or connection schemes;
- implementations for ICN2055, FM63xx, ICN1065, or other unverified chips;
- the DMD font, marquee, or text-rendering subsystem;
- a generic HUB75 timing engine inferred from a single working panel.

## Target architecture

```text
Application
    |
    v
Interstate75DP3264S / Adafruit GFX drawing surface
    |  RGB565 framebuffer
    v
PanelBackend presentation boundary
    |
    v
DP3264SBackend
    +-- RGB565-to-DP3264S frame encoder
    +-- PIO and DMA ownership
    +-- register initialization
    +-- continuous DCLK/ROW generation
    +-- W12 and hardware row-mux synchronization
    +-- frame-aligned VSYNC
    +-- diagnostics and full resynchronization
```

The backend boundary is deliberately narrow. Different geometry or colour
order within the same electrical protocol may be represented by a profile.
A panel with different clock, latch, row, or register semantics gets a new
backend rather than another branch in the DP3264S implementation.

Timing-critical code must not dispatch through virtual functions. A backend
interface may be used once by `begin()` or `show()`; PIO IRQ handlers and the
upload path remain concrete, statically resolved, and resident in SRAM.

## Public API and compatibility

`Interstate75DP3264S` remains the convenience type used by existing sketches.
It will expose:

- `begin()` with an observable success/failure result;
- `isReady()`;
- standard Adafruit GFX drawing and text operations;
- `show()`;
- `requestFullResync()`;
- brightness-shift control;
- the existing diagnostic snapshot.

Colours at the public boundary become standard RGB565. The backend quantizes
them to the panel's four bits per component. `Color888()` may remain as a
compatibility alias for Adafruit GFX `color565()`.

The DMD-specific `selectFont()` and `drawStringX()` APIs are transitional only.
Examples will move to `setFont()`, `setCursor()`, `setTextColor()`, and
`print()`. A small deprecated compatibility wrapper is acceptable only if it
does not retain the legacy font implementation.

## Backend extension contract

The initial contract should describe only proven needs:

```cpp
struct PanelGeometry {
    uint16_t width;
    uint16_t height;
};

class PanelBackend {
public:
    virtual ~PanelBackend() = default;
    virtual PanelGeometry geometry() const = 0;
    virtual bool begin(uint8_t brightnessShift) = 0;
    virtual bool present(const uint16_t *rgb565, size_t stridePixels) = 0;
    virtual void requestFullResync() = 0;
    virtual PanelDiagnostics diagnostics(bool resetMinimum) = 0;
};
```

The exact ownership mechanism may use a reference, composition, or static
adapter. It must not allocate a backend dynamically and must not introduce
virtual dispatch into an ISR.

Panel-count support, if added during or after this refactor, is limited to a
homogeneous chain of the same verified 128x64 DP3264S panel. All dimension,
buffer, DMA-length, timeout, and diagnostic calculations must use checked
`size_t` arithmetic. It is not a reason to restore generic panel templates.

## Timing invariants that must survive unchanged

1. DCLK frequency and continuity are identical before, during, and after a hot
   upload.
2. Clock ownership changes immediately after a falling DCLK edge, with the
   incoming state machine already prepared.
3. The hardware row mux observes the same OE/ROW edge as the panel and writes
   GPIO A-E without CPU-timed row selection.
4. One 12-DCLK W12 pulse occurs after exactly 64 groups by 32 scans, or 2048
   ROW pulses.
5. Normal uploads target the inactive panel SRAM page and send exactly one
   trailing VSYNC.
6. VSYNC is issued at the verified cycle-62 boundary.
7. Upload completion requires both an empty data TX FIFO and the data state
   machine parked at its initial blocking pull.
8. The initialization/recovery path may stop and reinitialize the trains;
   ordinary `show()` calls may not.
9. Timing-critical interrupt, handoff, conversion, and upload code remains in
   SRAM and does not depend on flash-resident virtual tables.
10. Core 1 continues to own initialization, drawing, upload, recovery, and
    diagnostic reads.

## Migration stages

### Stage 1: establish independent contracts and tests

- Add panel geometry and diagnostics types that do not inherit from DMD.
- Add a DP3264S frame-layout module with explicit, checked dimensions.
- Capture golden packed-frame results for black, white, primary colours,
  individual colour bits, corners, scan boundaries, and upper/lower halves.
- Keep the legacy output path active while the new encoder is compared against
  it.

Exit gate: the new encoder matches the working layout byte-for-byte for all
golden cases.

### Stage 2: extract the concrete DP3264S backend

- Move only the active DP3264S register and timing implementation.
- Give the backend direct ownership of its PIO state machines, DMA channel,
  staging buffers, IRQ state, recovery flag, and diagnostic counters.
- Replace inherited dimensions and magic sizes with named constants.
- Consolidate the required PIO programs into one canonical source and one
  checked-in generated header.
- Preserve the singleton hardware/ISR restriction explicitly.

Exit gate: the backend compiles without including a DMD header and produces
the same initialization, upload, W12, and VSYNC behaviour on hardware.

### Stage 3: introduce the Adafruit GFX frontend

- Store a standard RGB565 canvas.
- Present it through the new backend and encoder.
- Retain compatible `Color888()`, `show()`, recovery, brightness, readiness,
  and diagnostic methods.
- Convert examples to standard Adafruit GFX text APIs.

Exit gate: all examples compile and the visual/radio-load tests match the
current driver.

### Stage 4: remove the legacy tree

- Delete DMD_STM32 base classes, configuration, panel templates, multiplexers,
  alternate-chip implementations, legacy fonts, and STM headers.
- Remove every STM preprocessor branch and reference from active source.
- Update metadata, documentation, origin notices, and include lists.

Exit gate: `rg` finds no active STM/DMD implementation references outside
historical attribution and the preserved derivative patch in `extras/`.

### Stage 5: harden the extension seam

- Document how to add a profile for a compatible geometry/mapping variation.
- Document how to add a backend for a genuinely different protocol.
- Validate allocation failure, repeated initialization, unsupported target,
  PIO/DMA exhaustion, and invalid panel-count behaviour.
- Ensure public failure states are observable without serial logging from the
  timing core.

Exit gate: a backend can be added without modifying the drawing surface or the
DP3264S implementation.

## Automated validation

Each migration stage must keep these checks green:

- compile every example for the verified RP2350 ARM board definition with
  warnings enabled;
- compile `RadioLoadMonitor` with the combined WiFi, Classic Bluetooth, and BLE
  stack;
- verify timing-critical symbols link into `0x2000xxxx` SRAM;
- test framebuffer bounds, size arithmetic, RGB565 quantization, scan mapping,
  and packed-wire golden vectors on the host where practical;
- reject all build targets other than RP2350 ARM;
- inspect final firmware RAM and flash usage for regressions.

Hardware validation must confirm:

- `minimumRowIrqs` meets the size-aware expected upload count;
- `vsyncCycle == 62`;
- `rowCorrections == 0` during normal operation;
- mux-wrap frequency remains approximately 2033 Hz;
- no flicker, tearing, row rotation, colour patches, or brightness dips during
  concurrent WiFi, Bluetooth, and XIP activity;
- `requestFullResync()` still recovers a deliberately disturbed display.

## Removal policy

Legacy files are removed only after their replacement passes its stage exit
gate. Unrelated cleanup is avoided during the extraction so waveform changes
remain reviewable. The historical upstream patch in `extras/` may remain as
provenance, but it must not be included by the library build.

## Licensing

This refactor remains GPL-3.0-only because it preserves and reorganizes code
derived from DMD_STM32. Removing STM32 targets and old filenames does not
change that status. `LICENSE` and the relevant attribution in `NOTICE` remain;
metadata should describe the resulting library as a focused derivative rather
than implying that the retained timing implementation was independently
created.
