/*
 * floppy_test.c: SAM Coupé WD1772 Read Track host checks for raw 800 KiB
 * (MGT), raw 720 KiB (Pro-DOS), and skewed EDSK media — verifying sector
 * ID order, gap bytes, address/data marks (0xFE/0xFB/0xF8), and CRC-16.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coupe.h"
#include "floppy.h"

static int s_checks, s_failed;

static void check(bool ok, const char *name)
{
    s_checks++;
    if (!ok) {
        s_failed++;
        fprintf(stderr, "FAIL: %s\n", name);
    }
}

static uint16_t crc16(const uint8_t *buf, size_t n)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint16_t)buf[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static int read_track_bytes(uint8_t *out, int max_bytes)
{
    uint32_t clk = 1000;
    coupe_fdc_write(0, 0, 0xE0, clk); /* WD1772 Read Track */
    clk += 600;
    int n = 0;
    for (int guard = 0; guard < max_bytes + 100; guard++) {
        uint8_t st = coupe_fdc_read(0, 0, clk);
        if (st & 0x02) { /* DRQ */
            if (n < max_bytes) {
                out[n++] = coupe_fdc_read(0, 3, clk);
            }
            clk += 100;
        } else if (!(st & 0x01)) { /* not BUSY */
            break;
        } else {
            clk += 100;
        }
    }
    return n;
}

/* Parse sector IDs, marks, gaps, and CRCs out of a Read Track buffer */
static int parse_track(const uint8_t *buf, int len, uint8_t ids[16], uint8_t dams[16],
                       bool *id_crc_ok, bool *data_crc_ok)
{
    *id_crc_ok = true;
    *data_crc_ok = true;
    int count = 0;
    for (int i = 0; i + 10 < len && count < 16; i++) {
        if (buf[i] == 0xA1 && buf[i + 1] == 0xA1 && buf[i + 2] == 0xA1 && buf[i + 3] == 0xFE) {
            uint8_t r = buf[i + 6];
            uint8_t ncode = buf[i + 7];
            uint16_t got_crc = (uint16_t)((buf[i + 8] << 8) | buf[i + 9]);
            if (crc16(buf + i, 8) != got_crc) {
                *id_crc_ok = false;
            }
            ids[count] = r;
            /* Expect 22x 0x4E + 12x 0x00 + A1 A1 A1 FB/F8 */
            int d = i + 10 + 22 + 12;
            if (d + 4 + (128 << ncode) + 2 <= len &&
                buf[d] == 0xA1 && buf[d + 1] == 0xA1 && buf[d + 2] == 0xA1) {
                dams[count] = buf[d + 3];
                int sz = 128 << ncode;
                uint16_t dcrc = (uint16_t)((buf[d + 4 + sz] << 8) | buf[d + 4 + sz + 1]);
                if (crc16(buf + d, (size_t)(4 + sz)) != dcrc) {
                    *data_crc_ok = false;
                }
            }
            count++;
            i += 10;
        }
    }
    return count;
}

static void make_raw(const char *path, size_t bytes)
{
    uint8_t *buf = calloc(1, bytes);
    for (size_t i = 0; i < bytes; i += 512) {
        buf[i] = (uint8_t)((i / 512) & 0xFF);
    }
    FILE *f = fopen(path, "wb");
    fwrite(buf, 1, bytes, f);
    fclose(f);
    free(buf);
}

static void make_skewed_edsk(const char *path)
{
    /* Extended DSK: 1 track, 1 side, 4 skewed sectors (IDs 3, 7, 1, 5; sector 5 deleted) */
    uint8_t hdr[256];
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34);
    hdr[0x30] = 1; /* tracks */
    hdr[0x31] = 1; /* sides */
    hdr[0x34] = (256 + 4 * 512) / 256; /* track 0 size high byte */

    uint8_t trk[256];
    memset(trk, 0, sizeof(trk));
    memcpy(trk, "Track-Info\r\n", 12);
    trk[0x10] = 0; /* track 0 */
    trk[0x11] = 0; /* side 0 */
    trk[0x14] = 2; /* sector size 512 */
    trk[0x15] = 4; /* 4 sectors */
    const uint8_t order[4] = { 3, 7, 1, 5 };
    for (int i = 0; i < 4; i++) {
        uint8_t *e = trk + 0x18 + i * 8;
        e[0] = 0; e[1] = 0; e[2] = order[i]; e[3] = 2;
        e[5] = (i == 3) ? 0x40 : 0x00; /* sector 5 has deleted data mark (st2 bit 6) */
        e[6] = 0x00; e[7] = 0x02;      /* 512 bytes */
    }
    uint8_t sec[4 * 512];
    memset(sec, 0x5A, sizeof(sec));

    FILE *f = fopen(path, "wb");
    fwrite(hdr, 1, sizeof(hdr), f);
    fwrite(trk, 1, sizeof(trk), f);
    fwrite(sec, 1, sizeof(sec), f);
    fclose(f);
}

