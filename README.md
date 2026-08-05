# Interstate75 DP3264S

An Arduino driver for one specific hardware combination:

- Pimoroni **Interstate 75 W (RP2350)**
- one 128x64 HUB75 RGB matrix
- 1/32 scan
- DP3264S-compatible S-PWM driver chain
- four-bit colour depth

This is not a generic HUB75 library. It packages the PIO, DMA, row-mux and
frame-latch work needed to keep this panel stable while the other RP2350 core
is busy.

## Why this driver exists

The DP3264S is an S-PWM panel driver: the panel stores greyscale data itself
and needs an uninterrupted ROW/OE clock train. Generic examples that call
`swapBuffers()` at 50 Hz repeatedly stop and restart that train, which on an
RP2350 under WiFi and flash (XIP) contention showed up as flicker, row
rotation, colour patches, tearing and brightness dips.

This focused RP2350 backend instead provides:

- a PIO state machine that drives the five row-address pins from the panel's
  own ROW pulses, so the external mux cannot drift from the panel's counter;
- continuous ROW and DCLK trains during normal uploads;
- one W12 synchronisation pulse per 2048 ROW pulses;
- one trailing VSYNC aligned to the DP3264S frame boundary;
- RAM-resident interrupt and upload paths;
- DMA bus priority and highest-priority panel IRQs.

Design details and the invariants the driver relies on are in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). Wiring and panel notes are in
[docs/HARDWARE.md](docs/HARDWARE.md).

## Hardware status

The tested panel came from
[AliExpress item 1005006187391340](https://www.aliexpress.com/item/1005006187391340.html).
Marketplace sellers can change panel revisions without changing a listing, so
treat that URL as a purchase reference, not a hardware specification. Check the
panel dimensions, 1/32 scan arrangement and driver IC markings before using
this library with a later purchase.

The board is Pimoroni's
[Interstate 75 W (RP2350)](https://shop.pimoroni.com/products/interstate-75-w),
not the older Pico W Aboard model.

## Requirements

- Earle Philhower Arduino-Pico core 5.6.1 or later
- Adafruit GFX Library 1.12.6 or later
- Arduino CLI or Arduino IDE
- an RP2350 ARM build; RP2040 and RP2350 RISC-V are not supported

The verified target is named for the electrically compatible Pimoroni board
definition:

```text
rp2040:rp2040:pimoroni_plasma2350w
```

## Install

Clone into your Arduino `libraries` directory, or pass the checkout straight
to Arduino CLI:

```sh
arduino-cli lib install "Adafruit GFX Library@1.12.6"
arduino-cli compile \
  --fqbn rp2040:rp2040:pimoroni_plasma2350w \
  --library . examples/BasicShapes
```

## Minimal use

Initialise, draw and upload on core 1:

```cpp
#include <Interstate75DP3264S.h>

Interstate75DP3264S panel;

void setup() {}
void loop() { delay(1000); }

void setup1() {
    if (!panel.begin()) return;
    panel.fillScreen(panel.Color888(0, 0, 0));
    panel.drawRect(0, 0, 128, 64, panel.Color888(255, 255, 255));
    panel.show();
}

void loop1() {
    delay(1000);
}
```

`Interstate75DP3264S` is a standard Adafruit `GFXcanvas16`: colours and the
in-memory drawing surface are RGB565, and the normal cursor, font and `Print`
APIs are available. `show()` converts and uploads the completed framebuffer;
it is not a refresh tick, so call it only after the content changes. No refresh
loop is required, but core 1 interrupts must stay enabled so the mux-wrap ISR
can schedule W12 synchronisation.

For a networked application, keep WiFi, HTTPS, filesystem access and `Serial`
on core 0, and send complete frames to core 1 through a lock-free
single-producer/single-consumer mailbox.

## Examples

| Example | What it shows |
| --- | --- |
| [BasicShapes](examples/BasicShapes/BasicShapes.ino) | Smallest useful sketch: colour bars, a border and text. |
| [RetroShowcase](examples/RetroShowcase/RetroShowcase.ino) | Eight demoscene effects at 30 FPS with dissolve transitions. |
| [RadioLoadMonitor](examples/RadioLoadMonitor/RadioLoadMonitor.ino) | WiFi and BLE scanning on core 0 while core 1 renders. |

RetroShowcase cycles palette fire, plasma, digital rain, a warp starfield,
growing pipes, a self-playing snake, particle fireworks and a self-playing
asteroids field. The snake and asteroids scenes are ports of the Info-Orbs
widgets of the same name.

RadioLoadMonitor needs Arduino-Pico's combined WiFi, Classic Bluetooth and BLE
stack:

```sh
arduino-cli compile \
  --fqbn 'rp2040:rp2040:pimoroni_plasma2350w:ipbtstack=ipv4btcble' \
  --library . examples/RadioLoadMonitor
```

## Compatibility limits

- GPIO 0 through 13 are fixed by the Interstate 75 HUB75 connector.
- The driver uses 29 of PIO0's 32 instruction words and three state machines,
  plus one SM on PIO1 (or PIO2 as fallback), two exclusive PIO IRQ handlers,
  and one DMA channel.
- Only one `Interstate75DP3264S` instance is supported.
- Drawing and `show()` are core-1-only operations.
- Do not use mutexes, pico `queue_t`, `Serial`, flash writes or interrupt
  masking in the core 1 steady-state loop.
- Brightness shift 2 is the tested default. Shift 1 produced rolling and
  colour fringing on the verified panel.

## Origin and license

This library is a focused RP2350 derivative of
[DMD_STM32](https://github.com/board707/DMD_STM32), based on revision
[`2e0ec2a5`](https://github.com/board707/DMD_STM32/commit/2e0ec2a5d4a2f2c8899b21b561b9802ae6fae7f9)
from release 1.2.11. Its RP2040/SPWM driver and `dmd_spwm_panel` example were
the starting point, but the generic DMD/STM32 hierarchy and unverified panel
implementations are not part of this codebase.

The backend boundary is intentionally small so that a separately verified
panel protocol can be added later without changing the Adafruit GFX drawing
surface. See [the standalone refactor plan](docs/STANDALONE_REFACTOR.md) for
the extension and validation policy.

DMD_STM32 was created by Dmitry Dmitriev and contributors, building on the
Freetronics DMD library and the work credited in [NOTICE](NOTICE).

Licensed under **GPL-3.0-only**. Firmware distributed with this library must
comply with GPLv3, including its corresponding-source obligations. See
[LICENSE](LICENSE) and [NOTICE](NOTICE).
