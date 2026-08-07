# Hardware

This library targets one 128×64, 1/32-scan HUB75 RGB panel with a
DP3264S-compatible S-PWM driver chain, connected to a Pimoroni Interstate 75
W with an RP2350. It drives one panel only and uses RGB444 output precision.

## Connector signals

| Signal | GPIO |
|---|---:|
| R0, G0, B0 | 0, 1, 2 |
| R1, G1, B1 | 3, 4, 5 |
| A, B, C, D, E | 6, 7, 8, 9, 10 |
| CLK | 11 |
| LAT | 12 |
| OE / ROW | 13 |

GPIO 6–10 must remain consecutive: the PIO row mux updates all five address
bits in one instruction.

## Power

Select a supply and wiring for the panel's peak current at the chosen
brightness and content. Do not assume a host USB port can power the panel.

## Panel selection

Confirm the panel is 128×64, 1/32 scan, and DP3264S-compatible before use.
Marketplace listings are purchase references, not electrical specifications.
