// SPDX-License-Identifier: GPL-3.0-only
//
// RetroShowcase - eight demoscene effects with dissolve transitions.
//
// Core 1 owns the panel and renders at 30 FPS; core 0 is left free for
// application code. Scene state is deliberately static: core 1 allocates
// nothing after setup1(), and the render path uses no flash writes, mutexes
// or Serial.

#include <Interstate75DP3264S.h>
#include <fonts/SystemFont5x7.h>

#include <math.h>

Interstate75DP3264S panel;

namespace {

// --------------------------------------------------------------- framework

constexpr int16_t ScreenW = Interstate75DP3264S::Width;
constexpr int16_t ScreenH = Interstate75DP3264S::Height;

constexpr uint32_t FrameMs = 33;        // 30 FPS
constexpr uint32_t SceneMs = 14000;
constexpr uint32_t DissolveMs = 340;    // per half of a scene change
constexpr uint32_t TitleMs = 2600;      // title visible from scene start
constexpr uint32_t TitleFadeMs = 700;

enum class Scene : uint8_t {
    Fire,
    Plasma,
    Rain,
    Warp,
    Pipes,
    Snake,
    Fireworks,
    Asteroids,
    Count,
};

const char *const SceneTitles[] = {
    "FIRE",  "PLASMA",    "RAIN",      "WARP",  "PIPES",
    "SNAKE", "FIREWORKS", "ASTEROIDS",
};

Scene scene = Scene::Fire;
uint32_t sceneStartedMs = 0;
uint32_t nextFrameMs = 0;

// Fast, allocation-free PRNG. Arduino random() is far too slow for the
// per-pixel noise the fire and rain scenes need.
uint32_t rngState = 0x9e3779b9u;

inline uint32_t nextRandom()
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}

inline uint32_t randomBelow(uint32_t bound)
{
    return static_cast<uint32_t>(
        (static_cast<uint64_t>(nextRandom()) * bound) >> 32);
}

inline int32_t randomRange(int32_t low, int32_t high)
{
    return low + static_cast<int32_t>(
                     randomBelow(static_cast<uint32_t>(high - low)));
}

int8_t sineTable[256];

inline int16_t sin8(uint8_t angle)
{
    return sineTable[angle];  // -127..127
}

inline uint8_t sin8u(uint8_t angle)
{
    return static_cast<uint8_t>(sineTable[angle] + 128);
}

inline uint8_t clampByte(int value)
{
    if (value < 0) return 0;
    if (value > 255) return 255;
    return static_cast<uint8_t>(value);
}

inline uint16_t dimColor(uint8_t r, uint8_t g, uint8_t b, uint8_t level)
{
    return panel.Color888(static_cast<uint8_t>((r * level) / 255),
                          static_cast<uint8_t>((g * level) / 255),
                          static_cast<uint8_t>((b * level) / 255));
}

