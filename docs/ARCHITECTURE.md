# Architecture

`Interstate75DP3264S` is a 128×64 `Adafruit_GFX` RGB565 canvas with a fixed
DP3264S presentation backend. Draw with normal Adafruit GFX APIs, then call
`show()` to encode RGB444 panel data and upload it.

## Runtime model

- Initialise, draw, call `show()`, and change brightness on core 1.
- Keep core-0 work separate. Transfer completed frames to core 1 with an SPSC
  mailbox when both cores are used.
- `show()` is a content update, not a refresh loop. Panel timing continues in
  PIO and interrupts between uploads.
- Only one initialised panel instance is supported.

## Hardware resources

The backend uses three PIO0 state machines for data, clock/latch, and ROW/DCLK;
one state machine on PIO1 or PIO2 for the row mux; one DMA channel; and the
PIO0 plus row-mux PIO IRQ0 handlers. Timing-critical upload and interrupt code
resides in SRAM.

The row-mux PIO program follows each ROW/OE rising edge and writes GPIO 6–10.
It emits a wrap IRQ every 32 rows. The clock generator inserts W12 once every
64 wraps (2048 ROW pulses). Normal uploads preserve the clock train, wait for
W12 cycle 62, and issue one VSYNC.

## Extension boundary

`PanelBackend` separates the drawing canvas from presentation. A different
electrical protocol needs its own backend; keep its ISR and upload paths
concrete and SRAM-resident. Geometry or mapping changes also require matching
encoder and backend changes.
