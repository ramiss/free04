/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Plays the motion chip for mods/au_gyro on a PC: iccsim <memory file> <kernel log>. One turn about the third axis in 4 s, by
 * CLOCK_BOOTTIME, and every 200th message comes and goes unseen, so whoever gets an orientation can tell exactly from when it is. */
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define Q 0x3e90
#define BUF 0x1ac00
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static int64_t chip_us(void) {
#ifdef __aarch64__
    uint64_t v, f; __asm__ volatile("isb; mrs %0, cntvct_el0; mrs %1, cntfrq_el0" : "=r"(v), "=r"(f)); return (int64_t)(v / f * 1000000 + v % f * 1000000 / f);
#else
    return us();
#endif
}
static void w32(uint8_t *p, uint32_t v) { __atomic_store_n((uint32_t *)p, v, __ATOMIC_RELEASE); }
int main(int c, char **v) {
    if (c < 3) return 2;
    int fd = open(v[1], O_RDWR | O_CREAT | O_TRUNC, 0600); if (fd < 0 || ftruncate(fd, 0x1f000)) return 1;
    uint8_t *m = mmap(NULL, 0x1f000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0), b[250]; if (m == MAP_FAILED) return 1;
    w32(m + Q, 0xdead | 64 << 16); w32(m + Q + 4, 0xffff0000u); FILE *f = fopen(v[2], "w"); if (!f) return 1;
    fprintf(f, "x\n[    1.0] icc: channel mcu0-ap0-3.0, channel config fffc0418(phy), queue head 0x1234(vir)/fffc3e90(phy)\ny\n"); fclose(f);
    for (uint32_t i = 0, frame = 100;; frame += i % 2) {
        int64_t t = us() / 5000 * 5000 + 5000; struct timespec s = { t / 1000000, t % 1000000 * 1000 }; clock_nanosleep(CLOCK_BOOTTIME, TIMER_ABSTIME, &s, NULL);
        memset(b, 0, sizeof b); b[0] = 0x55; b[1] = 250; b[2] = 4; b[9] = 2; b[10] = 0xf7; b[11] = 10; uint64_t began = (uint64_t)(chip_us() - us() + t - 25000); memcpy(b + 14, &began, 8);
        for (int k = 0; k < 10; k++) { double a = (double)((t - (9 - k) / 2 * 1000 - (k % 2 ? 0 : 1000)) % 8000000) / 4e6 * M_PI; float q[4] = { (float)cos(a), 0, 0, (float)sin(a) }; memcpy(b + 38 + 21 * k, &frame, 4); memcpy(b + 42 + 21 * k, q, 16); }
        uint16_t r = 0x3692; for (int k = 0; k < 248; k++) { r ^= b[k]; for (int j = 0; j < 8; j++) r = r & 1 ? r >> 1 ^ 0x8408 : r >> 1; } memcpy(b + 248, &r, 2);
        memcpy(m + BUF, b, sizeof b); uint8_t *slot = m + Q + 16 + 24 * i; w32(slot + 8, 0x5ffdac00); w32(slot + 16, 250); i = (i + 1) % 64; static int turn; if (++turn % 200 == 199) continue; w32(m + Q + 4, i | (~i & 0xffff) << 16);
    }
}
