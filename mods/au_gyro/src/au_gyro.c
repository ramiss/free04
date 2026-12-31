/* SPDX-License-Identifier: AGPL-3.0-or-later
 * au_gyro (Camera gyro): the motion chip's messages for the camera, read from the memory it shares with Linux (docs/data.md,
 * "Gyro and acceleration"), sent to the goggles as live data (sdk/au_gyro.h has the format). Asked with {"for":10}: for 10 s, 60 at
 * most; {"for":0} ends it. Without a request it does not even open the memory.
 * It only reads, only whole words, and only the one channel's memory. Anything that looks different from what is known: it stops.
 * Time: the chip sends every 5.000 ms. We may wake up late, but never early, so the earliest arrivals show its beat, and each
 * message gets the time of the beat instead of the time we saw it. */
#include "au_gyro.h"
#include "f4rt.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <time.h>

#define S0 0xfffc0000u          /* the shared memory, and what to add to the chip's own addresses */
#define SN 0x1f000u
#define SHIFT 0xa0000000u
#define BEAT AU_GYRO_BEAT
static volatile const uint32_t *S; static uint32_t q, slots; static const char *why;
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static int64_t chip_us(void) {   /* the clock of the frame times */
#ifdef __aarch64__
    uint64_t v, f; __asm__ volatile("isb; mrs %0, cntvct_el0; mrs %1, cntfrq_el0" : "=r"(v), "=r"(f)); return (int64_t)(v / f * 1000000 + v % f * 1000000 / f);
#else
    return us();
#endif
}
static int get(uint32_t a, void *o, uint32_t n) {
    if (a < S0 || a - S0 >= SN || n > SN - (a - S0)) return -1;
    a -= S0; for (uint32_t i = 0; i < n; ) { uint32_t w = S[(a + i) / 4], k = (a + i) % 4, c = 4 - k < n - i ? 4 - k : n - i; memcpy((char *)o + i, (char *)&w + k, c); i += c; }
    return 0;
}
static int counter(void) { uint32_t w; return get(q + 4, &w, 4) || (w & 0xffff) != (~w >> 16) || (w & 0xffff) >= slots ? -1 : (int)(w & 0xffff); }

