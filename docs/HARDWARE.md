# Hardware

## Verified configuration

| Item | Value |
|---|---|
| Controller | Pimoroni Interstate 75 W, RP2350 version |
| Panel | 128x64 HUB75 RGB |
| Scan | 1/32 |
| Driver protocol | DP3264S-compatible S-PWM |
| Colour depth | 4 bits per channel |
| Chaining | one panel across, one panel down |

The purchase reference is
[AliExpress item 1005006187391340](https://www.aliexpress.com/item/1005006187391340.html).
It is not a stable specification: marketplace listings may retain an item ID
while the panel PCB or driver chips change.

## Interstate 75 pin map

| Signal | GPIO |
|---|---:|
| R0, G0, B0 | 0, 1, 2 |
| R1, G1, B1 | 3, 4, 5 |
| A, B, C, D, E | 6, 7, 8, 9, 10 |
| CLK | 11 |
| LAT | 12 |
| OE / ROW | 13 |

The A-E pins must remain consecutive because the hardware mux writes all five
bits in one PIO instruction.

## Power

Panel power requirements depend on content and brightness. Use wiring and a
supply rated for the panel's peak current. Do not power a large bright matrix
through a host computer USB port without confirming the current budget.