int main(void)
{
    static uint8_t raw_trk[8192];
    uint8_t ids[16], dams[16];
    bool id_crc = false, data_crc = false;

    /* 1. Raw 800 KiB (MGT: 10 sectors/track, IDs 1..10) */
    make_raw("/tmp/coupe_800k.mgt", 819200);
    coupe_fdc_reset();
    check(coupe_disk_insert(0, "/tmp/coupe_800k.mgt"), "insert raw 800 KiB MGT");
    int len = read_track_bytes(raw_trk, sizeof(raw_trk));
    check(len == 6250 && raw_trk[0] == 0x4E && raw_trk[59] == 0x4E && raw_trk[60] == 0x00,
          "800 KiB Read Track length 6250 and leading 60x 0x4E gap");
    int n = parse_track(raw_trk, len, ids, dams, &id_crc, &data_crc);
    bool ord10 = (n == 10);
    for (int i = 0; i < 10 && ord10; i++) {
        if (ids[i] != (uint8_t)(i + 1) || dams[i] != 0xFB) ord10 = false;
    }
    check(ord10 && id_crc && data_crc, "800 KiB MGT: 10 sectors IDs 1..10, 0xFB marks, valid CRCs");
    coupe_disk_eject(0);
    remove("/tmp/coupe_800k.mgt");

    /* 2. Raw 720 KiB (Pro-DOS: 9 sectors/track, IDs 1..9) */
    make_raw("/tmp/coupe_720k.dsk", 737280);
    coupe_fdc_reset();
    check(coupe_disk_insert(0, "/tmp/coupe_720k.dsk"), "insert raw 720 KiB Pro-DOS");
    len = read_track_bytes(raw_trk, sizeof(raw_trk));
    n = parse_track(raw_trk, len, ids, dams, &id_crc, &data_crc);
    bool ord9 = (n == 9);
    for (int i = 0; i < 9 && ord9; i++) {
        if (ids[i] != (uint8_t)(i + 1) || dams[i] != 0xFB) ord9 = false;
    }
    check(ord9 && id_crc && data_crc, "720 KiB Pro-DOS: 9 sectors IDs 1..9, 0xFB marks, valid CRCs");
    coupe_disk_eject(0);
    remove("/tmp/coupe_720k.dsk");

    /* 3. Skewed EDSK (IDs 3, 7, 1, 5 with deleted data mark 0xF8 on sector 5) */
    make_skewed_edsk("/tmp/coupe_skew.dsk");
    coupe_fdc_reset();
    check(coupe_disk_insert(0, "/tmp/coupe_skew.dsk"), "insert skewed EDSK");
    len = read_track_bytes(raw_trk, sizeof(raw_trk));
    n = parse_track(raw_trk, len, ids, dams, &id_crc, &data_crc);
    check(n == 4 && ids[0] == 3 && ids[1] == 7 && ids[2] == 1 && ids[3] == 5,
          "skewed EDSK preserves physical ID order [3, 7, 1, 5]");
    check(dams[0] == 0xFB && dams[1] == 0xFB && dams[2] == 0xFB && dams[3] == 0xF8,
          "skewed EDSK preserves deleted data mark 0xF8 on sector 5");
    check(id_crc && data_crc, "skewed EDSK ID and data CRCs valid");
    coupe_disk_eject(0);
    remove("/tmp/coupe_skew.dsk");

    printf("floppy_test  %d checks, %d failed\n", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