/* the kernel writes the place of the queue into its log at every start */
static uint32_t find(void) {
    const char *base = getenv("F4_KMSG"), key[] = "channel mcu0-ap0-3.0, channel config "; if (!base) base = "/blackbox/system/kmsg.log";
    for (int k = 0; k < 6; k++) {
        char p[200], l[600]; uint32_t at = 0; if (k) snprintf(p, sizeof p, "%.180s.%d", base, k); else snprintf(p, sizeof p, "%.190s", base);
        FILE *f = fopen(p, "re"); if (!f) continue;
        while (fgets(l, sizeof l, f)) { char *c = strstr(l, key), *e = c ? strstr(c, "(vir)/") : NULL; unsigned x; if (e && sscanf(e + 6, "%x(phy)", &x) == 1) at = x; }
        fclose(f); if (at) return at;
    }
    return 0;
}
static int ready(void) {        /* 0 = the queue is there and looks as it should */
    if (!S) {
        const char *sim = getenv("F4_ICC"); int f = open(sim ? sim : "/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC); if (f < 0) { why = "cannot open the memory"; return -1; }
        void *m = mmap64(NULL, SN, PROT_READ, MAP_SHARED, f, sim ? 0 : S0); close(f); if (m == MAP_FAILED) { why = "cannot map the memory"; return -1; }
        S = m;
    }
    uint32_t h; if (!q && (!(q = find()) || q % 4 || q < S0 || q - S0 > SN - 4096)) { q = 0; why = "the kernel's log does not name the channel"; return -1; }
    if (get(q, &h, 4) || (h & 0xffff) != 0xdead || h >> 16 < 2 || h >> 16 > 128) { why = "no queue where the log says"; return -1; }
    slots = h >> 16; if (counter() < 0) { why = "the queue's counter makes no sense"; return -1; }
    return 0;
}
static int crc_ok(const uint8_t *p, int n) { uint16_t c = 0x3692; for (int i = 0; i < n - 2; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0x8408 : c >> 1; } return c == (p[n - 2] | p[n - 1] << 8); }
/* the message before counter x: its length, 0 = being overwritten or not for us */
static int take(int x, uint8_t *b, int cap) {
    uint32_t w[6]; if (get(q + 16 + (uint32_t)((x + (int)slots - 1) % (int)slots) * 24, w, 24) || w[4] < 13 || w[4] > (uint32_t)cap || get(w[2] + SHIFT, b, w[4])) return 0;
    return b[0] == 0x55 && (b[1] | (b[2] & 3) << 8) == (int)w[4] && crc_ok(b, (int)w[4]) ? (int)w[4] : 0;
}

/* what fits: everything; only the newest orientation of each message; that of every fourth message */
static const struct { int need, all, each; } LEVEL[] = { { 14000, 1, 1 }, { 7500, 0, 1 }, { 1900, 0, 4 } };
#define LEVELS (int)(sizeof LEVEL / sizeof *LEVEL)
static int fd = -1, level, waits, asked; static int64_t end, tried;
static uint16_t number;         /* of the chip's messages, also of the missed ones; starts from the clock, so that a pause shows as one */
static struct { long sent, seen, missed, bad; int64_t late; } N;
static void need(int on) { if (fd >= 0) f4link_need(fd, on ? LEVEL[level].need : 0); }
static void say(const char *f, int a, int b) { printf(f, a, b); putchar('\n'); fflush(stdout); }
static void hear(int wait) {
    static f4link_msg m; static int64_t again, born; if (!born) born = us();
    if (fd < 0) { if (us() < again) { usleep((useconds_t)wait * 1000); return; } again = us() + (us() - born < 15000000 ? 100000 : 2000000);      /* at power-on the link comes up moments after us */ if ((fd = f4link_open("au_gyro")) < 0) return; f4link_listen(fd, "link"); }
    int r = f4link_recv(fd, &m, wait); if (r < 0) { close(fd); fd = -1; end = 0; return; }
    if (r != 1 || m.op != F4L_MSG || m.len > 200) return;
    m.data[m.len] = 0; const char *t = (char *)m.data, *p; int lim = 0, mode = 0;
    if (f4link_is(&m, "au_gyro")) { if ((p = strstr(t, "\"for\":"))) { int s = atoi(p + 6); end = s <= 0 ? 0 : us() + (s > 60 ? 60 : s) * 1000000LL; } return; }
    if (!f4link_is(&m, "link") || sscanf(t, "lim=%d,mode=%d", &lim, &mode) != 2) return;
    waits = mode >= 2; if (!asked || mode != 4) return;
    int l = level; while (l < LEVELS - 1 && LEVEL[l].need > lim) l++;
    if (l != level) { level = l; tried = us(); need(1); waits = LEVEL[l].need > lim; say("less room: level %d, %d bytes/s", l, LEVEL[l].need); }
}
/* one message of the chip, sent at time t */
static void send_on(const uint8_t *b, int len, int64_t t) {
    static unsigned turn; uint16_t n; uint8_t o[AU_GYRO_HDR + 8 * AU_GYRO_MAX]; if (len < 40 || b[9] != 2 || b[10] != 0xf7) return;
    memcpy(&n, b + 11, 2); int z = n ? (len - 40) / n : 0; if (n < 1 || n > 2 * AU_GYRO_MAX || (z != 21 && z != 49) || len != 40 + n * z) { N.bad++; return; }
    if (turn++ % (unsigned)LEVEL[level].each || waits) return;
    /* values come in pairs, and the first is the last one of the message before: 1, 3, 5, 7, 9 of 10 are new, 1 ms apart */
    int k = 0, from = !LEVEL[level].all || n % 2 ? n - 1 : 1; uint16_t step = (uint16_t)(from == n - 1 ? BEAT * LEVEL[level].each : BEAT * 2 / n); uint32_t frame; uint64_t began; memcpy(&frame, b + 38 + (n - 1) * z, 4); memcpy(&began, b + 14, 8);
    for (int i = from; i < n; i += 2) { float f[4]; memcpy(f, b + 42 + i * z, 16); float l = f[0] * f[0] + f[1] * f[1] + f[2] * f[2] + f[3] * f[3]; if (!(l > .9f && l < 1.1f)) { N.bad++; return; } uint64_t v = au_gyro_pack(f); memcpy(o + AU_GYRO_HDR + 8 * k++, &v, 8); }
    int64_t ago = chip_us() - (int64_t)began - (us() - t); int32_t a = began && ago > -1000000 && ago < 1000000 ? (int32_t)ago : AU_GYRO_NONE;
    o[0] = 2; o[1] = (uint8_t)k; memcpy(o + 2, &step, 2); memcpy(o + 4, &frame, 4); memcpy(o + 8, &a, 4); memcpy(o + 12, &number, 2);
    if (fd >= 0 && f4link_send_live(fd, 0, t, o, AU_GYRO_HDR + 8 * k)) { close(fd); fd = -1; end = 0; } else N.sent++;
}
int main(void) {
    signal(SIGPIPE, SIG_IGN); int64_t beat = 0, polled = 0, retry = 0, told = 0; int w = -1; uint8_t b[1200];
    for (;;) {
        int64_t now = us(); int want = now < end && fd >= 0;
        if (want && !asked && now >= retry) {
            if (ready()) { printf("no gyro: %s\n", why); fflush(stdout); retry = now + 10000000; }
            else { asked = 1; w = counter(); beat = 0; polled = 0; number = (uint16_t)(now / BEAT); level = 0; waits = 0; memset(&N, 0, sizeof N); told = tried = now; need(1); if (f4rt(1)) say("no real-time priority (%d)", errno, 0); say("gyro on, queue %08x, %d places", (int)q, (int)slots); }
        }
        if (!want && asked) { asked = 0; need(0); f4rt(0); printf("gyro off: %ld read, %ld missed, %ld sent, %ld not understood, seen %lld us late at most\n", N.seen, N.missed, N.sent, N.bad, (long long)N.late); fflush(stdout); }
        if (!asked) { hear(200); continue; }
        hear(0);
        if (level && now - tried > 30000000) { level--; tried = now; need(1); }      /* maybe there is more room again */
        if (now - told > 30000000) { told = now; printf("%ld read, %ld missed, %ld sent, seen %lld us late at most\n", N.seen, N.missed, N.sent, (long long)N.late); fflush(stdout); N.late = 0; }
        int64_t rest = beat ? beat + BEAT - 150 - us() : 0; if (rest > 0) usleep((useconds_t)(rest > BEAT ? BEAT : rest));
        int x = -1; for (int i = 0; i < 100; i++) { x = counter(); if (x >= 0 && x != w) break; usleep(i < 30 ? 100 : 1000); }
        int64_t t = us(), since = polled ? t - polled : 0; polled = t; if (x < 0 || x == w) { beat = 0; w = x; uint32_t h; if (get(q, &h, 4) || (h & 0xffff) != 0xdead) { usleep(100000); if (ready()) { end = 0; q = 0; } } continue; }
        int step = w < 0 ? 1 : (x + (int)slots - w) % (int)slots; w = x;
        if (since > (int64_t)BEAT * (int)slots / 2) { int64_t more = (since / BEAT - step + (int)slots / 2) / (int)slots; if (more > 0) step += (int)(more * (int)slots); }      /* we slept while the queue went round */
        number = (uint16_t)(number + step); N.seen++; N.missed += step - 1;
        if (!beat || t - (beat + (int64_t)BEAT * step) > 6 * BEAT) beat = t; else { beat += (int64_t)BEAT * step; if (t < beat) beat = t; else { if (t - beat > N.late) N.late = t - beat; beat += (t - beat) / 400; } }
        int len = take(x, b, sizeof b); if (!len && counter() == x) len = take(x, b, sizeof b);
        if (len) send_on(b, len, beat);
    }
}
