# Contributing

This driver is timing-sensitive and hardware-specific. Changes should remain
small, preserve the invariants in `docs/ARCHITECTURE.md`, and include an Arduino
compile plus the SRAM symbol check.

Before opening a change:

1. Compile every example with warnings enabled.
2. Run `extras/verify-ram.sh` against the resulting ELF.
3. Test static single-pixel and checkerboard patterns, including row 63.
4. Test rapid high-contrast updates under WiFi/TLS load for at least 30 minutes.
5. Record `minimumRowIrqs`, `vsyncCycle`, mux wraps and row corrections.

Do not infer compatibility from resolution alone. Record the panel scan ratio,
PCB revision and visible driver IC markings with every hardware result.
