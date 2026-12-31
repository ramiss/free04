/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Bench test: looks at the messages from the motion chip in the memory it shares with Linux (icc channel mcu0-ap0-3.0). Only reads.
 *   iccmem snap <queue>        header, slots and the start of each message
 *   iccmem watch <queue> <s>   follows the write counter and lists what arrives
 *   iccmem rec <queue> <s> <out> <log>   writes each message with the time it was seen, and when the chip's log <log> grew: see delay.py
 *   iccmem live <queue> <s> <out>   waits until USB is unplugged (30 minutes at most), then keeps <s> seconds of short records: see live.py
 * <queue> is the "queue head ...(phy)" of the kernel log. Queue: u16 0xdead, u16 slots, u32 write, u32 read (index, and its complement
 * in the upper half), slots of 24 bytes from byte 16. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define S0 0xfffc0000u
#define SN 0x1f000u
#define D0 0x7e200000u
#define DN 0x200000u
static volatile uint32_t *S, *D;
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
/* whole words only: this memory is not cached and does not take crooked addresses */
static int get(uint32_t a, void *o, uint32_t n) {
    volatile uint32_t *m; uint32_t b, z; if (a >= S0 && a - S0 < SN) m = S, b = S0, z = SN; else if (D && a >= D0 && a - D0 < DN) m = D, b = D0, z = DN; else return -1;
    a -= b; if (n > z - a) return -1;
    for (uint32_t i = 0; i < n; ) { uint32_t w = m[(a + i) / 4], k = (a + i) % 4, c = 4 - k < n - i ? 4 - k : n - i; memcpy((char *)o + i, (char *)&w + k, c); i += c; }
    return 0;
}
static uint32_t rd(uint32_t a) { uint32_t w = 0; get(a, &w, 4); return w; }
static void hex(const uint8_t *b, int n) { for (int i = 0; i < n; i++) printf("%02x", b[i]); }
static uint64_t ticks(void) { uint64_t v; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v)); return v; }
/* one record: kind 1 = message, 2 = log grew (x = its new size) */
typedef struct { uint32_t kind, len; uint64_t ticks; int64_t us; uint64_t x; uint8_t d[1024]; } rec_t;
static int rec(uint32_t q, uint32_t n, int s, const char *out, const char *log) {
    static rec_t r; uint64_t hz; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz)); FILE *o = fopen(out, "wb"); int g = open(log, O_RDONLY | O_CLOEXEC), k = 0, odd = 0, late = 0; struct stat z; if (!o || g < 0 || fstat(g, &z)) { perror("file"); return 1; }
    off_t size = z.st_size; uint32_t w = rd(q + 4) & 0xffff; int64_t t0 = us(), worst = 0, last = t0, t; if (s > 28) s = 28;
    while ((t = us()) - t0 < s * 1000000LL) {
        if (t - last > worst) worst = t - last;
        last = t; uint32_t x = rd(q + 4); if ((x & 0xffff) != (~x >> 16) || (x & 0xffff) >= n) { odd++; continue; }
        x &= 0xffff;
        if (x != w) {
            uint8_t d[24]; uint32_t a, l; r.kind = 1; r.ticks = ticks(); r.us = t; r.x = (x + n - w) % n; get(q + 16 + (x + n - 1) % n * 24, d, 24); memcpy(&a, d + 8, 4); memcpy(&l, d + 16, 4);
            a += 0xa0000000u; r.len = l > 1024 ? 1024 : l; if (get(a, r.d, r.len)) r.len = 0;
            if ((rd(q + 4) & 0xffff) != x) late++;
            w = x; k++; fwrite(&r, 32 + r.len, 1, o);
        }
        if (!fstat(g, &z) && z.st_size != size) { size = z.st_size; r.kind = 2; r.len = 0; r.ticks = ticks(); r.us = us(); r.x = (uint64_t)size; fwrite(&r, 32, 1, o); }
        usleep(300);
    }
    fclose(o); struct rusage u; getrusage(RUSAGE_SELF, &u);
    printf("%d messages in %d s, %d odd reads, %d replaced while copying, longest pause of ours %lld us, clock %llu Hz, processor %ld ms\n", k, s, odd, late, (long long)worst, (unsigned long long)hz, (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000); return 0;
}
static int plugged(void) { char b[32] = ""; int f = open("/sys/class/android_usb/android0/state", O_RDONLY | O_CLOEXEC); if (f < 0) return -1; int n = (int)read(f, b, 31); close(f); return n > 0 ? !strncasecmp(b, "configured", 10) : -1; }
static int good(const uint8_t *p, uint32_t n) {
    uint16_t c = 0x3692; if (n < 13 || p[0] != 0x55) return 0;
    for (uint32_t i = 0; i < n - 2; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0x8408 : c >> 1; }
    return c == (p[n - 2] | p[n - 1] << 8);
}
/* 48 bytes: seen at (ticks), step of the write counter, length, message number, samples, sample position, good; frame's time and number; last sample */
typedef struct __attribute__((packed)) { uint64_t ticks; uint8_t step; uint16_t len, seq, n; uint8_t pos, good; uint64_t vsync; uint32_t frame; float q[4]; uint8_t spare[3]; } short_t;
static int live(uint32_t q, uint32_t n, int s, const char *out, int wait) {
    uint8_t p[2048], d[24]; int64_t t, end = us() + 1800 * 1000000LL, seen = 0, gap = 0; while (wait && plugged() != 0) { if (us() > end) { puts("USB was not unplugged: stop"); return 0; } sleep(1); }
    FILE *o = fopen(out, "wb"); if (!o) { perror("file"); return 1; }
    static char buf[1 << 16]; setvbuf(o, buf, _IOFBF, sizeof buf); int k = 0, bad = 0, lost = 0; uint32_t w = rd(q + 4) & 0xffff; int64_t t0 = us(); printf("started\n");
    while ((t = us()) - t0 < s * 1000000LL) {
        uint32_t x = rd(q + 4); if ((x & 0xffff) != (~x >> 16) || (x & 0xffff) >= n) continue;
        x &= 0xffff; if (x == w) { usleep(200); continue; }
        short_t r = { .ticks = ticks(), .step = (uint8_t)((x + n - w) % n) }; uint32_t a, l; get(q + 16 + (x + n - 1) % n * 24, d, 24); memcpy(&a, d + 8, 4); memcpy(&l, d + 16, 4); w = x; if (l > sizeof p || get(a + 0xa0000000u, p, l)) l = 0;
        r.len = (uint16_t)l; r.good = (uint8_t)good(p, l); lost += r.step - 1; bad += !r.good; k++;
        if (r.good && l > 40 && p[9] == 2 && p[10] == 0xf7) { memcpy(&r.seq, p + 6, 2); memcpy(&r.n, p + 11, 2); r.pos = p[13]; memcpy(&r.vsync, p + 14, 8); uint32_t z = (l - 40) / (r.n ? r.n : 1); if (r.n && z >= 21) { memcpy(&r.frame, p + 38 + z * (r.n - 1), 4); memcpy(r.q, p + 42 + z * (r.n - 1), 16); } }
        fwrite(&r, sizeof r, 1, o); gap = seen && r.step == 1 ? (gap && gap < t - seen ? (gap * 15 + t - seen) / 16 : t - seen) : 0; seen = t;
        usleep(gap > 1000 && gap < 20000 ? (useconds_t)(gap * 7 / 10) : 200);       /* sleep through most of the time to the next one */
    }
    fclose(o); struct rusage u; getrusage(RUSAGE_SELF, &u); printf("%d messages in %d s, %d not seen, %d damaged, processor %ld ms\n", k, s, lost, bad, (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000); return 0;
}
static int64_t A[40000];
int main(int c, char **v) {
    if (c < 3) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0); uint32_t q = (uint32_t)strtoul(v[2], NULL, 16); int f = open("/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC); if (f < 0) { perror("/dev/mem"); return 1; }
    S = mmap64(NULL, SN, PROT_READ, MAP_SHARED, f, S0); D = mmap64(NULL, DN, PROT_READ, MAP_SHARED, f, D0); if (S == MAP_FAILED) { perror("map"); return 1; } if (D == MAP_FAILED) D = NULL;      /* the standard O4 refuses the second window, which only searches need */
    uint32_t h = rd(q), n = h >> 16; printf("queue %08x: magic %04x, %u slots, write %08x, read %08x\n", q, h & 0xffff, n, rd(q + 4), rd(q + 8));
    if ((h & 0xffff) != 0xdead || n < 2 || n > 512) { puts("not a queue: stop"); return 1; }
    uint8_t d[24], b[2048];
    if (!strcmp(v[1], "rec") && c == 6) return rec(q, n, atoi(v[3]), v[4], v[5]);
    if ((!strcmp(v[1], "live") || !strcmp(v[1], "now")) && c == 5) return live(q, n, atoi(v[3]), v[4], v[1][0] == 'l');
    if (!strcmp(v[1], "snap")) for (uint32_t i = 0; i < n; i++) {
        get(q + 16 + i * 24, d, 24); printf("%3u ", i); hex(d, 24); uint32_t w[6]; memcpy(w, d, 24);
        for (int j = 0; j < 6; j++) for (int m = 0; m < 3; m++) { uint32_t a = w[j] + (m == 1 ? 0xa0000000u : m == 2 ? 0x60000000u : 0); if (w[j] && !get(a, b, 48)) { printf(" [%d:%08x] ", j, a); hex(b, 48); m = 3; } }
        puts("");
    } else if (c > 3) {
        int k = 0, s = atoi(v[3]), lost = 0; uint32_t w = rd(q + 4) & 0xffff; int64_t t0 = us(), t; if (s > 25) s = 25;
        while ((t = us()) - t0 < s * 1000000LL) {
            uint32_t x = rd(q + 4); if ((x & 0xffff) != (~x >> 16) || (x & 0xffff) >= n) { lost++; continue; }
            for (x &= 0xffff; w != x; w = (w + 1) % n) { get(q + 16 + w * 24, d, 24); if (k < 40000) { A[k] = t; if (k < 60) { printf("%lld slot %u ", (long long)(t - t0), w); hex(d, 24); puts(""); } k++; } }
            usleep(200);
        }
        struct rusage r; getrusage(RUSAGE_SELF, &r); printf("%d messages in %d s, %d odd reads, processor %ld ms\n", k, s, lost, (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000 + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1000);
    }
    return 0;
}
