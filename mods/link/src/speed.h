/* SPDX-License-Identifier: AGPL-3.0-or-later
 * The speed test: how much delay and how much data the link has. Included by f4linkd.c, runs on its own thread
 * beside the normal traffic, whose delay is what the load steps are judged by. About 75 seconds. Every step has
 * fixed limits; a group ends at the first step the link does not carry, and everything ends when the normal
 * traffic gets no answers. What the radio offers the video (video.h) is noted with every step. Only with "speed=1" in link.conf, and only when the goggles ask. */
#include "f4probe.h"

static const struct { char g; int size, back, per_s; } STEPS[] = {     /* per_s 0: one after the other; -1: nothing, to compare with */
    { 'v', 0, 0, -1 },
    { 'd', 32, 16, 0 },    { 'd', 220, 16, 0 },   { 'd', 460, 16, 0 },    { 'd', 1000, 16, 0 },                                   /* delay by size */
    { 'b', 32, 220, 0 },   { 'b', 32, 460, 0 },   { 'b', 32, 900, 0 },                                                            /* goggles to O4 */
    { 'o', 1000, 0, 10 },  { 'o', 1000, 0, 25 },  { 'o', 1000, 0, 50 },   { 'o', 1000, 0, 100 }, { 'o', 1000, 0, 200 }, { 'o', 1000, 0, 400 },   /* O4 to goggles */
    { 'm', 64, 0, 100 },   { 'm', 64, 0, 250 },   { 'm', 64, 0, 500 },    { 'm', 64, 0, 1000 },                                   /* many small ones */
};
#define NSTEPS (int)(sizeof STEPS / sizeof *STEPS)
#ifdef SIM
#define STEP_MS(g) 300
#define REST_MS 60
#else
#define STEP_MS(g) ((g) == 'o' || (g) == 'v' ? 5000 : (g) == 'm' ? 3000 : 2000)     /* the load steps long enough for the video to react */
#define REST_MS 400
#endif
typedef struct { int n, lost; uint32_t us[2048]; } lat;                 /* round trips */
static pthread_mutex_t sm = PTHREAD_MUTEX_INITIALIZER; static lat S_bus; static char S_say[8][200]; static int S_h, S_n, S_run; static struct { int n, low; long long sum; } S_cap;
static uint32_t us32(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return (uint32_t)(t.tv_sec * 1000000ULL + t.tv_nsec / 1000); }
static void lat_add(lat *l, int ok, uint32_t us) { if (!ok) l->lost++; else if (l->n < 2048) l->us[l->n++] = us; }
static int by_us(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
/* tenths of a millisecond: average, 95 of 100 are faster, worst; % lost */
static void lat_sum(lat *l, int o[4]) {
    uint64_t s = 0; qsort(l->us, l->n, 4, by_us); for (int i = 0; i < l->n; i++) s += l->us[i];
    o[0] = l->n ? (int)(s / l->n / 100) : -1; o[1] = l->n ? (int)(l->us[(l->n - 1) * 95 / 100] / 100) : -1; o[2] = l->n ? (int)(l->us[l->n - 1] / 100) : -1; o[3] = l->n + l->lost ? 100 * l->lost / (l->n + l->lost) : 100;
}
/* the main thread logs it and sends it to the goggles */
static void tell(const char *f, ...) { va_list a; va_start(a, f); pthread_mutex_lock(&sm); if (S_n < 8) vsnprintf(S_say[(S_h + S_n++) % 8], 200, f, a); pthread_mutex_unlock(&sm); va_end(a); }
static int told(char *o) { pthread_mutex_lock(&sm); int n = S_n; if (n) { memcpy(o, S_say[S_h], 200); S_h = (S_h + 1) % 8; S_n--; } pthread_mutex_unlock(&sm); return n; }

static void *speed(void *arg) {
    static uint8_t d[F4B_MAX], a[1100]; static lat L; static unsigned step; (void)arg; int out = 0, back = 0, many = 0, quick = -1, top = 0, stop = 0; memset(d, 0xaa, sizeof d);
    if (!step) step = us32() & 0x3fff;
    for (int i = 0; i < NSTEPS && !stop && !quit; i++) {
        char g = STEPS[i].g; int size = STEPS[i].size, want = STEPS[i].back, per = STEPS[i].per_s, bad = 0, sent = 0, got = 0, late = 0, worst = 0, o[4], kbs = 0; step++;
        usleep(REST_MS * 1000); pthread_mutex_lock(&sm); S_bus.n = S_bus.lost = 0; S_cap = (__typeof__(S_cap)){ 0 }; pthread_mutex_unlock(&sm); L.n = L.lost = 0;
        uint32_t t0 = us32(), gone;
        while ((gone = us32() - t0) < STEP_MS(g) * 1000u && !quit) {
            if (per < 0) { usleep(20000); continue; }
            uint32_t t = us32();
            if (!per) {
                f4b_head(d, F4B_ECHO, step, want, sent, t); int r = bus_ask(d, size, a, sizeof a), ok = r == want + 1 && !a[0] && f4b_is(a + 1, r - 1) && f4b_r32(a + 9) == (uint32_t)sent;
                lat_add(&L, ok, us32() - t); sent++; got += ok; bad = ok ? 0 : bad + 1; if (bad >= 3) break;
                continue;
            }
            uint32_t due = (uint32_t)(sent * 1000000ULL / per); if (due > gone) { usleep(due - gone); continue; }
            f4b_head(d, F4B_FLOOD, step, 0, sent, t); if (bus_tell(d, size)) { if (++bad >= 10) break; } sent++;
            if (!(sent & 15)) { pthread_mutex_lock(&sm); int dead = S_bus.lost >= 3 && S_bus.lost > S_bus.n; pthread_mutex_unlock(&sm); if (dead) break; }
        }
        if (per < 0) { pthread_mutex_lock(&sm); L = S_bus; pthread_mutex_unlock(&sm); lat_sum(&L, o); }
        else if (per) {
            usleep(150000); f4b_head(d, F4B_REPORT, step, 0, 0, us32()); int r = -1; for (int k = 0; k < 3 && r != 37; k++) r = bus_ask(d, F4B_HDR, a, sizeof a);
            pthread_mutex_lock(&sm); L = S_bus; pthread_mutex_unlock(&sm); lat_sum(&L, o);
            if (r == 37 && !a[0]) { uint32_t span = f4b_r32(a + 25); got = (int)f4b_r32(a + 17); late = (int)(f4b_r32(a + 29) / 100); worst = (int)(f4b_r32(a + 33) / 100); if (span) kbs = (int)((uint64_t)(got - 1) * size * 1000 / span); }
            o[3] = sent ? 100 * (sent - got) / sent : 100;
        } else { lat_sum(&L, o); uint32_t t = us32() - t0; kbs = (int)((uint64_t)got * (g == 'b' ? want : size) * 1000 / t); }
        /* carried: at most 2 of 100 lost, and the rest of the traffic not held up */
        pthread_mutex_lock(&sm); int cap = S_cap.n ? (int)(S_cap.sum / S_cap.n) : -1, low = S_cap.n ? S_cap.low : -1; pthread_mutex_unlock(&sm);
        int good = per < 0 || (sent > 0 && o[3] <= 2 && o[0] >= 0 && o[0] < 1000 && (!per || late < 500));
        tell("step=%d/%d,g=%c,size=%d,aim=%d,sent=%d,kbs=%d,rtt=%d,p95=%d,max=%d,lost=%d,late=%d,latest=%d,cap=%d,low=%d,ok=%d", i + 1, NSTEPS, g, g == 'b' ? want : size, per, sent, kbs, o[0], o[1], o[2], o[3], late, worst, cap, low, good);
        if (good) { if (g == 'o' && kbs > out) { out = kbs; top = i + 1 == NSTEPS || STEPS[i + 1].g != g; } if (g == 'b' && kbs > back) back = kbs; if (g == 'm') many = per; if (g == 'd' && quick < 0) quick = o[0]; }
        else while (i + 1 < NSTEPS && STEPS[i + 1].g == g) i++;
        /* let queues run empty; go on only over a link that works */
        for (int k = 0; !good; k++) { usleep(500000); pthread_mutex_lock(&sm); S_bus.n = S_bus.lost = 0; pthread_mutex_unlock(&sm); usleep(500000); pthread_mutex_lock(&sm); int fine = S_bus.n && !S_bus.lost; pthread_mutex_unlock(&sm); if (fine) break; if (k == 4) { stop = 1; break; } }
    }
    tell("done=1,out=%d,top=%d,back=%d,many=%d,quick=%d,stopped=%d", out, top, back, many, quick, stop);
    __atomic_store_n(&S_run, 0, __ATOMIC_RELEASE); return NULL;
}
