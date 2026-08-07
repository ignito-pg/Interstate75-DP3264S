# Sketch migration

Use this checklist for sketches written against the DMD-style interface.

## Project setup

- Install Adafruit GFX Library 1.12.6.
- Keep `#include <Interstate75DP3264S.h>`.
- Remove direct `DMD_*`, `stm_*`, and `st_fonts/*` includes and types.
- Build for `rp2040:rp2040:pimoroni_plasma2350w`.

## Core and presentation

Create, initialise, draw, and call `show()` on core 1. Both `begin()` and
`show()` return `bool`. Check `begin()` before drawing.

The canvas is a single 128×64 RGB565 `GFXcanvas16`. Draw a complete frame,
then call `show()`. No refresh call is needed between content changes.

## API replacements

| Replace | With |
| --- | --- |
| `DMD_Standard_Font`, `DMD_Font` | The built-in GFX font, or an Adafruit `GFXfont` with `setFont()` |
| `selectFont()` | `setFont()`, `setTextSize()`, and `setTextWrap()` |
| `drawStringX(x, y, text, colour)` | `setCursor(x, y)`, `setTextColor()`, then `print(text)` |
| `charWidth()`, `stringWidth()`, `stringBounds()` | `getTextBounds()` |
| Marquee functions | Move the cursor, redraw the frame, and call `show()` |
| `clearScreen()` | `fillScreen(colour)` |
| `shiftScreen()` | Redraw content at its new coordinates |
| `swapBuffers()` | `show()` |
| `setBrightness()` | `setBrightnessShift(0..5)` |
| `Color333()`, `Color444()`, `ColorHSV()` | Convert in the sketch, then use `Color888()` or an RGB565 value |
| `setColorOrder()` and panel-template configuration | No replacement; mapping and geometry are fixed by the backend |

For Adafruit `GFXfont` assets, cursor Y is the text baseline. The built-in
font uses the cursor as its top-left position.

## Unchanged drawing calls

`Color888()` still returns RGB565, so existing colour values remain valid.
`drawPixel()`, `fillScreen()`, `fillRect()`, `drawRect()`, `drawLine()`,
`drawFastHLine()`, and `drawFastVLine()` retain their normal call forms.

`Width` and `Height` remain 128 and 64. Brightness shift 0 is brightest,
5 is dimmest, and the default remains 2.
