/* SAA1099 stereo tone/noise mixer and the ASIC beeper. */
#include "coupe.h"
#include "coupe_lock.h"
#include "sound.h"

#include <string.h>

enum {
    FRAME_SAMPLES = COUPE_AUDIO_HZ / COUPE_HZ,
    FRAME_CYCLES = 312 * 384,
};

static int16_t *ring;
static unsigned read_at, queued;
static coupe_lock_t guard = COUPE_LOCK_INIT;
static int16_t frame[FRAME_SAMPLES * 2];
static int cursor;
static bool beep;
static uint8_t address, registers[32];
static unsigned tone_phase[6], tone_step[6];
static unsigned noise_phase[2], noise_state[2];
static uint8_t env_step[2];
static bool env_done[2];

static unsigned phase_step(unsigned numerator, unsigned divider)
{
    return ((uint64_t)numerator << 16) / (divider * COUPE_AUDIO_HZ);
}

static void update_pitch(void)
{
    for (unsigned i = 0; i < 6; i++) {
        unsigned octave = (registers[16 + i / 2] >> (4 * (i % 2))) & 7;
        tone_step[i] = phase_step(15625u << octave, 511 - registers[8 + i]);
    }
}

void coupe_sound_reset(int16_t *samples)
{
    cursor = 0;
    beep = false;
    address = 0;
    memset(registers, 0, sizeof(registers));
    memset(tone_phase, 0, sizeof(tone_phase));
    memset(noise_phase, 0, sizeof(noise_phase));
    memset(env_step, 0, sizeof(env_step));
    memset(env_done, 0, sizeof(env_done));
    noise_state[0] = noise_state[1] = 1;
    update_pitch();
    coupe_lock(&guard);
    ring = samples;
    read_at = queued = 0;
    coupe_unlock(&guard);
}

void coupe_get_sound(coupe_sound_status_t *status)
{
    status->enabled = registers[28] & 1;
    for (unsigned i = 0; i < 6; i++) {
        unsigned octave = (registers[16 + i / 2] >> (4 * (i % 2))) & 7;
        status->amplitude[i] = registers[i];
        status->hz[i] = (15625u << octave) / (511 - registers[8 + i]);
    }
    status->tones = registers[20] & 63;
    status->noises = registers[21] & 63;
    status->beeper = beep;
}

void coupe_sound_beeper(bool level)
{
    beep = level;
}

void coupe_sound_select(uint8_t value)
{
    address = value & 31;
}

void coupe_sound_write(uint8_t value)
{
    registers[address] = value;
    if ((address >= 8 && address <= 13) || (address >= 16 && address <= 18)) {
        update_pitch();
    } else if (address == 24 || address == 25) {
        unsigned e = address - 24;
        env_step[e] = 0;
        env_done[e] = false;
    } else if (address == 28 && (value & 2)) {
        memset(tone_phase, 0, sizeof(tone_phase));
        memset(noise_phase, 0, sizeof(noise_phase));
        memset(env_step, 0, sizeof(env_step));
        memset(env_done, 0, sizeof(env_done));
    }
}

static void env_clock(unsigned e)
{
    uint8_t ctrl = registers[24 + e];
    if (!(ctrl & 0x80) || env_done[e]) {
        return;
    }
    unsigned shape = (ctrl >> 1) & 7;
    unsigned inc = (ctrl & 0x10) ? 2 : 1;   /* bit 4: 3-bit (8 steps) vs 4-bit (16 steps) */
    unsigned limit = (shape == 4 || shape == 5) ? 32 : 16;
    if (shape <= 1) {
        env_done[e] = true;
        return;
    }
    unsigned next = env_step[e] + inc;
    if (next >= limit) {
        if (shape & 1) {                    /* repetitive: 3, 5, 7 */
            env_step[e] = 0;
        } else {                            /* single-shot: 2, 4, 6 -> hold at 0 */
            env_step[e] = (uint8_t)(limit - inc);
            env_done[e] = true;
        }
    } else {
        env_step[e] = (uint8_t)next;
    }
}

static unsigned env_level(unsigned e, bool right)
{
    uint8_t ctrl = registers[24 + e];
    unsigned shape = (ctrl >> 1) & 7;
    unsigned mask = (ctrl & 0x10) ? 0x0E : 0x0F;
    unsigned v = 0;
    if (env_done[e] && !(shape & 1) && shape >= 2) {
        v = 0;
    } else {
        switch (shape) {
        case 0: v = 0; break;
        case 1: v = 15; break;
        case 2: case 3: v = 15 - (env_step[e] & 15); break;
        case 4: case 5: v = env_step[e] < 16 ? env_step[e] : (31 - env_step[e]); break;
        case 6: case 7: v = env_step[e] & 15; break;
        }
    }
    v &= mask;
    if (right && (ctrl & 1)) {
        v = (mask - v) & mask;
    }
    return v;
}