struct GradientStop {
    uint8_t position;
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

// Expands a small stop list into a palette. The panel is 4 bits per channel,
// so palettes are built once in setup1() and indexed in the render path.
void buildGradient(uint16_t *palette, uint16_t entries,
                   const GradientStop *stops, uint8_t stopCount)
{
    for (uint16_t i = 0; i < entries; ++i) {
        const int position = (i * 255) / (entries - 1);
        uint8_t segment = 0;
        while (segment + 2u < stopCount && stops[segment + 1].position < position) {
            ++segment;
        }
        const GradientStop &from = stops[segment];
        const GradientStop &to = stops[segment + 1];
        const int span = to.position > from.position
                             ? to.position - from.position
                             : 1;
        int offset = position - from.position;
        if (offset < 0) offset = 0;
        if (offset > span) offset = span;
        palette[i] = panel.Color888(
            clampByte(from.r + ((to.r - from.r) * offset) / span),
            clampByte(from.g + ((to.g - from.g) * offset) / span),
            clampByte(from.b + ((to.b - from.b) * offset) / span));
    }
}

// ------------------------------------------------------------ outlined text
//
// The library font renderer paints an opaque background box behind every
// glyph, which would erase the animation underneath. Glyphs are instead
// rasterised into a 1bpp mask, dilated by one pixel to produce an outline,
// and only then pushed to the panel. That keeps text readable over any scene
// while touching roughly two thousand pixels instead of nine passes.

constexpr uint8_t GlyphW = 5;
constexpr uint8_t GlyphH = 7;
constexpr uint8_t GlyphAdvance = GlyphW + 1;
constexpr uint8_t GlyphFirst = 0x20;
constexpr uint8_t GlyphCount = 0x60;
constexpr uint8_t GlyphDataOffset = 6;  // header bytes, fixed-width font

constexpr int16_t MaskStride = ScreenW / 8;
uint8_t textMask[MaskStride * ScreenH];
uint8_t maskHalo[MaskStride * ScreenH];

inline uint8_t glyphColumn(char c, uint8_t column)
{
    const uint8_t index = static_cast<uint8_t>(c) - GlyphFirst;
    if (index >= GlyphCount) return 0;
    return System5x7[GlyphDataOffset + index * GlyphW + column];
}

inline void maskSet(int x, int y)
{
    if (x < 0 || x >= ScreenW || y < 0 || y >= ScreenH) return;
    textMask[y * MaskStride + (x >> 3)] |= static_cast<uint8_t>(1u << (x & 7));
}

void maskClear(int top, int bottom)
{
    if (top < 0) top = 0;
    if (bottom > ScreenH - 1) bottom = ScreenH - 1;
    if (top > bottom) return;
    memset(&textMask[top * MaskStride], 0,
           static_cast<size_t>(bottom - top + 1) * MaskStride);
}

void maskGlyph(int x, int y, char c)
{
    for (uint8_t column = 0; column < GlyphW; ++column) {
        const uint8_t bits = glyphColumn(c, column);
        if (bits == 0) continue;
        for (uint8_t row = 0; row < GlyphH; ++row) {
            if (bits & (1u << row)) maskSet(x + column, y + row);
        }
    }
}

void maskText(int x, int y, const char *text)
{
    for (const char *c = text; *c != '\0'; ++c) {
        if (x > ScreenW) break;
        if (x > -GlyphW) maskGlyph(x, y, *c);
        x += GlyphAdvance;
    }
}

void maskRender(int top, int bottom, uint16_t color, uint16_t outline)
{
    if (top < 0) top = 0;
    if (bottom > ScreenH - 1) bottom = ScreenH - 1;
    if (top > bottom) return;

    // Horizontal dilation, one byte at a time, carrying bits across bytes.
    for (int y = top; y <= bottom; ++y) {
        const uint8_t *row = &textMask[y * MaskStride];
        uint8_t *halo = &maskHalo[y * MaskStride];
        for (int b = 0; b < MaskStride; ++b) {
            const uint8_t left = b > 0 ? row[b - 1] : 0;
            const uint8_t right = b + 1 < MaskStride ? row[b + 1] : 0;
            halo[b] = static_cast<uint8_t>(row[b] | (row[b] << 1) |
                                           (row[b] >> 1) | (left >> 7) |
                                           (right << 7));
        }
    }

    // Vertical dilation, then emit outline and fill in a single sweep.
    for (int y = top; y <= bottom; ++y) {
        for (int b = 0; b < MaskStride; ++b) {
            uint8_t halo = maskHalo[y * MaskStride + b];
            if (y > top) halo |= maskHalo[(y - 1) * MaskStride + b];
            if (y < bottom) halo |= maskHalo[(y + 1) * MaskStride + b];
            if (halo == 0) continue;
            const uint8_t fill = textMask[y * MaskStride + b];
            const uint8_t edge = static_cast<uint8_t>(halo & ~fill);
            for (int bit = 0; bit < 8; ++bit) {
                const uint8_t probe = static_cast<uint8_t>(1u << bit);
                if (fill & probe) {
                    panel.drawPixel(b * 8 + bit, y, color);
                } else if (edge & probe) {
                    panel.drawPixel(b * 8 + bit, y, outline);
                }
            }
        }
    }
}

// ------------------------------------------------------------------- fire

constexpr int FireW = ScreenW;
constexpr int FireH = ScreenH;
constexpr uint8_t FirePaletteSize = 32;

uint8_t heat[FireW * FireH];
uint8_t emberLine[FireW];
uint16_t firePalette[FirePaletteSize];

void resetFire()
{
    memset(heat, 0, sizeof(heat));
    for (int x = 0; x < FireW; ++x) {
        emberLine[x] = static_cast<uint8_t>(randomRange(150, 256));
    }
}

void updateFire()
{
    // The ember line has to drift slowly: a hot column must survive long
    // enough for a tongue to climb the whole panel, or the flame averages out
    // into a flat band. Smoothing keeps neighbouring columns part of the same
    // tongue rather than flickering independently.
    for (int x = 0; x < FireW; ++x) {
        const int drift = static_cast<int>(randomBelow(13)) - 6;
        int value = emberLine[x] + drift;
        if (value < 110) value = 110;
        if (value > 255) value = 255;
        emberLine[x] = static_cast<uint8_t>(value);
    }
    if (randomBelow(3) == 0) emberLine[randomBelow(FireW)] = 255;

    uint8_t previous = emberLine[FireW - 1];
    for (int x = 0; x < FireW; ++x) {
        const int next = emberLine[x < FireW - 1 ? x + 1 : 0];
        const int smoothed = (previous + emberLine[x] * 6 + next) >> 3;
        previous = emberLine[x];
        emberLine[x] = static_cast<uint8_t>(smoothed);
        heat[(FireH - 1) * FireW + x] = emberLine[x];
    }

    for (int y = 0; y < FireH - 1; ++y) {
        const uint8_t *below = &heat[(y + 1) * FireW];
        const uint8_t *lower = &heat[min(y + 2, FireH - 1) * FireW];
        uint8_t *row = &heat[y * FireW];
        for (int x = 0; x < FireW; ++x) {
            // Doom's trick: jitter which column each pixel samples from. A
            // coherent sideways wind makes the whole sheet slide like water;
            // per-pixel jitter reads as flicker, which is what fire does.
            int source = x + static_cast<int>(randomBelow(3)) - 1;
            if (source < 0) source += FireW;
            if (source >= FireW) source -= FireW;
            int left = source - 1;
            if (left < 0) left = FireW - 1;
            int right = source + 1;
            if (right >= FireW) right = 0;

            int value = (below[left] + below[source] + below[right] +
                         lower[source]) >>
                        2;
            // Cooling sets the flame height: the seed intensity divided by the
            // average loss per row is how far the fire climbs. The extra term
            // grows towards the top of the panel so the tips break up into
            // tongues instead of ending in a flat line.
            value -= static_cast<int>(randomBelow(6)) + (FireH - y) / 17;
            row[x] = static_cast<uint8_t>(value > 0 ? value : 0);
        }
    }
}

void drawFire()
{
    const uint8_t *cell = heat;
    for (int y = 0; y < FireH; ++y) {
        for (int x = 0; x < FireW; ++x) {
            panel.drawPixel(x, y, firePalette[*cell++ >> 3]);
        }
    }
}

// ------------------------------------------------------------------ plasma

constexpr uint8_t PlasmaPaletteSize = 64;

uint16_t plasmaPalette[PlasmaPaletteSize];
uint8_t plasmaColumn[ScreenW];
uint8_t plasmaRow[ScreenH];
uint8_t plasmaDiagonal[ScreenW + ScreenH];
uint8_t plasmaAntiDiagonal[ScreenW + ScreenH];
uint8_t plasmaTime = 0;
uint8_t plasmaCycle = 0;

void resetPlasma()
{
    plasmaTime = static_cast<uint8_t>(randomBelow(256));
    plasmaCycle = 0;
}

void drawPlasma()
{
    plasmaTime += 2;
    plasmaCycle += 1;

    // Separable terms are evaluated once per row/column/diagonal, so the
    // per-pixel cost is four table reads and a shift.
    for (int x = 0; x < ScreenW; ++x) {
        plasmaColumn[x] = sin8u(static_cast<uint8_t>(x * 3 + plasmaTime * 2));
    }
    for (int y = 0; y < ScreenH; ++y) {
        plasmaRow[y] = sin8u(static_cast<uint8_t>(y * 5 - plasmaTime * 3));
    }
    for (int d = 0; d < ScreenW + ScreenH; ++d) {
        plasmaDiagonal[d] = sin8u(static_cast<uint8_t>(d * 2 + plasmaTime));
        plasmaAntiDiagonal[d] =
            sin8u(static_cast<uint8_t>(d * 3 - plasmaTime * 2));
    }

    for (int y = 0; y < ScreenH; ++y) {
        const uint8_t rowTerm = plasmaRow[y];
        for (int x = 0; x < ScreenW; ++x) {
            const int value = (plasmaColumn[x] + rowTerm + plasmaDiagonal[x + y] +
                               plasmaAntiDiagonal[x - y + ScreenH]) >>
                              4;  // four terms of 0..255 folded into 0..63
            panel.drawPixel(
                x, y,
                plasmaPalette[(value + plasmaCycle) & (PlasmaPaletteSize - 1)]);
        }
    }
}

// -------------------------------------------------------------------- rain

constexpr uint8_t RainColumns = 32;
constexpr uint8_t RainColumnPitch = 4;
constexpr uint8_t RainRowPitch = 6;
constexpr uint8_t RainRows = ScreenH / RainRowPitch + 2;

struct RainColumn {
    int8_t head;
    uint8_t tail;
    uint8_t stepFrames;
    uint8_t counter;
};

RainColumn rainColumns[RainColumns];
uint8_t rainGlyphIndex[RainColumns * RainRows];

// Pseudo-katakana strokes, three pixels wide and five tall, packed MSB first.
const uint16_t RainGlyphs[16] = {
    0b111101101101111, 0b010110010010111, 0b111001111100111,
    0b111001111001111, 0b101101111001001, 0b111100111001111,
    0b111100111101111, 0b111001001001001, 0b111101111101111,
    0b111101111001111, 0b010101111101101, 0b110101110101110,
    0b111100100100111, 0b110101101101110, 0b111100110100111,
    0b101010111010101,
};

void resetRainColumn(uint8_t column, bool initial)
{
    RainColumn &drop = rainColumns[column];
    drop.tail = static_cast<uint8_t>(randomRange(4, 11));
    drop.stepFrames = static_cast<uint8_t>(randomRange(1, 5));
    drop.counter = 0;
    drop.head = static_cast<int8_t>(
        initial ? randomRange(-RainRows, RainRows) : -randomRange(1, 12));
}

void resetRain()
{
    for (uint8_t column = 0; column < RainColumns; ++column) {
        resetRainColumn(column, true);
    }
    for (uint16_t i = 0; i < sizeof(rainGlyphIndex); ++i) {
        rainGlyphIndex[i] = static_cast<uint8_t>(randomBelow(16));
    }
}

void drawRainGlyph(int x, int y, uint16_t glyph, uint16_t color)
{
    for (int row = 0; row < 5; ++row) {
        if (y + row < 0 || y + row >= ScreenH) continue;
        for (int column = 0; column < 3; ++column) {
            const uint16_t mask = 1u << (14 - (row * 3 + column));
            if (glyph & mask) panel.drawPixel(x + column, y + row, color);
        }
    }
}

void drawRain()
{
    panel.fillScreen(panel.Color888(0, 0, 0));

    // Individual glyphs flicker independently of the drops falling past them.
    for (int i = 0; i < 24; ++i) {
        rainGlyphIndex[randomBelow(sizeof(rainGlyphIndex))] =
            static_cast<uint8_t>(randomBelow(16));
    }

    for (uint8_t column = 0; column < RainColumns; ++column) {
        RainColumn &drop = rainColumns[column];
        if (++drop.counter >= drop.stepFrames) {
            drop.counter = 0;
            ++drop.head;
            if (drop.head - drop.tail > RainRows) {
                resetRainColumn(column, false);
            }
        }

        const int x = column * RainColumnPitch;
        for (uint8_t i = 0; i < drop.tail; ++i) {
            const int cell = drop.head - i;
            if (cell < 0 || cell >= RainRows) continue;

            uint16_t color;
            if (i == 0) {
                color = panel.Color888(215, 255, 230);
            } else if (i == 1) {
                color = panel.Color888(140, 255, 175);
            } else {
                const int level = 235 - (i * 215) / drop.tail;
                const uint8_t green = clampByte(level < 24 ? 24 : level);
                color = panel.Color888(green / 6, green, green / 3);
            }

            drawRainGlyph(x, cell * RainRowPitch,
                          RainGlyphs[rainGlyphIndex[cell * RainColumns + column]],
                          color);
        }
    }
}

// -------------------------------------------------------------------- warp

constexpr uint8_t StarCount = 150;
constexpr int32_t StarFar = 1023;
constexpr int32_t StarNear = 48;
// Projection divides by z and scales by 128, so these bounds are exactly what
// keeps a freshly spawned star inside the panel at z = StarFar.
constexpr int32_t StarSpreadX = (ScreenW / 2) * StarFar / 128;
constexpr int32_t StarSpreadY = (ScreenH / 2) * StarFar / 128;

struct Star {
    int16_t x;
    int16_t y;
    int16_t z;
    int16_t previousX;
    int16_t previousY;
    uint8_t tint;
    bool hasPrevious;
};

Star stars[StarCount];
uint8_t warpPhase = 0;

const uint8_t StarTints[4][3] = {
    {255, 255, 255}, {255, 225, 190}, {195, 230, 255}, {235, 210, 255},
};

void respawnStar(Star &star, bool anywhere)
{
    star.x = static_cast<int16_t>(randomRange(-StarSpreadX, StarSpreadX));
    star.y = static_cast<int16_t>(randomRange(-StarSpreadY, StarSpreadY));
    star.z = static_cast<int16_t>(
        anywhere ? randomRange(StarNear, StarFar) : StarFar);
    star.tint = static_cast<uint8_t>(randomBelow(8) == 0 ? randomRange(1, 4) : 0);
    star.hasPrevious = false;
}

void resetWarp()
{
    for (Star &star : stars) respawnStar(star, true);
    warpPhase = 0;
}

void drawWarp()
{
    panel.fillScreen(panel.Color888(0, 0, 0));

    warpPhase += 2;
    const int speed = 5 + (sin8u(warpPhase) * 36) / 255;
    const bool streaking = speed > 20;

    for (Star &star : stars) {
        star.z = static_cast<int16_t>(star.z - speed);
        if (star.z <= StarNear) {
            respawnStar(star, false);
            continue;
        }

        const int sx = ScreenW / 2 +
                       static_cast<int>((static_cast<int32_t>(star.x) * 128) / star.z);
        const int sy = ScreenH / 2 +
                       static_cast<int>((static_cast<int32_t>(star.y) * 128) / star.z);
        if (sx < 0 || sx >= ScreenW || sy < 0 || sy >= ScreenH) {
            respawnStar(star, false);
            continue;
        }

        const int level = clampByte(
            85 + static_cast<int>(((StarFar - star.z) * 170) / StarFar));
        const uint8_t *tint = StarTints[star.tint];
        const uint16_t color = dimColor(tint[0], tint[1], tint[2],
                                        static_cast<uint8_t>(level));

        if (streaking && star.hasPrevious) {
            panel.drawLine(star.previousX, star.previousY, sx, sy,
                           dimColor(tint[0], tint[1], tint[2],
                                    static_cast<uint8_t>(level / 2)));
        }
        panel.drawPixel(sx, sy, color);
        if (level > 210) {
            // Near stars pick up a one pixel cross so they read as bright.
            const uint16_t halo = dimColor(tint[0], tint[1], tint[2], 90);
            panel.drawPixel(sx - 1, sy, halo);
            panel.drawPixel(sx + 1, sy, halo);
            panel.drawPixel(sx, sy - 1, halo);
            panel.drawPixel(sx, sy + 1, halo);
        }

        star.previousX = static_cast<int16_t>(sx);
        star.previousY = static_cast<int16_t>(sy);
        star.hasPrevious = true;
    }
}

// ------------------------------------------------------------------- pipes

constexpr uint8_t PipeColumns = 16;
constexpr uint8_t PipeRows = 8;
constexpr uint8_t PipeCellSize = 8;
constexpr uint8_t PipeHeadCount = 3;
constexpr uint8_t PipeColors = 6;
constexpr uint8_t PipeFullCells = 118;
constexpr uint8_t PipeFadeFrames = 24;
constexpr uint8_t PipeGrowFrames = 6;

constexpr uint8_t PipeUp = 1;
constexpr uint8_t PipeRight = 2;
constexpr uint8_t PipeDown = 4;
constexpr uint8_t PipeLeft = 8;

struct PipeCell {
    uint8_t links;
    uint8_t color;
    bool occupied;
};

struct PipeHead {
    uint8_t x;
    uint8_t y;
    uint8_t direction;
    uint8_t color;
    bool active;
};

PipeCell pipeCells[PipeColumns * PipeRows];
PipeHead pipeHeads[PipeHeadCount];
uint8_t pipeFrame = 0;
uint8_t nextPipeColor = 0;
uint8_t occupiedPipeCells = 0;
uint8_t pipeFade = 0;

const int8_t PipeDx[4] = {0, 1, 0, -1};
const int8_t PipeDy[4] = {-1, 0, 1, 0};
const uint8_t PipeBits[4] = {PipeUp, PipeRight, PipeDown, PipeLeft};
const uint8_t PipeOppositeBits[4] = {PipeDown, PipeLeft, PipeUp, PipeRight};
const uint8_t PipeRgb[PipeColors][3] = {
    {245, 70, 65},  {250, 190, 45},  {70, 220, 115},
    {55, 185, 245}, {205, 85, 245},  {220, 225, 235},
};

bool spawnPipe(PipeHead &head)
{
    if (occupiedPipeCells >= PipeColumns * PipeRows) return false;

    int index = -1;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const int candidate = static_cast<int>(randomBelow(PipeColumns * PipeRows));
        if (!pipeCells[candidate].occupied) {
            index = candidate;
            break;
        }
    }
    if (index < 0) {
        for (int candidate = 0; candidate < PipeColumns * PipeRows; ++candidate) {
            if (!pipeCells[candidate].occupied) {
                index = candidate;
                break;
            }
        }
    }
    if (index < 0) return false;

