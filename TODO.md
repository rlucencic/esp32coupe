# esp32coupe roadmap

Proposed work in priority order. See [Development](README.md#development) for the current project.

1. **Measure the mode 3 frame budget.** Use the existing Pro-DOS mode 3
   workload and a scripted BASIC mode 1 control. Profile CPU, rendering and
   floppy time on the Tab5 and record frame-time tails and audio pacing. Check
   the same host screenshots and disk results after any optimization.

2. **Add SAA1099 envelope coverage.** Start in `components/coupe/sound.c` with
   host register sequences for envelope shape, clock source and left/right
   behavior. Compare recorded PCM against a reference and preserve existing
   tone, noise and beeper output for sequences with envelopes disabled.

3. **Complete the board and floppy checks.** Boot the MaTouch at both RAM
   settings and test physical keyboard and audible stereo on supported
   hardware. In `components/coupe/host`, add Read Track checks for raw 800 KiB,
   raw 720 KiB and skewed EDSK media, including ID order, gaps and CRC marks.
