# esp32coupe roadmap

Proposed work in priority order. See [Development](README.md#development) for the current project.

1. **Measure the mode 3 frame budget.** Use the existing Pro-DOS mode 3
   workload and a scripted BASIC mode 1 control. Profile CPU, rendering and
   floppy time on the Tab5 and record frame-time tails and audio pacing. Check
   the same host screenshots and disk results after any optimization.

2. **Add SAA1099 envelope coverage.** Done (2026-12-20, host): implemented
   both SAA1099 envelope generators (`registers[24..25]`: shapes 0–7, 3/4-bit
   resolution, right-channel inversion, channel 1/4 internal clock) in
   `components/coupe/sound.c` and verified with `host/sound_test.c` (5/5
   checks, preserving exact output when envelopes are disabled).

3. **Complete the board and floppy checks.** Host Read Track checks done
   (2026-12-20): added `components/coupe/host/floppy_test.c` (9/9 checks:
   raw 800 KiB MGT, raw 720 KiB Pro-DOS, and skewed EDSK verifying ID order,
   gaps, `0xFB`/`0xF8` marks, and CRC-16). Left: boot the MaTouch at both
   RAM settings and test physical keyboard and audible stereo on supported
   hardware.