    head.x = static_cast<uint8_t>(index % PipeColumns);
    head.y = static_cast<uint8_t>(index / PipeColumns);
    head.direction = static_cast<uint8_t>(randomBelow(4));
    head.color = nextPipeColor;
    head.active = true;
    nextPipeColor = static_cast<uint8_t>((nextPipeColor + 1) % PipeColors);
    pipeCells[index] = {0, head.color, true};
    ++occupiedPipeCells;
    return true;
}

void resetPipes()
{
    memset(pipeCells, 0, sizeof(pipeCells));
    memset(pipeHeads, 0, sizeof(pipeHeads));
    occupiedPipeCells = 0;
    pipeFade = 0;
    pipeFrame = 0;
    nextPipeColor = static_cast<uint8_t>(randomBelow(PipeColors));
    for (PipeHead &head : pipeHeads) spawnPipe(head);
}

void growPipe(PipeHead &head)
{
    uint8_t choices[4];
    uint8_t choiceCount = 0;
    for (uint8_t direction = 0; direction < 4; ++direction) {
        const int nx = head.x + PipeDx[direction];
        const int ny = head.y + PipeDy[direction];
        if (nx < 0 || nx >= PipeColumns || ny < 0 || ny >= PipeRows) continue;
        if (!pipeCells[ny * PipeColumns + nx].occupied) {
            choices[choiceCount++] = direction;
        }
    }
    if (choiceCount == 0) {
        head.active = false;
        return;
    }

    // Bias towards carrying straight on, which reads as pipework rather than
    // a random walk.
    uint8_t direction = choices[randomBelow(choiceCount)];
    if (randomBelow(100) < 65) {
        for (uint8_t i = 0; i < choiceCount; ++i) {
            if (choices[i] == head.direction) {
                direction = head.direction;
                break;
            }
        }
    }

    const uint8_t nx = static_cast<uint8_t>(head.x + PipeDx[direction]);
    const uint8_t ny = static_cast<uint8_t>(head.y + PipeDy[direction]);
    PipeCell &current = pipeCells[head.y * PipeColumns + head.x];
    PipeCell &next = pipeCells[ny * PipeColumns + nx];
    current.links |= PipeBits[direction];
    current.color = head.color;
    next.links |= PipeOppositeBits[direction];
    next.color = head.color;
    next.occupied = true;
    ++occupiedPipeCells;
    head.x = nx;
    head.y = ny;
    head.direction = direction;
}

