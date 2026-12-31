/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Bench test, not part of a release: does the motion chip (0x0400) answer us as it answers the camera program? As test/factory, 0x0807: no program on the O4
 * uses it, and the router has a way back to it. From 0x1204 (the link mod) there is no answer.
 *   imutest type                          its kind of gyro, 10 times
 *   imutest live <s>                      waits (30 minutes at most) until USB is unplugged and the camera films, then asks for
 *                                         samples with the rates in use, listens for s seconds and measures the rates again
 *   imutest stream <n> <per second> <fps> <s>   asks for samples like the camera does and counts what comes. The camera may
 *                                         lose its own samples by that: restart the unit afterwards. */
#include "duss.h"
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
#define KEEP 6000
static struct { int64_t at; uint32_t id; uint16_t host; int len; uint8_t d[64]; } K[KEEP]; static int nk;
static void hear(duss_msg *m) { int i = __atomic_fetch_add(&nk, 1, __ATOMIC_RELAXED); if (i >= KEEP) return; K[i].at = us(); K[i].id = m->msg_id; K[i].host = m->host; K[i].len = (int)m->len; memcpy(K[i].d, m->data, m->len < 64 ? m->len : 64); }
static void hex(const uint8_t *b, int n) { for (int i = 0; i < n; i++) printf("%02x", b[i]); }
/* What the chip writes into its log at the moment (docs/data.md): samples and video frames per second. 0 = could read it */
typedef struct { double samples, frames; uint32_t frame; float q[4]; } now_t;
static int newest(char *o, int cap) {
    char dir[300], best[300] = ""; int num = -1; DIR *d = opendir("/blackbox"); struct dirent *e; int k;
    while (d && (e = readdir(d))) if (sscanf(e->d_name, "flight%d", &k) == 1 && k > num) { num = k; snprintf(best, sizeof best, "%.40s", e->d_name); }
    if (d) closedir(d);
    if (num < 0) return -1;
    snprintf(dir, sizeof dir, "/blackbox/%.40s/flyctrl", best); int part = -1; *best = 0; d = opendir(dir);
    while (d && (e = readdir(d))) if (sscanf(e->d_name, "FLY-%*d-%d.DAT", &k) == 1 && k > part) { part = k; snprintf(best, sizeof best, "%.60s", e->d_name); }
    if (d) closedir(d);
    if (part < 0) return -1;
    snprintf(o, cap, "%s/%s", dir, best); return 0;
}
static int now_is(now_t *o) {
    static uint8_t b[260000]; char p[400]; struct stat s; if (newest(p, sizeof p)) return -1;
    int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0 || fstat(f, &s)) return -1;
    int n = (int)pread(f, b, sizeof b, s.st_size > (off_t)sizeof b ? s.st_size - (off_t)sizeof b : 0), k = 0; close(f); uint32_t t0 = 0, t1 = 0, f0 = 0, f1 = 0;
    for (int i = 0; i + 12 < n; ) {
        int l = b[i + 1] | (b[i + 2] & 3) << 8; if (b[i] != 0x55 || l < 13 || i + l >= n || b[i + l] != 0x55) { i++; continue; }
        if ((b[i + 4] | b[i + 5] << 8) == 3006 && l == 33) { uint8_t r[21]; for (int j = 0; j < 21; j++) r[j] = b[i + 10 + j] ^ b[i + 6]; memcpy(&t1, b + i + 6, 4); memcpy(&f1, r, 4); memcpy(o->q, r + 5, 16); if (!k++) { t0 = t1; f0 = f1; } }
        i += l;
    }
    double w = (uint32_t)(t1 - t0) / 3840000.0; if (k < 20 || w <= 0) return -1;
    o->samples = (k - 1) / w; o->frames = (uint32_t)(f1 - f0) / w; o->frame = f1; return 0;
}
static void show(const char *what) { now_t x; time_t t = time(NULL); char h[20]; strftime(h, sizeof h, "%H:%M:%S", localtime(&t)); if (now_is(&x)) printf("%s %s: no log\n", h, what); else printf("%s %s: %.0f samples/s, %.2f frames/s, frame %u, %.3f %.3f %.3f %.3f\n", h, what, x.samples, x.frames, x.frame, x.q[0], x.q[1], x.q[2], x.q[3]); }
static int plugged(void) { char b[32] = ""; int f = open("/sys/class/android_usb/android0/state", O_RDONLY | O_CLOEXEC); if (f < 0) return -1; int n = read(f, b, 31); close(f); return n > 0 ? !strncasecmp(b, "configured", 10) : -1; }
static void report(int64_t t0, int s);
static int live(duss *D, int s) {
    int64_t end = us() + 1800 * 1000000LL; int good = 0; now_t x; uint8_t a[1024]; show("start");
    while (good < 10 && us() < end) { sleep(1); good = plugged() == 0 && !now_is(&x) && x.frames > 20 ? good + 1 : 0; }
    if (good < 10) { puts("USB was not unplugged, or the camera did not film: nothing was asked"); return 0; }
    show("camera films"); int per = (int)(x.samples + .5), fps = (int)(x.frames + .5); nk = 0; sleep(2); printf("%d messages before the request\n", nk); nk = 0;
    uint8_t q[9] = { 1, 0, 0, 0, 10, (uint8_t)per, (uint8_t)(per >> 8), (uint8_t)fps, (uint8_t)(fps >> 8) }; int64_t t0 = us();
    int r = duss_ask(D, 0x0400, 4, 0x4f, q, 9, 500, a, sizeof a); printf("request (10 per message, %d per second, %d fps): %d ", per, fps, r); hex(a, r > 0 ? r < 64 ? r : 64 : 0); puts("");
    sleep(s); report(t0, s); show("after"); sleep(5); show("5 s later"); r = duss_ask(D, 0x0400, 4, 0x72, "\x01\x1b", 2, 500, a, sizeof a); printf("the chip still answers: %d\n", r); return 0;
}
static void report(int64_t t0, int s) {
    int k = nk < KEEP ? nk : KEEP; printf("%d messages in %d s\n", nk, s);
    long long worst = 0, sum = 0; for (int i = 1; i < k; i++) { long long g = K[i].at - K[i - 1].at; sum += g; if (g > worst) worst = g; }
    if (k > 1) printf("gap: average %lld us, longest %lld us\n", sum / (k - 1), worst);
    for (int i = 0; i < k; i += i < 12 ? 1 : k / 20 + 1) { printf("%lld %05x from %04x len %d ", (long long)(K[i].at - t0), K[i].id, K[i].host, K[i].len); hex(K[i].d, K[i].len < 64 ? K[i].len : 64); puts(""); }
}
int main(int c, char **v) {
    static uint32_t list[80]; int n = 0; char e[160]; static duss D; uint8_t a[1024]; setvbuf(stdout, NULL, _IOLBF, 0);
    if (c < 2) return 2;
    for (int i = 0xe0; i < 0x100; i++) list[n++] = DUSS_ID(2, i);      /* the camera's highest number in set 2 is f7 */
    for (int i = 0x4c; i < 0x54; i++) list[n++] = DUSS_ID(4, i);
    for (int i = 0x70; i < 0x78; i++) list[n++] = DUSS_ID(4, i);
    duss_hear = hear; if (duss_open(&D, getenv("F4_SERVICE") ? getenv("F4_SERVICE") : "test", getenv("F4_ROLE") ? getenv("F4_ROLE") : "factory", list, e, sizeof e)) { printf("bus: %s\n", e); return 1; }
    printf("on the bus as 0x%04x\n", D.host);
    if (!strcmp(v[1], "type")) for (int i = 0; i < 10; i++) { int64_t t = us(); int r = duss_ask(&D, 0x0400, 4, 0x72, "\x01\x1b", 2, 500, a, sizeof a); t = us() - t; printf("type: %d in %lld us ", r, (long long)t); hex(a, r > 0 ? r < 64 ? r : 64 : 0); puts(""); usleep(200000); }
    else if (!strcmp(v[1], "live") && c == 3) live(&D, atoi(v[2]) > 20 ? 20 : atoi(v[2]));
    else if (!strcmp(v[1], "stream") && c == 6) {
        int num = atoi(v[2]), per = atoi(v[3]), fps = atoi(v[4]), s = atoi(v[5]); if (num < 1 || num > 20 || s > 20) return 2;
        uint8_t q[9] = { 1, 0, 0, 0, (uint8_t)num, (uint8_t)per, (uint8_t)(per >> 8), (uint8_t)fps, (uint8_t)(fps >> 8) };
        int r = duss_ask(&D, 0x0400, 4, 0x4f, q, 9, 500, a, sizeof a); printf("request: %d ", r); hex(a, r > 0 ? r < 64 ? r : 64 : 0); puts("");
        int64_t t0 = us(); sleep(s);
        report(t0, s);
    }
    printf("%d messages came by themselves\n", nk); _exit(0);
}
