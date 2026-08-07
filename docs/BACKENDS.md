# Panel backends

`Interstate75DP3264S` uses `DP3264SBackend` to present its fixed 128×64
RGB565 Adafruit GFX canvas.

## Adding a backend

Use `DP3264SBackend` only for panels with the same protocol, geometry, mapping,
and timing. Other panel protocols implement `PanelBackend`:

```cpp
PanelGeometry geometry() const;
bool begin(uint8_t brightnessShift);
bool present(const uint16_t *rgb565, size_t stridePixels);
void requestFullResync();
uint8_t setBrightnessShift(uint8_t shift);
PanelDiagnostics readDiagnostics(bool resetMinimum);
```

A backend owns its PIO, DMA, IRQs, buffers, timing, and resynchronisation.
Keep the Adafruit GFX frontend transport-independent and keep interrupt and
upload paths concrete and SRAM-resident.