void drawPipes()
{
    panel.fillScreen(panel.Color888(0, 0, 0));

    if (pipeFade > 0) {
        --pipeFade;
        if (pipeFade == 0) {
            resetPipes();
            return;
        }
    } else if (++pipeFrame >= PipeGrowFrames) {
        pipeFrame = 0;
        for (PipeHead &head : pipeHeads) {
            if (head.active) growPipe(head);
        }
        if (occupiedPipeCells >= PipeFullCells) {
            pipeFade = PipeFadeFrames;
        } else {
            for (PipeHead &head : pipeHeads) {
                if (!head.active) spawnPipe(head);
            }
        }
    }

    const uint8_t level = pipeFade > 0
                              ? static_cast<uint8_t>((pipeFade * 255u) /
                                                     PipeFadeFrames)
                              : 255;

    uint16_t body[PipeColors];
    uint16_t highlight[PipeColors];
    for (uint8_t i = 0; i < PipeColors; ++i) {
        body[i] = dimColor(PipeRgb[i][0], PipeRgb[i][1], PipeRgb[i][2],
                           static_cast<uint8_t>((level * 3) / 4));
        highlight[i] = dimColor(PipeRgb[i][0], PipeRgb[i][1], PipeRgb[i][2],
                                level);
    }
    const uint16_t gloss = dimColor(255, 255, 255, level);

    for (int y = 0; y < PipeRows; ++y) {
        for (int x = 0; x < PipeColumns; ++x) {
            const PipeCell &cell = pipeCells[y * PipeColumns + x];
            if (!cell.occupied) continue;

            const int cx = x * PipeCellSize + 4;
            const int cy = y * PipeCellSize + 4;
            const uint16_t dark = body[cell.color];
            const uint16_t light = highlight[cell.color];

            // Arms first, joint on top, so the joint hides the seams.
            if (cell.links & PipeUp) {
                panel.fillRect(cx - 1, cy - 4, 3, 4, dark);
                panel.drawFastVLine(cx - 1, cy - 4, 4, light);
            }
            if (cell.links & PipeDown) {
                panel.fillRect(cx - 1, cy, 3, 5, dark);
                panel.drawFastVLine(cx - 1, cy, 5, light);
            }
            if (cell.links & PipeLeft) {
                panel.fillRect(cx - 4, cy - 1, 4, 3, dark);
                panel.drawFastHLine(cx - 4, cy - 1, 4, light);
            }
            if (cell.links & PipeRight) {
                panel.fillRect(cx, cy - 1, 5, 3, dark);
                panel.drawFastHLine(cx, cy - 1, 5, light);
            }

            panel.fillRect(cx - 2, cy - 2, 5, 5, dark);
            panel.drawFastHLine(cx - 2, cy - 2, 4, light);
            panel.drawFastVLine(cx - 2, cy - 2, 4, light);
            panel.drawPixel(cx - 1, cy - 1, gloss);
        }
    }
}

// ------------------------------------------------------------------- snake

// Auto-playing snake, after the Info-Orbs SnakeWidget. The AI steers towards
// the nearest food on a wrapping grid. An occupancy grid keeps every
// collision test O(1) instead of walking the whole body, which matters once
// the snake is long.

constexpr uint8_t SnakeCellSize = 4;
constexpr uint8_t SnakeGridW = ScreenW / SnakeCellSize;
constexpr uint8_t SnakeGridH = ScreenH / SnakeCellSize;
constexpr uint16_t SnakeMaxLength = 220;
constexpr uint8_t SnakeStartLength = 14;
constexpr uint8_t SnakeFoodCount = 4;
constexpr uint8_t SnakeStepFrames = 2;
constexpr uint8_t SnakeBodyShades = 12;

struct SnakeCell {
    uint8_t x;
    uint8_t y;
};

struct SnakeFood {
    uint8_t x;
    uint8_t y;
    bool active;
};

SnakeCell snakeBody[SnakeMaxLength];
uint8_t snakeOccupied[SnakeGridW * SnakeGridH];
SnakeFood snakeFood[SnakeFoodCount];
uint16_t snakeBodyPalette[SnakeBodyShades];
uint16_t snakeHeadIndex = 0;
uint16_t snakeLength = 0;
uint8_t snakeDirection = 0;  // 0 right, 1 down, 2 left, 3 up
uint8_t snakeStepCounter = 0;
uint8_t snakeFoodPulse = 0;

const int8_t SnakeDx[4] = {1, 0, -1, 0};
const int8_t SnakeDy[4] = {0, 1, 0, -1};

inline SnakeCell &snakeSegment(uint16_t index)
{
    return snakeBody[(snakeHeadIndex + index) % SnakeMaxLength];
}

inline uint8_t snakeWrap(int value, uint8_t limit)
{
    if (value < 0) return static_cast<uint8_t>(limit - 1);
    if (value >= limit) return 0;
    return static_cast<uint8_t>(value);
}

inline uint8_t &snakeCellAt(uint8_t x, uint8_t y)
{
    return snakeOccupied[y * SnakeGridW + x];
}

// Shortest distance on a torus: going the long way round is never the answer.
inline int snakeAxisDistance(int a, int b, int limit)
{
    int delta = a > b ? a - b : b - a;
    if (delta > limit / 2) delta = limit - delta;
    return delta;
}

void spawnSnakeFood(SnakeFood &food)
{
    food.active = false;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const uint8_t x = static_cast<uint8_t>(randomBelow(SnakeGridW));
        const uint8_t y = static_cast<uint8_t>(randomBelow(SnakeGridH));
        if (snakeCellAt(x, y) != 0) continue;

        bool taken = false;
        for (const SnakeFood &other : snakeFood) {
            if (other.active && other.x == x && other.y == y) {
                taken = true;
                break;
            }
        }
        if (taken) continue;

        food = {x, y, true};
        return;
    }
}

void resetSnake()
{
    memset(snakeOccupied, 0, sizeof(snakeOccupied));
    snakeHeadIndex = 0;
    snakeLength = SnakeStartLength;
    snakeDirection = 0;
    snakeStepCounter = 0;

    const int startX = SnakeGridW / 2;
    const int startY = SnakeGridH / 2;
    for (uint16_t i = 0; i < snakeLength; ++i) {
        const uint8_t x =
            static_cast<uint8_t>((startX - i + SnakeGridW) % SnakeGridW);
        snakeBody[i] = {x, static_cast<uint8_t>(startY)};
        snakeCellAt(x, static_cast<uint8_t>(startY)) = 1;
    }

    for (SnakeFood &food : snakeFood) food.active = false;
    for (SnakeFood &food : snakeFood) spawnSnakeFood(food);
}

