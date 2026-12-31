/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Bench test: what gyrotap.c copied. read <file> <seconds>: one line every 5 s, and whole messages now and then. */
#include "gyrotap.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
int main(int c, char **v) {
    if (c < 3) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0); int f = open(v[1], O_RDONLY); tap_ring *r = mmap(NULL, sizeof *r, PROT_READ, MAP_SHARED, f, 0); if (r == MAP_FAILED) return 1;
    uint32_t seen = 0; int64_t end = us() + atoll(v[2]) * 1000000, last = 0, next = us() + 5000000, late_sum = 0, lost = 0; int k = 0, turn = 0, was = -1; long long gmin = 1 << 30, gmax = 0, seen_after = 0, smp = 0;
    while (us() < end) {
        uint32_t n = __atomic_load_n(&r->n, __ATOMIC_ACQUIRE); if (n - seen > TAP_SLOTS / 2) { lost += n - seen; seen = n; }
        for (; seen != n; seen++) {
            static tap_slot s; memcpy(&s, &r->s[seen % TAP_SLOTS], sizeof s); if (s.len > TAP_LEN || s.len < 27) continue;
            int num = s.d[0] | s.d[1] << 8; uint64_t vt; memcpy(&vt, s.d + 3, 8);
            if (last) { long long g = s.at - last; if (g < gmin) gmin = g; if (g > gmax) gmax = g; }
            last = s.at; smp += num; long long a = us() - s.at; if (a > seen_after) seen_after = a;
            if (k++ == 0 && turn % 4 == 0) for (int j = 0; j < 1; j++) { printf("raw at %lld len %u num %d pos %d vsync %llu ", (long long)s.at, s.len, num, s.d[2], (unsigned long long)vt); for (uint32_t i = 11; i < s.len && i < 290; i++) printf("%02x", s.d[i]); puts(""); }
            if (s.len >= 48) { float q[4]; uint32_t fr; int o = 27 + 21 * (num > 0 && 27 + 21 * num <= (int)s.len ? num - 1 : 0); memcpy(&fr, s.d + o, 4); memcpy(q, s.d + o + 4, 16); if (us() >= next) printf("   newest: frame %u pos %d  %.4f %.4f %.4f %.4f\n", fr, s.d[o + 20], q[0], q[1], q[2], q[3]); }
        }
        if (us() >= next) {
            time_t t = time(NULL); char h[12]; strftime(h, sizeof h, "%H:%M:%S", localtime(&t));
            if (k || was) printf("%s clients %u: %d messages, %lld samples in 5 s, gap %lld to %lld us, read after %lld us at most, missed %lld\n", h, r->clients, k, smp, k > 1 ? gmin : 0, gmax, seen_after, (long long)lost);
            was = k; k = 0; smp = 0; gmin = 1 << 30; gmax = seen_after = 0; last = 0; next += 5000000; turn++;
        }
        usleep(500);
    }
    (void)late_sum; return 0;
}
