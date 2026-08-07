# Contributing

Keep changes focused on the supported Interstate 75 W (RP2350) and 128×64
DP3264S panel configuration.

Preserve core-1 ownership of panel drawing and uploads. Keep the panel PIO,
DMA and interrupt resources exclusive to the library.

Run the relevant example builds and `tests/run-frame-encoder-tests.sh`.
PIO and timing changes must also pass `.github/workflows/compile.yml`.