void stepSnake()
{
    const SnakeCell head = snakeSegment(0);
    const SnakeCell tail = snakeSegment(snakeLength - 1);

    int bestDirection = -1;
    int bestScore = -100000;
    for (uint8_t direction = 0; direction < 4; ++direction) {
        if ((direction + 2) % 4 == snakeDirection) continue;  // no reversing

        const uint8_t nx = snakeWrap(head.x + SnakeDx[direction], SnakeGridW);
        const uint8_t ny = snakeWrap(head.y + SnakeDy[direction], SnakeGridH);
        // The tail square is free: it moves away on this same step.
        if (snakeCellAt(nx, ny) != 0 && !(nx == tail.x && ny == tail.y)) continue;

        int nearest = 10000;
        for (const SnakeFood &food : snakeFood) {
            if (!food.active) continue;
            const int distance = snakeAxisDistance(nx, food.x, SnakeGridW) +
                                 snakeAxisDistance(ny, food.y, SnakeGridH);
            if (distance < nearest) nearest = distance;
        }

        int score = 1000 - nearest * 8;
        // Favour squares with room around them. Pure food-chasing walks into
        // its own coils within a few lengths; this alone avoids most of it.
        for (uint8_t probe = 0; probe < 4; ++probe) {
            const uint8_t px = snakeWrap(nx + SnakeDx[probe], SnakeGridW);
            const uint8_t py = snakeWrap(ny + SnakeDy[probe], SnakeGridH);
            if (snakeCellAt(px, py) == 0) score += 4;
        }
        if (direction == snakeDirection) score += 2;

        if (score > bestScore) {
            bestScore = score;
            bestDirection = direction;
        }
    }

    if (bestDirection < 0) {  // boxed in
        resetSnake();
        return;
    }
    snakeDirection = static_cast<uint8_t>(bestDirection);

    const uint8_t nx = snakeWrap(head.x + SnakeDx[snakeDirection], SnakeGridW);
    const uint8_t ny = snakeWrap(head.y + SnakeDy[snakeDirection], SnakeGridH);

    bool grew = false;
    for (SnakeFood &food : snakeFood) {
        if (food.active && food.x == nx && food.y == ny) {
            grew = snakeLength < SnakeMaxLength;
            spawnSnakeFood(food);
            break;
        }
    }

    // Clear the tail before writing the head, so a head landing on the square
    // the tail just vacated stays marked as occupied.
    if (!grew) snakeCellAt(tail.x, tail.y) = 0;
    snakeHeadIndex =
        static_cast<uint16_t>((snakeHeadIndex + SnakeMaxLength - 1) % SnakeMaxLength);
    snakeBody[snakeHeadIndex] = {nx, ny};
    if (grew) ++snakeLength;
    snakeCellAt(nx, ny) = 1;
}

void drawSnake()
{
    panel.fillScreen(panel.Color888(0, 0, 0));

    if (++snakeStepCounter >= SnakeStepFrames) {
        snakeStepCounter = 0;
        stepSnake();
    }

    snakeFoodPulse += 10;
    const uint8_t pulse =
        static_cast<uint8_t>(150 + (sin8(snakeFoodPulse) * 105) / 127);
    for (const SnakeFood &food : snakeFood) {
        if (!food.active) continue;
        const int x = food.x * SnakeCellSize;
        const int y = food.y * SnakeCellSize;
        panel.fillRect(x, y, 3, 3, dimColor(255, 70, 60, pulse));
        panel.drawPixel(x + 1, y + 1, panel.Color888(255, 225, 195));
    }

    for (uint16_t i = 0; i < snakeLength; ++i) {
        const SnakeCell &cell = snakeSegment(i);
        const int x = cell.x * SnakeCellSize;
        const int y = cell.y * SnakeCellSize;
        if (i == 0) {
            panel.fillRect(x, y, 3, 3, panel.Color888(235, 255, 130));
        } else {
            const uint16_t shade =
                static_cast<uint16_t>((i * SnakeBodyShades) / snakeLength);
            panel.fillRect(x, y, 3, 3, snakeBodyPalette[shade]);
        }
    }
}

// --------------------------------------------------------------- fireworks

constexpr uint8_t RocketCount = 4;
constexpr uint8_t SparkCount = 160;
constexpr uint8_t FireworkColors = 6;

enum class BurstType : uint8_t {
    Ring,
    Chrysanthemum,
    Willow,
};

struct Rocket {
    float x;
    float y;
    float velocity;
    float targetY;
    uint8_t color;
    BurstType burst;
    bool active;
};

struct Spark {
    float x;
    float y;
    float vx;
    float vy;
    uint8_t life;
    uint8_t decay;
    uint8_t color;
    bool active;
};

Rocket rockets[RocketCount];
Spark sparks[SparkCount];
uint32_t nextLaunchMs = 0;

const uint8_t FireworkRgb[FireworkColors][3] = {
    {255, 65, 55},  {255, 190, 35},  {70, 230, 110},
    {55, 190, 255}, {220, 80, 255},  {255, 110, 190},
};

void resetFireworks()
{
    memset(rockets, 0, sizeof(rockets));
    memset(sparks, 0, sizeof(sparks));
    nextLaunchMs = 0;
}

void explode(const Rocket &rocket)
{
    // A ring keeps its sparks on evenly spaced spokes at one speed; the other
    // two scatter both angle and speed, which is what makes them read as
    // filled bursts rather than another circle.
    const int requested = rocket.burst == BurstType::Ring ? 30 : 38;
    const float offset = static_cast<float>(randomBelow(628)) / 100.0f;
    int created = 0;

    for (Spark &spark : sparks) {
        if (spark.active) continue;

        float angle;
        float speed;
        uint8_t decay;
        switch (rocket.burst) {
            case BurstType::Ring:
                angle = offset +
                        static_cast<float>(created) * (2.0f * PI / requested);
                speed = 2.5f;
                decay = 8;
                break;
            case BurstType::Willow:
                angle = static_cast<float>(randomBelow(628)) / 100.0f;
                speed = 0.7f + static_cast<float>(randomBelow(90)) / 100.0f;
                decay = 3;
                break;
            default:
                angle = static_cast<float>(randomBelow(628)) / 100.0f;
                speed = 0.5f + static_cast<float>(randomBelow(230)) / 100.0f;
                decay = 7;
                break;
        }

        spark = {rocket.x,
                 rocket.y,
                 cosf(angle) * speed,
                 sinf(angle) * speed,
                 255,
                 decay,
                 rocket.color,
                 true};
        if (++created == requested) break;
    }
}

void launchRocket(uint32_t now)
{
    nextLaunchMs = now + randomRange(300, 760);
    for (Rocket &rocket : rockets) {
        if (rocket.active) continue;
        rocket = {static_cast<float>(randomRange(10, ScreenW - 10)),
                  static_cast<float>(ScreenH - 1),
                  -static_cast<float>(randomRange(22, 34)) / 10.0f,
                  static_cast<float>(randomRange(6, 30)),
                  static_cast<uint8_t>(randomBelow(FireworkColors)),
                  static_cast<BurstType>(randomBelow(3)),
                  true};
        return;
    }
}

void drawFireworks(uint32_t now)
{
    panel.fillScreen(panel.Color888(0, 0, 0));
    if (now >= nextLaunchMs) launchRocket(now);

    for (Rocket &rocket : rockets) {
        if (!rocket.active) continue;
        rocket.y += rocket.velocity;
        rocket.velocity += 0.03f;  // rockets slow as they climb

        const int x = static_cast<int>(rocket.x);
        const int y = static_cast<int>(rocket.y);
        const uint8_t *rgb = FireworkRgb[rocket.color];
        panel.drawPixel(x, y, panel.Color888(255, 245, 220));
        panel.drawPixel(x, y + 1, dimColor(rgb[0], rgb[1], rgb[2], 200));
        for (int trail = 2; trail < 6; ++trail) {
            panel.drawPixel(x, y + trail,
                            dimColor(255, 150, 40,
                                     static_cast<uint8_t>(160 - trail * 30)));
        }

        if (rocket.y <= rocket.targetY || rocket.velocity >= 0.0f) {
            explode(rocket);
            rocket.active = false;
        }
    }

    for (Spark &spark : sparks) {
        if (!spark.active) continue;

        spark.x += spark.vx;
        spark.y += spark.vy;
        spark.vx *= 0.985f;
        spark.vy = spark.vy * 0.985f + 0.075f;
        spark.life = spark.life > spark.decay ? spark.life - spark.decay : 0;

        const int x = static_cast<int>(spark.x);
        const int y = static_cast<int>(spark.y);
        if (spark.life == 0 || x < 0 || x >= ScreenW || y < 0 || y >= ScreenH) {
            spark.active = false;
            continue;
        }

        const uint8_t *rgb = FireworkRgb[spark.color];
        if (spark.life > 235) {
            panel.drawPixel(x, y, panel.Color888(255, 250, 235));
        } else if (spark.life < 90 && randomBelow(16) == 0) {
            panel.drawPixel(x, y, panel.Color888(255, 235, 200));  // twinkle
        } else {
            panel.drawPixel(x, y, dimColor(rgb[0], rgb[1], rgb[2], spark.life));
        }
    }
}

