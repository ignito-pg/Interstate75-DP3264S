# Extras

`DMD_STM32-2e0ec2a5-interstate75-dp3264s.patch` preserves the historical
derivative patch against DMD_STM32 revision
`2e0ec2a5d4a2f2c8899b21b561b9802ae6fae7f9` (release 1.2.11).

It records the continuous-DCLK DMA work from which the standalone backend was
extracted. The patched upstream files are no longer shipped or compiled by the
library.

Apply it only to the stated upstream revision:

```sh
git checkout 2e0ec2a5d4a2f2c8899b21b561b9802ae6fae7f9
git apply DMD_STM32-2e0ec2a5-interstate75-dp3264s.patch
```

`pio/dp3264s_i75.pio` is the canonical source for all four PIO programs used by
the backend. `verify-pio.sh` checks the committed instruction arrays against
that source. `verify-ram.sh` checks that the timing-critical functions in a
linked Arduino ELF reside at `0x2000xxxx` in SRAM.
