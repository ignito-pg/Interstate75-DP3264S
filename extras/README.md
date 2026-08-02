# Extras

`DMD_STM32-2e0ec2a5-interstate75-dp3264s.patch` is the complete derivative
patch against DMD_STM32 revision
`2e0ec2a5d4a2f2c8899b21b561b9802ae6fae7f9` (release 1.2.11).

It is generated from the exact four upstream files shipped in `src/`, including
the continuous-DCLK DMA changes.

Apply it only to the stated upstream revision:

```sh
git checkout 2e0ec2a5d4a2f2c8899b21b561b9802ae6fae7f9
git apply DMD_STM32-2e0ec2a5-interstate75-dp3264s.patch
```

`pio/i75_timing.pio` contains source for the modified W12 and hardware-mux PIO
programs. `verify-ram.sh` checks that the timing-critical functions in a linked
Arduino ELF reside at `0x2000xxxx` in SRAM.
