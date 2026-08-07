# Extras

`pio/dp3264s_i75.pio` is the source for the backend PIO programs.

- `verify-pio.sh` compares its generated instruction arrays with
  `src/dp3264s_i75.pio.h`.
- `verify-ram.sh path/to/sketch.ino.elf` checks timing-critical backend symbols
  are linked in SRAM.
