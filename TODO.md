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

3. **Complete the board and floppy checks.** Boot the MaTouch at both RAM
   settings and test physical keyboard and audible stereo on supported
   hardware. In `components/coupe/host`, add Read Track checks for raw 800 KiB,
   raw 720 KiB and skewed EDSK media, including ID order, gaps and CRC marks.