// --------------------------------------------------------------- asteroids

// After the Info-Orbs AsteroidsWidget: the ship flies itself, turning towards
// the nearest rock, firing once it lines up and thrusting when the target is
// far off. Angles are 8-bit turns so the shared sine table does the geometry;
// only the aim needs atan2f, once per frame.

constexpr uint8_t AsteroidMax = 16;
constexpr uint8_t BulletMax = 8;
constexpr uint8_t DebrisMax = 52;
constexpr uint8_t SpaceStarCount = 26;
constexpr uint8_t AsteroidPoints = 8;
constexpr uint8_t AsteroidShapeCount = 3;
constexpr uint8_t AsteroidColors = 6;
constexpr uint8_t ShotFrames = 8;
constexpr uint16_t AsteroidSpawnFrames = 70;
constexpr uint8_t ShipInvincibleFrames = 54;

const uint8_t AsteroidRadii[3] = {9, 6, 3};
const float AsteroidSpeeds[3] = {0.32f, 0.52f, 0.78f};

// Radius multipliers in percent, so each variant keeps a stable rocky outline
// as it rotates. Neighbouring points stay within about 12% of each other:
// alternating long and short radii reads as a star, not a rock.
const uint8_t AsteroidShapes[AsteroidShapeCount][AsteroidPoints] = {
    {100, 93, 76, 68, 75, 88, 98, 95},
    {82, 92, 100, 94, 80, 66, 72, 86},
    {96, 86, 70, 74, 88, 100, 92, 84},
};

const uint8_t AsteroidRgb[AsteroidColors][3] = {
    {255, 90, 80},  {255, 180, 60},  {245, 240, 110},
    {90, 235, 140}, {90, 200, 255},  {215, 120, 250},
};

struct Asteroid {
    float x, y, vx, vy;
    uint8_t angle;
    int8_t spin;
    uint8_t size;
    uint8_t shape;
    uint8_t color;
    bool active;
};

struct Bullet {
    float x, y, vx, vy;
    uint8_t life;
    bool active;
};

struct Debris {
    float x, y, vx, vy;
    uint8_t life;
    uint8_t decay;
    uint8_t color;
    bool white;
    bool active;
};

struct SpaceStar {
    uint8_t x, y, level, phase;
};

struct Ship {
    float x, y, vx, vy;
    uint8_t angle;
    uint8_t invincible;
    bool thrusting;
};

Asteroid asteroids[AsteroidMax];
Bullet bullets[BulletMax];
Debris debris[DebrisMax];
SpaceStar spaceStars[SpaceStarCount];
Ship ship;
uint8_t shotCooldown = 0;
uint16_t asteroidSpawnCounter = 0;

inline int16_t cos8(uint8_t angle)
{
    return sin8(static_cast<uint8_t>(angle + 64));
}

inline float cosUnit(uint8_t angle)
{
    return cos8(angle) * (1.0f / 127.0f);
}

inline float sinUnit(uint8_t angle)
{
    return sin8(angle) * (1.0f / 127.0f);
}

// Shortest signed separation on a torus.
inline float wrapDelta(float delta, float span)
{
    if (delta > span / 2) return delta - span;
    if (delta < -span / 2) return delta + span;
    return delta;
}

inline float wrapCoord(float value, float span)
{
    if (value < 0) return value + span;
    if (value >= span) return value - span;
    return value;
}

void spawnAsteroidAt(float x, float y, uint8_t size, float baseVx, float baseVy)
{
    for (Asteroid &rock : asteroids) {
        if (rock.active) continue;

        const uint8_t heading = static_cast<uint8_t>(randomBelow(256));
        const float speed = AsteroidSpeeds[size];
        rock.x = x;
        rock.y = y;
        rock.vx = baseVx + cosUnit(heading) * speed;
        rock.vy = baseVy + sinUnit(heading) * speed;
        rock.angle = static_cast<uint8_t>(randomBelow(256));
        rock.spin = static_cast<int8_t>(randomRange(-3, 4));
        rock.size = size;
        rock.shape = static_cast<uint8_t>(randomBelow(AsteroidShapeCount));
        rock.color = static_cast<uint8_t>(randomBelow(AsteroidColors));
        rock.active = true;
        return;
    }
}

void spawnAsteroidFromEdge()
{
    // Anywhere clear of the ship. Spawning exactly on an edge would put a
    // rock half off the panel from its very first frame, which on 128x64
    // reads as a glitch rather than as something drifting in.
    for (int attempt = 0; attempt < 24; ++attempt) {
        const float x = static_cast<float>(randomBelow(ScreenW));
        const float y = static_cast<float>(randomBelow(ScreenH));
        const float dx = wrapDelta(x - ship.x, ScreenW);
        const float dy = wrapDelta(y - ship.y, ScreenH);
        if (dx * dx + dy * dy < 30.0f * 30.0f) continue;
        spawnAsteroidAt(x, y, 0, 0.0f, 0.0f);
        return;
    }
}

void createDebris(float x, float y, uint8_t color, uint8_t count)
{
    uint8_t created = 0;
    for (Debris &piece : debris) {
        if (piece.active) continue;

        const uint8_t heading = static_cast<uint8_t>(randomBelow(256));
        const float speed = 0.4f + static_cast<float>(randomBelow(140)) / 100.0f;
        piece.x = x;
        piece.y = y;
        piece.vx = cosUnit(heading) * speed;
        piece.vy = sinUnit(heading) * speed;
        piece.life = 255;
        piece.decay = static_cast<uint8_t>(randomRange(6, 14));
        piece.color = color;
        piece.white = randomBelow(100) < 30;
        piece.active = true;
        if (++created >= count) return;
    }
}

void resetAsteroids()
{
    memset(asteroids, 0, sizeof(asteroids));
    memset(bullets, 0, sizeof(bullets));
    memset(debris, 0, sizeof(debris));
    shotCooldown = 0;
    asteroidSpawnCounter = 0;

    ship.x = ScreenW / 2.0f;
    ship.y = ScreenH / 2.0f;
    ship.vx = 0.0f;
    ship.vy = 0.0f;
    ship.angle = 192;  // pointing up
    ship.invincible = ShipInvincibleFrames;
    ship.thrusting = false;

    for (SpaceStar &star : spaceStars) {
        star.x = static_cast<uint8_t>(randomBelow(ScreenW));
        star.y = static_cast<uint8_t>(randomBelow(ScreenH));
        star.level = static_cast<uint8_t>(randomRange(45, 130));
        star.phase = static_cast<uint8_t>(randomBelow(256));
    }

    for (int i = 0; i < 5; ++i) spawnAsteroidFromEdge();
}

Asteroid *nearestAsteroid()
{
    Asteroid *nearest = nullptr;
    float nearestDistance = 1e9f;
    for (Asteroid &rock : asteroids) {
        if (!rock.active) continue;
        const float dx = wrapDelta(rock.x - ship.x, ScreenW);
        const float dy = wrapDelta(rock.y - ship.y, ScreenH);
        const float distance = dx * dx + dy * dy;
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = &rock;
        }
    }
    return nearest;
}

void fireBullet()
{
    for (Bullet &bullet : bullets) {
        if (bullet.active) continue;
        bullet.x = ship.x + cosUnit(ship.angle) * 6.0f;
        bullet.y = ship.y + sinUnit(ship.angle) * 6.0f;
        bullet.vx = cosUnit(ship.angle) * 2.6f + ship.vx * 0.5f;
        bullet.vy = sinUnit(ship.angle) * 2.6f + ship.vy * 0.5f;
        bullet.life = 34;
        bullet.active = true;
        return;
    }
}

