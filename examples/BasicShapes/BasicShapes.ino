// SPDX-License-Identifier: GPL-3.0-only
#include <Interstate75DP3264S.h>
#include <st_fonts/SystemFont5x7.h>

Interstate75DP3264S panel;
DMD_Standard_Font font(System5x7);

void setup()
{
}

void loop()
{
    delay(1000);
}

void setup1()
{
    panel.begin();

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
    panel.selectFont(&font, 1);
    panel.setTextColor(white, black);
    panel.drawStringX(29, 44, "I75 DP3264S", white);
    panel.drawFastHLine(0, 63, 128, white);

    panel.show();
}

void loop1()
{
    // No refresh loop is needed. PIO keeps the displayed frame stable.
    delay(1000);
}
