// SPDX-License-Identifier: GPL-3.0-only
#include <Interstate75DP3264S.h>

Interstate75DP3264S panel;

void setup()
{
}

void loop()
{
    delay(1000);
}

void setup1()
{
    if (!panel.begin()) while (true) delay(1000);

    const uint16_t black = panel.Color888(0, 0, 0);
    const uint16_t white = panel.Color888(255, 255, 255);
    const uint16_t red = panel.Color888(255, 0, 0);
    const uint16_t green = panel.Color888(0, 255, 0);
    const uint16_t blue = panel.Color888(0, 0, 255);

    panel.fillScreen(black);
    panel.fillRect(0, 0, 42, 32, red);
    panel.fillRect(43, 0, 42, 32, green);
    panel.fillRect(86, 0, 42, 32, blue);
    panel.drawRect(0, 32, 128, 32, white);
    panel.setTextWrap(false);
    panel.setTextColor(white, black);
    panel.setCursor(29, 44);
    panel.print("I75 DP3264S");
    panel.drawFastHLine(0, 63, 128, white);

    panel.show();
}

void loop1()
{
    // No refresh loop is needed. PIO keeps the displayed frame stable.
    delay(1000);
}