void updateShip()
{
    const Asteroid *target = nearestAsteroid();
    ship.thrusting = false;

    if (target != nullptr) {
        const float dx = wrapDelta(target->x - ship.x, ScreenW);
        const float dy = wrapDelta(target->y - ship.y, ScreenH);

        const uint8_t aim =
            static_cast<uint8_t>(lroundf(atan2f(dy, dx) * (128.0f / PI)));
        const int8_t turn = static_cast<int8_t>(aim - ship.angle);
        ship.angle = static_cast<uint8_t>(ship.angle + turn / 4);

        if (shotCooldown == 0 && turn > -14 && turn < 14) {
            fireBullet();
            shotCooldown = ShotFrames;
        }

        if (dx * dx + dy * dy > 26.0f * 26.0f) {
            ship.thrusting = true;
            ship.vx += cosUnit(ship.angle) * 0.09f;
            ship.vy += sinUnit(ship.angle) * 0.09f;
        }
    }

    ship.vx *= 0.98f;
    ship.vy *= 0.98f;
    const float speed = sqrtf(ship.vx * ship.vx + ship.vy * ship.vy);
    if (speed > 1.9f) {
        ship.vx = (ship.vx / speed) * 1.9f;
        ship.vy = (ship.vy / speed) * 1.9f;
    }

    ship.x = wrapCoord(ship.x + ship.vx, ScreenW);
    ship.y = wrapCoord(ship.y + ship.vy, ScreenH);

    if (shotCooldown > 0) --shotCooldown;
    if (ship.invincible > 0) --ship.invincible;
}

void killShip()
{
    createDebris(ship.x, ship.y, 4, 20);
    ship.x = ScreenW / 2.0f;
    ship.y = ScreenH / 2.0f;
    ship.vx = 0.0f;
    ship.vy = 0.0f;
    ship.invincible = ShipInvincibleFrames;
}

void updateAsteroidField()
{
    uint8_t liveRocks = 0;
    for (Asteroid &rock : asteroids) {
        if (!rock.active) continue;
        ++liveRocks;
        rock.x = wrapCoord(rock.x + rock.vx, ScreenW);
        rock.y = wrapCoord(rock.y + rock.vy, ScreenH);
        rock.angle = static_cast<uint8_t>(rock.angle + rock.spin);
    }

    if (++asteroidSpawnCounter >= AsteroidSpawnFrames) {
        asteroidSpawnCounter = 0;
        if (liveRocks < 7) spawnAsteroidFromEdge();
    }

    for (Bullet &bullet : bullets) {
        if (!bullet.active) continue;
        bullet.x = wrapCoord(bullet.x + bullet.vx, ScreenW);
        bullet.y = wrapCoord(bullet.y + bullet.vy, ScreenH);
        if (--bullet.life == 0) bullet.active = false;
    }

    for (Debris &piece : debris) {
        if (!piece.active) continue;
        piece.x += piece.vx;
        piece.y += piece.vy;
        piece.vx *= 0.97f;
        piece.vy *= 0.97f;
        piece.life = piece.life > piece.decay ? piece.life - piece.decay : 0;
        if (piece.life == 0 || piece.x < 0 || piece.x >= ScreenW ||
            piece.y < 0 || piece.y >= ScreenH) {
            piece.active = false;
        }
    }
}

void checkAsteroidCollisions()
{
    for (Bullet &bullet : bullets) {
        if (!bullet.active) continue;
        for (Asteroid &rock : asteroids) {
            if (!rock.active) continue;
            const float dx = wrapDelta(bullet.x - rock.x, ScreenW);
            const float dy = wrapDelta(bullet.y - rock.y, ScreenH);
            const float reach = AsteroidRadii[rock.size] + 1.0f;
            if (dx * dx + dy * dy > reach * reach) continue;

            bullet.active = false;
            rock.active = false;
            createDebris(rock.x, rock.y, rock.color,
                         static_cast<uint8_t>(11 - rock.size * 3));
            if (rock.size < 2) {
                const uint8_t half = static_cast<uint8_t>(rock.size + 1);
                spawnAsteroidAt(rock.x, rock.y, half, rock.vx * 0.6f,
                                rock.vy * 0.6f);
                spawnAsteroidAt(rock.x, rock.y, half, -rock.vx * 0.6f,
                                -rock.vy * 0.6f);
            }
            break;
        }
    }

    if (ship.invincible > 0) return;
    for (Asteroid &rock : asteroids) {
        if (!rock.active) continue;
        const float dx = wrapDelta(ship.x - rock.x, ScreenW);
        const float dy = wrapDelta(ship.y - rock.y, ScreenH);
        const float reach = AsteroidRadii[rock.size] + 3.0f;
        if (dx * dx + dy * dy > reach * reach) continue;

        rock.active = false;
        createDebris(rock.x, rock.y, rock.color, 10);
        killShip();
        return;
    }
}

void drawAsteroidAt(const Asteroid &rock, int originX, int originY)
{
    const uint8_t *shape = AsteroidShapes[rock.shape];
    const uint8_t *rgb = AsteroidRgb[rock.color];
    const uint16_t color = panel.Color888(rgb[0], rgb[1], rgb[2]);
    const int radius = AsteroidRadii[rock.size];

    if (rock.size == 2) {
        // Three pixels across: an eight point polygon just collapses into
        // noise at this size, so draw the fragment as a solid chip.
        panel.drawFastHLine(originX - 1, originY, 3, color);
        panel.drawPixel(originX, originY - 1, color);
        panel.drawPixel(originX, originY + 1, color);
        return;
    }

    int firstX = 0, firstY = 0, previousX = 0, previousY = 0;
    for (uint8_t i = 0; i < AsteroidPoints; ++i) {
        const uint8_t angle =
            static_cast<uint8_t>(rock.angle + i * (256 / AsteroidPoints));
        const int reach = (radius * shape[i]) / 100;
        const int px = originX + (cos8(angle) * reach) / 127;
        const int py = originY + (sin8(angle) * reach) / 127;
        if (i == 0) {
            firstX = px;
            firstY = py;
        } else {
            panel.drawLine(previousX, previousY, px, py, color);
        }
        previousX = px;
        previousY = py;
    }
    panel.drawLine(previousX, previousY, firstX, firstY, color);
}

void drawShipAt(int originX, int originY)
{
    // Blink over the first half of the invincibility window.
    if (ship.invincible > ShipInvincibleFrames / 2 &&
        (ship.invincible / 3) % 2 == 0) {
        return;
    }

    const int tipX = originX + (cos8(ship.angle) * 6) / 127;
    const int tipY = originY + (sin8(ship.angle) * 6) / 127;
    const uint8_t leftAngle = static_cast<uint8_t>(ship.angle + 102);
    const uint8_t rightAngle = static_cast<uint8_t>(ship.angle - 102);
    const int leftX = originX + (cos8(leftAngle) * 5) / 127;
    const int leftY = originY + (sin8(leftAngle) * 5) / 127;
    const int rightX = originX + (cos8(rightAngle) * 5) / 127;
    const int rightY = originY + (sin8(rightAngle) * 5) / 127;

    const uint16_t hull = panel.Color888(120, 235, 255);
    panel.drawLine(tipX, tipY, leftX, leftY, hull);
    panel.drawLine(tipX, tipY, rightX, rightY, hull);
    panel.drawLine(leftX, leftY, rightX, rightY, panel.Color888(60, 150, 190));

    if (ship.thrusting) {
        const int flameX = originX - (cos8(ship.angle) * 6) / 127;
        const int flameY = originY - (sin8(ship.angle) * 6) / 127;
        panel.drawPixel(flameX, flameY,
                        randomBelow(2) == 0 ? panel.Color888(255, 170, 40)
                                            : panel.Color888(255, 90, 30));
        panel.drawPixel(originX - (cos8(ship.angle) * 4) / 127,
                        originY - (sin8(ship.angle) * 4) / 127,
                        panel.Color888(255, 240, 170));
    }
}

