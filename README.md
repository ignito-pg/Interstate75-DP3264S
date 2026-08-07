# Interstate75 DP3264S

An Adafruit GFX driver for one 128×64, 1/32-scan, DP3264S-compatible
HUB75 RGB panel on Pimoroni Interstate 75 W (RP2350).

The library owns the panel PIO, DMA and interrupt resources, maintains the
displayed frame autonomously, and supports one panel instance.

## Requirements

- Pimoroni Interstate 75 W with RP2350
- One 128×64, 1/32-scan, DP3264S-compatible HUB75 panel
- Earle Philhower Arduino-Pico core 5.6.1
- Adafruit GFX Library 1.12.6

Build for the compatible board definition:

```text
rp2040:rp2040:pimoroni_plasma2350w
```

The panel uses the Interstate 75 HUB75 connector. See [Hardware](docs/HARDWARE.md)
for its pin map and power requirements.

## Install

Place this checkout in your Arduino `libraries` directory, then install the
graphics dependency:

```sh
arduino-cli lib install "Adafruit GFX Library@1.12.6"
arduino-cli compile \
  --fqbn rp2040:rp2040:pimoroni_plasma2350w \
  --library . examples/BasicShapes
```

## Use

Draw and call `show()` from core 1. The panel continues refreshing after
`show()` returns, so upload only when the canvas changes.

```cpp
#include <Interstate75DP3264S.h>

Interstate75DP3264S panel;

void setup() {}
void loop() { delay(1000); }

void setup1()
{
    if (!panel.begin()) return;

    panel.fillScreen(panel.Color888(0, 0, 0));
    panel.drawRect(0, 0, panel.Width, panel.Height,
                   panel.Color888(255, 255, 255));
    panel.show();
}

void loop1() { delay(1000); }
```

`Interstate75DP3264S` derives from `GFXcanvas16`, so use standard Adafruit GFX
drawing, text and RGB565 colour APIs. `Color888()` converts 8-bit RGB
components to RGB565.

Brightness shifts range from 0 (brightest) to 5 (dimmest), with a default of
2. Higher values are clamped to 5. See [Architecture](docs/ARCHITECTURE.md)
and [Panel backends](docs/BACKENDS.md) for implementation details.

For existing DMD-style sketches, follow the [migration guide](docs/MIGRATION.md).

## Examples

| Example | Purpose |
| --- | --- |
| [BasicShapes](examples/BasicShapes/BasicShapes.ino) | Basic drawing and text. |
| [RetroShowcase](examples/RetroShowcase/RetroShowcase.ino) | Animated graphics. |
| [RadioLoadMonitor](examples/RadioLoadMonitor/RadioLoadMonitor.ino) | Core-0 radio activity with core-1 rendering. |

`RadioLoadMonitor` needs the combined WiFi, Classic Bluetooth and BLE stack:

```sh
arduino-cli compile \
  --fqbn 'rp2040:rp2040:pimoroni_plasma2350w:ipbtstack=ipv4btcble' \
  --library . examples/RadioLoadMonitor
```

## License

Licensed under [GPL-3.0-only](LICENSE). See [NOTICE](NOTICE) for attribution.
