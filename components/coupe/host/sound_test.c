/*
 * sound_test.c: SAA1099 envelope generator unit tests (envelope disabled
 * compatibility, single decay, repetitive attack, 3-bit resolution, right-
 * channel inversion, and channel 1/4 internal clocking).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coupe.h"
#include "sound.h"

static int s_checks, s_failed;

static void check(bool ok, const char *name)
{
    s_checks++;
    if (!ok) {
        s_failed++;
        fprintf(stderr, "FAIL: %s\n", name);
    }
}

static void wr(uint8_t reg, uint8_t val)
{
    coupe_sound_select(reg);
    coupe_sound_write(val);
}

static int16_t s_ring[COUPE_AUDIO_BUFFER_FRAMES * 2];
static int16_t s_pcm[4096 * 2];

static int render_frames(int n)
{
    int total = 0;
    for (int f = 0; f < n; f++) {
        coupe_sound_finish_frame();
        total += coupe_audio_render(s_pcm + total * 2, 4096 - total);
    }
    return total;
}

static int max_abs_chan(const int16_t *buf, int count, int ch)
{
    int m = 0;
    for (int i = 0; i < count; i++) {
        int v = abs(buf[2 * i + ch]);
        if (v > m) m = v;
    }
    return m;
}

int main(void)
{
    /* 1. Envelope disabled: pure tone on ch 2 has full amplitude (15 * 210 = 3150) */
    coupe_sound_reset(s_ring);
    wr(28, 1);          /* sound enable */
    wr(2, 0xFF);        /* ch 2 L=15, R=15 */
    wr(10, 0x80);       /* ch 2 freq */
    wr(17, 0x04);       /* ch 2 octave 4 */
    wr(20, 0x04);       /* ch 2 tone enable */
    wr(24, 0x00);       /* env 0 disabled */
    int n = render_frames(2);
    check(max_abs_chan(s_pcm, n, 0) == 3150 && max_abs_chan(s_pcm, n, 1) == 3150,
          "envelope disabled preserves exact tone amplitude 3150");

    /* 2. Single decay (shape 2 = 010 -> reg24 = 0x80 | 0x04) clocked by ch 1 */
    coupe_sound_reset(s_ring);
    wr(28, 1);
    wr(2, 0xFF);
    wr(9, 0xFF);        /* ch 1 fast clock */
    wr(10, 0x80);       /* ch 2 tone */
    wr(16, 0x50);       /* ch 1 octave 5 (fast envelope clock) */
    wr(17, 0x04);       /* ch 2 octave 4 */
    wr(20, 0x04);       /* ch 2 tone enable */
    wr(24, 0x84);       /* env 0 enable, shape 2 (single decay), 4-bit, internal clock */
    n = render_frames(3);
    int early = max_abs_chan(s_pcm, 100, 0);
    int late = max_abs_chan(s_pcm + (n - 100) * 2, 100, 0);
    check(early >= 2500 && late == 0, "single decay starts high and holds at 0");

    /* 3. Right-channel inversion (bit 0 = 1) with shape 0 (constant 0 -> L=0, R=15) */
    coupe_sound_reset(s_ring);
    wr(28, 1);
    wr(2, 0xFF);
    wr(10, 0x80);
    wr(17, 0x04);
    wr(20, 0x04);
    wr(24, 0x81);       /* env 0 enable, shape 0 (const 0), right inverted -> L=0, R=15 */
    n = render_frames(2);
    check(max_abs_chan(s_pcm, n, 0) == 0 && max_abs_chan(s_pcm, n, 1) == 3150,
          "right-channel inversion gives L=0, R=3150 on shape 0");

    /* 4. 3-bit resolution (bit 4 = 1) with shape 1 (const max -> 14 * 210 = 2940) */
    coupe_sound_reset(s_ring);
    wr(28, 1);
    wr(2, 0xFF);
    wr(10, 0x80);
    wr(17, 0x04);
    wr(20, 0x04);
    wr(24, 0x92);       /* env 0 enable, 3-bit (0x10), shape 1 (const max = 14) */
    n = render_frames(2);
    check(max_abs_chan(s_pcm, n, 0) == 2940, "3-bit resolution masks LSB (max level 14 -> 2940)");

    /* 5. Repetitive attack (shape 7 = 111) on env 1 / ch 5 stays active in late frames */
    coupe_sound_reset(s_ring);
    wr(28, 1);
    wr(5, 0xFF);
    wr(12, 0xFF);       /* ch 4 clock */
    wr(13, 0x80);       /* ch 5 tone */
    wr(18, 0x45);       /* ch 4 octave 5, ch 5 octave 4 */
    wr(20, 0x20);       /* ch 5 tone enable */
    wr(25, 0x8E);       /* env 1 enable, shape 7 (repetitive attack) */
    n = render_frames(4);
    check(max_abs_chan(s_pcm + (n - 200) * 2, 200, 0) > 0, "repetitive attack on env 1/ch 5 keeps cycling");

    printf("sound_test  %d checks, %d failed\n", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