void drawAsteroidsScene()
{
    panel.fillScreen(panel.Color888(0, 0, 0));

    updateShip();
    updateAsteroidField();
    checkAsteroidCollisions();

    for (SpaceStar &star : spaceStars) {
        star.phase += 3;
        const uint8_t level = static_cast<uint8_t>(
            clampByte(star.level + (sin8(star.phase) * 40) / 127));
        panel.drawPixel(star.x, star.y, dimColor(190, 205, 235, level));
    }

    for (const Debris &piece : debris) {
        if (!piece.active) continue;
        const uint8_t *rgb = AsteroidRgb[piece.color];
        panel.drawPixel(static_cast<int>(piece.x), static_cast<int>(piece.y),
                        piece.white
                            ? dimColor(255, 250, 240, piece.life)
                            : dimColor(rgb[0], rgb[1], rgb[2], piece.life));
    }

    for (const Bullet &bullet : bullets) {
        if (!bullet.active) continue;
        panel.drawPixel(static_cast<int>(bullet.x), static_cast<int>(bullet.y),
                        panel.Color888(255, 250, 150));
    }

    // Rocks and the ship are big enough that clipping them at the edge would
    // read as a pop, so each is drawn again for whichever wrap it straddles.
    for (const Asteroid &rock : asteroids) {
        if (!rock.active) continue;
        const int radius = AsteroidRadii[rock.size];
        for (int ox = -1; ox <= 1; ++ox) {
            for (int oy = -1; oy <= 1; ++oy) {
                const int px = static_cast<int>(rock.x) + ox * ScreenW;
                const int py = static_cast<int>(rock.y) + oy * ScreenH;
                if (px < -radius || px > ScreenW + radius) continue;
                if (py < -radius || py > ScreenH + radius) continue;
                drawAsteroidAt(rock, px, py);
            }
        }
    }

    for (int ox = -1; ox <= 1; ++ox) {
        for (int oy = -1; oy <= 1; ++oy) {
            const int px = static_cast<int>(ship.x) + ox * ScreenW;
            const int py = static_cast<int>(ship.y) + oy * ScreenH;
            if (px < -7 || px > ScreenW + 7) continue;
            if (py < -7 || py > ScreenH + 7) continue;
            drawShipAt(px, py);
        }
    }
}

// -------------------------------------------------------------- transitions

// Ordered 8x8 dither. Blacking out pixels above a rising threshold gives the
// stippled fade every 8-bit demo used between parts.
const uint8_t Bayer8[64] = {
    0,  32, 8,  40, 2,  34, 10, 42, 48, 16, 56, 24, 50, 18, 58, 26,
    12, 44, 4,  36, 14, 46, 6,  38, 60, 28, 52, 20, 62, 30, 54, 22,
    3,  35, 11, 43, 1,  33, 9,  41, 51, 19, 59, 27, 49, 17, 57, 25,
    15, 47, 7,  39, 13, 45, 5,  37, 63, 31, 55, 23, 61, 29, 53, 21,
};

uint8_t dissolveThreshold(uint32_t elapsed)
{
    if (elapsed < DissolveMs) {
        return static_cast<uint8_t>((elapsed * 64) / DissolveMs);
    }
    if (elapsed + DissolveMs >= SceneMs) {
        const uint32_t remaining = SceneMs > elapsed ? SceneMs - elapsed : 0;
        return static_cast<uint8_t>((remaining * 64) / DissolveMs);
    }
    return 64;
}

void applyDissolve(uint8_t threshold)
{
    if (threshold >= 64) return;
    const uint16_t black = panel.Color888(0, 0, 0);
    for (int y = 0; y < ScreenH; ++y) {
        const uint8_t *row = &Bayer8[(y & 7) * 8];
        for (int x = 0; x < ScreenW; ++x) {
            if (row[x & 7] >= threshold) panel.drawPixel(x, y, black);
        }
    }
}

void drawTitle(uint32_t elapsed)
{
    if (elapsed < DissolveMs || elapsed >= TitleMs) return;

    uint8_t level = 255;
    const uint32_t fadeStart = TitleMs - TitleFadeMs;
    if (elapsed > fadeStart) {
        level = static_cast<uint8_t>(((TitleMs - elapsed) * 255) / TitleFadeMs);
    }
    if (level < 24) return;

    const char *title = SceneTitles[static_cast<uint8_t>(scene)];
    constexpr int y = ScreenH - GlyphH - 4;
    maskClear(y - 1, y + GlyphH);
    maskText(3, y, title);
    maskRender(y - 1, y + GlyphH, dimColor(255, 255, 255, level),
               panel.Color888(0, 0, 0));
}

// ------------------------------------------------------------------ scenes

void resetScene()
{
    switch (scene) {
        case Scene::Fire: resetFire(); break;
        case Scene::Plasma: resetPlasma(); break;
        case Scene::Rain: resetRain(); break;
        case Scene::Warp: resetWarp(); break;
        case Scene::Pipes: resetPipes(); break;
        case Scene::Snake: resetSnake(); break;
        case Scene::Fireworks: resetFireworks(); break;
        case Scene::Asteroids: resetAsteroids(); break;
        case Scene::Count: break;
    }
}

void renderScene(uint32_t now)
{
    switch (scene) {
        case Scene::Fire: updateFire(); drawFire(); break;
        case Scene::Plasma: drawPlasma(); break;
        case Scene::Rain: drawRain(); break;
        case Scene::Warp: drawWarp(); break;
        case Scene::Pipes: drawPipes(); break;
        case Scene::Snake: drawSnake(); break;
        case Scene::Fireworks: drawFireworks(now); break;
        case Scene::Asteroids: drawAsteroidsScene(); break;
        case Scene::Count: break;
    }
}

void buildPalettes()
{
    static const GradientStop fireStops[] = {
        {0, 0, 0, 0},         {34, 0, 0, 0},        {80, 130, 10, 0},
        {140, 240, 65, 0},    {195, 255, 165, 25},  {232, 255, 235, 140},
        {255, 255, 255, 240},
    };
    buildGradient(firePalette, FirePaletteSize, fireStops,
                  sizeof(fireStops) / sizeof(fireStops[0]));

    // Wraps back to the first stop so palette cycling is seamless.
    static const GradientStop plasmaStops[] = {
        {0, 255, 60, 60},    {42, 255, 190, 50},  {85, 90, 235, 110},
        {128, 60, 215, 235}, {170, 90, 110, 255}, {213, 220, 80, 240},
        {255, 255, 60, 60},
    };
    buildGradient(plasmaPalette, PlasmaPaletteSize, plasmaStops,
                  sizeof(plasmaStops) / sizeof(plasmaStops[0]));

    // Head end bright, tail end dark, so the snake reads as having direction.
    static const GradientStop snakeStops[] = {
        {0, 130, 250, 130},  {90, 60, 205, 95},
        {180, 30, 140, 70},  {255, 18, 85, 48},
    };
    buildGradient(snakeBodyPalette, SnakeBodyShades, snakeStops,
                  sizeof(snakeStops) / sizeof(snakeStops[0]));
}

}  // namespace

// ------------------------------------------------------------------- core 0

void setup()
{
    while (!panel.isReady()) delay(1);
}

void loop()
{
    // Nothing to do here: the panel refreshes itself and core 1 draws. This
    // core is yours.
    delay(1000);
}

// ------------------------------------------------------------------- core 1

void setup1()
{
    if (!panel.begin()) while (true) delay(1000);

    for (int i = 0; i < 256; ++i) {
        sineTable[i] = static_cast<int8_t>(
            lroundf(sinf(static_cast<float>(i) * 2.0f * PI / 256.0f) * 127.0f));
    }

    const uint32_t seed = rp2040.hwrand32();
    rngState = seed != 0 ? seed : 0x9e3779b9u;

    buildPalettes();

    sceneStartedMs = millis();
    nextFrameMs = sceneStartedMs;
    resetScene();
}

void loop1()
{
    const uint32_t now = millis();
    if (static_cast<int32_t>(now - nextFrameMs) < 0) {
        delay(1);
        return;
    }

    // Drift-free pacing, resynchronising after an overrun instead of trying to
    // catch up with a burst of frames.
    if (static_cast<int32_t>(now - nextFrameMs) > static_cast<int32_t>(FrameMs)) {
        nextFrameMs = now + FrameMs;
    } else {
        nextFrameMs += FrameMs;
    }

    if (now - sceneStartedMs >= SceneMs) {
        scene = static_cast<Scene>((static_cast<uint8_t>(scene) + 1) %
                                   static_cast<uint8_t>(Scene::Count));
        sceneStartedMs = now;
        resetScene();
    }
    const uint32_t elapsed = now - sceneStartedMs;

    renderScene(now);
    drawTitle(elapsed);
    applyDissolve(dissolveThreshold(elapsed));
    panel.show();
}