static void sample(int16_t *out)
{
    int left = beep ? 1800 : 0;
    int right = left;
    if ((registers[28] & 3) == 1) {
        static const unsigned noise_frequency[] = {31250, 15625, 7812};
        for (unsigned i = 0; i < 2; i++) {
            unsigned selector = (registers[22] >> (4 * i)) & 3;
            unsigned step = selector == 3 ? tone_step[i * 3] : noise_frequency[selector] * 65536u / COUPE_AUDIO_HZ;
            noise_phase[i] += step;
            if (noise_phase[i] >= 65536) {
                noise_phase[i] -= 65536;
                unsigned feedback = (noise_state[i] ^ (noise_state[i] >> 3)) & 1;
                noise_state[i] = (noise_state[i] >> 1) | (feedback << 17);
            }
        }
        for (unsigned i = 0; i < 6; i++) {
            unsigned mask = 1u << i;
            bool tone = (registers[20] & mask) != 0;
            bool noise = (registers[21] & mask) != 0;
            unsigned next_phase = tone_phase[i] + tone_step[i];
            if (next_phase >= 65536) {
                /* Channel 1 clocks envelope 0; channel 4 clocks envelope 1 (when internal clock, bit 5 = 0). */
                if (i == 1 && !(registers[24] & 0x20)) {
                    env_clock(0);
                } else if (i == 4 && !(registers[25] & 0x20)) {
                    env_clock(1);
                }
            }
            tone_phase[i] = next_phase & 0xffff;
            if (tone || noise) {
                bool high = (!tone || (tone_phase[i] & 0x8000)) &&
                            (!noise || (noise_state[i / 3] & 1));
                int level = high ? 210 : -210;
                unsigned al = registers[i] & 15;
                unsigned ar = registers[i] >> 4;
                if ((i == 2 && (registers[24] & 0x80)) || (i == 5 && (registers[25] & 0x80))) {
                    unsigned e = i == 2 ? 0 : 1;
                    al = (al * env_level(e, false)) / 15;
                    ar = (ar * env_level(e, true)) / 15;
                }
                left += level * (int)al;
                right += level * (int)ar;
            }
        }
    }
    out[0] = left;
    out[1] = right;
}

void coupe_sound_advance(int cycle)
{
    if (!ring) {
        return;
    }
    unsigned until = cycle <= 0 ? 0 : cycle >= FRAME_CYCLES ? FRAME_SAMPLES :
                     ((unsigned)cycle * FRAME_SAMPLES + FRAME_CYCLES - 1) / FRAME_CYCLES;
    while ((unsigned)cursor < until) {
        sample(&frame[2 * cursor]);
        cursor++;
    }
}

void coupe_sound_finish_frame(void)
{
    if (!ring) {
        return;
    }
    coupe_sound_advance(FRAME_CYCLES);
    coupe_lock(&guard);
    unsigned free_frames = COUPE_AUDIO_BUFFER_FRAMES - queued;
    if (free_frames < FRAME_SAMPLES) {
        unsigned drop = FRAME_SAMPLES - free_frames;
        read_at = (read_at + drop) % COUPE_AUDIO_BUFFER_FRAMES;
        queued -= drop;
    }
    unsigned write_at = (read_at + queued) % COUPE_AUDIO_BUFFER_FRAMES;
    unsigned first = COUPE_AUDIO_BUFFER_FRAMES - write_at;
    if (first > FRAME_SAMPLES) {
        first = FRAME_SAMPLES;
    }
    memcpy(ring + 2 * write_at, frame, first * 2 * sizeof(*frame));
    memcpy(ring, frame + 2 * first, (FRAME_SAMPLES - first) * 2 * sizeof(*frame));
    queued += FRAME_SAMPLES;
    coupe_unlock(&guard);
    cursor = 0;
}

int coupe_audio_render(int16_t *out, int max_frames)
{
    if (max_frames <= 0) {
        return 0;
    }
    coupe_lock(&guard);
    unsigned count = queued < (unsigned)max_frames ? queued : (unsigned)max_frames;
    if (count) {
        unsigned first = COUPE_AUDIO_BUFFER_FRAMES - read_at;
        if (first > count) {
            first = count;
        }
        memcpy(out, ring + 2 * read_at, first * 2 * sizeof(*out));
        memcpy(out + 2 * first, ring, (count - first) * 2 * sizeof(*out));
        read_at = (read_at + count) % COUPE_AUDIO_BUFFER_FRAMES;
        queued -= count;
    }
    coupe_unlock(&guard);
    return count;
}
