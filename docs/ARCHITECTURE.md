# Architecture and timing invariants

## Core ownership

Core 1 owns initialization, framebuffer drawing, DMA, PIO reconfiguration and
uploads. Core 0 owns WiFi, HTTPS, filesystem work and logging. Cross-core data
must be immutable complete-frame commands passed through a lock-free SPSC
mailbox.

`readDiagnostics()` also belongs to core 1 because it snapshots counters that
the upload path and panel ISRs update. Applications that log from core 0 must
publish that snapshot through the same kind of SPSC mailbox; reading the panel
object directly from both cores is unsupported.

This split matters because both cores share the XIP flash interface. Every
function on the panel interrupt and upload chain that can execute during heavy
core-0 traffic is marked `__not_in_flash_func`.

## PIO and DMA resources

PIO0 contains the 12-word data program, 5-word clock/latch program and
12-word row-clock program: 29 of its 32 instruction words. Three PIO0 state
machines are active after initialization.

The row mux claims one state machine and seven instructions on PIO1, falling
back to PIO2 if needed. PIO0 IRQ0 and the mux PIO's IRQ0 are installed with
exclusive handlers. One DMA channel is claimed dynamically, and DMA receives
global bus-arbitration priority.

The singleton ISR trampoline means only one panel instance is supported.

## ROW and W12

The row mux state machine observes the same OE/ROW rising edge counted by the
panel IC and writes GPIO A-E directly. CPU IRQ latency therefore cannot make
the external mux disagree with the panel's internal counter.

The DP3264S configuration uses 64 groups and 32 scan lines. One 12-DCLK ROW
pulse is queued every 64 x 32 = 2048 ROW pulses. Do not increase the W12 rate:
an early W12 resets the group count and collapses greyscale output.

## Hot upload

Normal `show()` calls first encode the RGB565 GFX canvas into the DP3264S wire
layout without disturbing the running panel. The data path then uses 32-bit DMA
words with the state-machine control word inline, allowing one continuous DCLK
stream across all 512 chunks. Clock ownership changes in one `pio->ctrl` store
immediately after a falling edge, with the incoming state machine already
queued.

Upload completion is detected only when the data SM's TX FIFO is empty and its
program counter is parked on the initial blocking `pull`. IRQ 7 fires after
every data chunk and must not be used as an end-of-frame signal. Clearing a
stale chunk IRQ while waiting for the final one creates a sub-microsecond race
that can leave DCLK held low indefinitely.

DCLK feeds the panel's greyscale PLL. Its frequency and continuity must remain
the same before, during and after an upload.

## VSYNC

Register 0x0C is 0xC8: asynchronous mode with 64 fixed groups. A mid-frame page
swap can still tear, so the driver waits for W12 cycle 62 and sends exactly one
trailing VSYNC near the next frame boundary.

The wait is deliberately a level check. An edge-based wait was observed to
skip complete frames. Do not add an opening VSYNC: the panel's internal SRAM
is double-paged and a second swap exposes the stale page during upload.

## Full resync

Initialization and `requestFullResync()` use the legacy stop/reinitialize path.
It is useful for recovery but can produce a brief visible blank. It should not
be part of an ordinary content-update cadence.

## Diagnostics

A healthy hot upload reports:

- `minimumRowIrqs >= 512`;
- `vsyncCycle == 62`;
- `rowCorrections == 0`;
- approximately 2033 mux wraps per second.

Values of 513 or 514 for the latest row count can occur because the accounting
window includes the pre-handoff conversion interval. Values below 512 indicate
a missed accounting IRQ and require investigation even though the hardware mux
prevents visible row drift.
