/* SPDX-License-Identifier: AGPL-3.0-or-later
 * f4linkd: the O4's end of the message link to the goggles.
 *   mods      <-> a local socket (sdk/f4link.h)
 *   goggles   <-> DJI's message bus: every datagram is a question with an acknowledged answer (sdk/f4peer.h)
 *   by hand   a file moved to run/outbox/<mod>,<topic>.<anything> is sent and deleted (an ADB shell can't use the socket)
 * The route comes with the release, as arguments (mod.json):  host=1c00 set=.. id=..  (hex). state/link.conf, if there, counts instead.
 * Without a whole route nothing is ever sent over the air: "off" in link.conf is enough.
 * With "ask=1" one single question is asked and its answer logged, for testing a route; "wait=180" does it that
 * many seconds later, so that USB can be unplugged first. The file is deleted beforehand: never a second question.
 * "unplug=1" instead of wait: asks on the first full minute that is 30 s or more after USB was unplugged; not at
 * all when that does not happen within 30 minutes. With "at=<unix time>" not before that time either.
 * The video comes first: budget.h decides all the time how much of the radio the messages may use.
 * Race Mode: complete silence, unless the user opted in on the goggles (kept in state/race_ok, because in Race Mode
 * nobody could tell us). It is only off when DJI's value says so: while that is unknown, nothing is sent either.
 * "speed=1" beside a lasting route: the goggles may start the speed test (speed.h).
 * Live data (sdk/f4live.h) goes past all queues: told, not asked, within the same limit. While some flows, the goggles' clock
 * is asked four times a second.
 * "join=1" alone only joins the bus and says so: a test that sends nothing. */
#include "f4link.h"
#include "f4mods.h"
#include "f4peer.h"
#include "f4live.h"
#include "f4rt.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <time.h>
#ifndef SIM
#include "duss.h"
#endif

#define CLIENTS F4M_CLIENTS
#define ANSWER_MS 400
#ifdef SIM
#define UNPLUG_S 1
#define SETTLE_MS 400
#define MINUTE 2
#else
#define UNPLUG_S 30
#define SETTLE_MS 2000     /* with Race Mode on, the goggles say "normal" for half a second when the link comes up */
#define MINUTE 60
#endif
static char root[96]; static volatile sig_atomic_t quit;
static struct { unsigned host, set, id; int ok, ask, wait, join, unplug, speed; long long at; uint8_t data[64]; int len; } R;
static struct { int fd, nl; uint32_t hash, lis[F4M_LISTEN]; int need, off, state, left, told, wait, bytes; double credit; int64_t at; long long sent; char name[F4M_NAME]; } C[CLIENTS];      /* off: the user's choice, or no name yet */
static char offs[F4M_LIST], tops[F4M_LIST];      /* a,b,c: switched off; the user's order */
#define H_LINK f4link_hash("link")
#define H_ECHO f4link_hash("echo")
static struct { uint32_t id, cid; int client, n; } W[2 * F4P_QUEUE];     /* who waits for which message */
static int sp[2] = { -1, -1 }; static f4p *P;

static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); }
static char *P_(const char *s) { static char b[2][256]; static int k; char *o = b[k++ & 1]; snprintf(o, 256, "%s/%s", root, s); return o; }

static int race_said = -1;      /* from the goggles, unasked: the user allows messages in Race Mode. Set on DJI's thread */
static int quiet, race_ok;      /* quiet: checked before every single message */
static void read_route(char **v) {
    FILE *f = fopen(P_("state/link.conf"), "re"); char w[200]; int n = 0;
    if (!f && errno == ENOENT) while (*v && *++v) n += sscanf(*v, "host=%x", &R.host) == 1 || sscanf(*v, "set=%x", &R.set) == 1 || sscanf(*v, "id=%x", &R.id) == 1;
    while (f && fscanf(f, "%199s", w) == 1) {
        n += sscanf(w, "host=%x", &R.host) == 1 || sscanf(w, "set=%x", &R.set) == 1 || sscanf(w, "id=%x", &R.id) == 1;
        if (!strcmp(w, "ask=1")) R.ask = 1;
        if (!strcmp(w, "join=1")) R.join = 1;
        if (!strcmp(w, "unplug=1")) R.unplug = 1;
        if (!strcmp(w, "speed=1")) R.speed = 1;
        sscanf(w, "at=%lld", &R.at);
        if (sscanf(w, "wait=%d", &R.wait) == 1 && (R.wait < 0 || R.wait > 900)) R.wait = 0;
        if (!strncmp(w, "data=", 5)) for (char *s = w + 5; R.len < 64 && s[0] && s[1]; s += 2) { unsigned v; if (sscanf(s, "%2x", &v) != 1) break; R.data[R.len++] = v; }
    }
    if (f) fclose(f);
    R.ok = n == 3 && R.host <= 0xffff && R.set <= 0xff && R.id <= 0xff;
}

static int plugged(void) {      /* 1 a computer uses USB, 0 not, -1 unknown */
    const char *t = getenv("F4_USB"), *f[2] = { t ? t : "/sys/class/android_usb/android0/state", "/sys/class/udc/f9100000.usb/state" }; int known = 0;
    for (int i = 0; i < (t ? 1 : 2); i++) { char b[32] = ""; int fd = open(f[i], O_RDONLY | O_CLOEXEC); if (fd < 0) continue; if (read(fd, b, 31) > 0) known++; close(fd); if (known && strncasecmp(b, "configured", 10)) return 0; }
    return known ? 1 : -1;
}
static int wait_unplugged(void) {    /* 0 = ask now */
    int64_t end = ms() + 30 * 60000LL, off = 0;
    if (plugged() != 1) { say("cannot see a USB connection: not asking"); return -1; }
    say("one question to 0x%04x %02x/%02x on the first full minute, %d s or more after USB is unplugged", R.host, R.set, R.id, UNPLUG_S);
    for (; !quit && ms() < end; usleep(100000)) {
        int p = plugged(); if (p != 0) { if (off) say("USB is connected again"); off = 0; continue; }
        if (!off) { off = ms(); say("USB unplugged"); }
        if (ms() - off >= UNPLUG_S * 1000 && time(NULL) >= R.at && time(NULL) % MINUTE == 0) return 0;
    }
    if (!quit) say("USB was not unplugged in time: not asking");
    return -1;
}

/* --- the bus side, on its own thread because every question waits for its answer --- */
#ifdef SIM
static void *unasked(void *u) { int f = (int)(intptr_t)u, n; uint8_t b[64]; while ((n = recv(f, b, sizeof b, 0)) >= 0) if (f4v_race_on(b, n) >= 0) __atomic_store_n(&race_said, f4v_race_on(b, n), __ATOMIC_RELEASE); return NULL; }
static int bus_open(void) { struct sockaddr_un s = { .sun_family = AF_UNIX }; snprintf(s.sun_path, sizeof s.sun_path, "%s.o4", getenv("F4_SIM")); unlink(s.sun_path); int f = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0); pthread_t t; if (f >= 0 && !bind(f, (struct sockaddr *)&s, sizeof s)) pthread_create(&t, NULL, unasked, (void *)(intptr_t)f); return 0; }
static int raw_ask(const uint8_t *d, int n, uint8_t *a, int cap) {      /* test/linkpeer.c plays the goggles */
    static __thread int fd = -1; struct sockaddr_un s = { .sun_family = AF_UNIX }; snprintf(s.sun_path, sizeof s.sun_path, "%s", getenv("F4_SIM"));
    if (fd < 0) { fd = socket(AF_UNIX, SOCK_SEQPACKET, 0); if (connect(fd, (struct sockaddr *)&s, sizeof s)) { close(fd); fd = -1; return -1; } }
    uint8_t b[1100]; b[0] = !a; memcpy(b + 1, d, n);      /* first byte 1: wants no answer */
    struct pollfd p = { fd, POLLIN, 0 }; if (send(fd, b, n + 1, MSG_NOSIGNAL) < 0) { close(fd); fd = -1; return -1; }
    if (!a) return 0;
    if (poll(&p, 1, ANSWER_MS) <= 0) return -1;
    int r = recv(fd, a, cap, 0); if (r <= 0) { close(fd); fd = -1; return -1; } return r;
}
static int raw_tell(const uint8_t *d, int n) { return raw_ask(d, n, NULL, 0); }
#else
/* The address must be free on the O4, and the goggles' 0x1c00 must have a route back to it (their /system/etc/dji.json).
 * Only perception_agent, 0x1204, is both: no program on the O4 uses it. test/factory (0x0807) has no way back, and
 * test/diag (0x1e00) means the goggles themselves there and is dji_mb_ctrl's here. The goggles do send 0x1204 a few
 * messages of their own, which nobody answers on a stock O4 and DJI's library would refuse for us: so a test holds
 * the address only as long as it needs it. */
static uint32_t from_goggles[] = { DUSS_ID(3, 0x5b), DUSS_ID(3, 0xf8), DUSS_ID(0x15, 1), 0, 0 };      /* seen in the log of a Pro .0800 */
static duss D;
static void unasked(duss_msg *m) { int x = m->msg_id == DUSS_ID(R.set, R.id) ? f4v_race_on(m->data, (int)m->len) : -1; if (x >= 0) __atomic_store_n(&race_said, x, __ATOMIC_RELEASE); }
static int bus_open(void) { char e[160]; from_goggles[3] = DUSS_ID(R.set, R.id); duss_hear = unasked; if (duss_open(&D, "perception_service", "perception_agent", from_goggles, e, sizeof e)) { say("bus: %s", e); return -1; } say("on DJI's bus as 0x%04x", D.host); return 0; }
static int raw_ask(const uint8_t *d, int n, uint8_t *a, int cap) { return duss_ask(&D, R.host, R.set, R.id, d, n, ANSWER_MS, a, cap); }
static int raw_tell(const uint8_t *d, int n) { return duss_tell(&D, R.host, R.set, R.id, d, n); }
#endif
/* the only two ways out */
static int bus_ask(const uint8_t *d, int n, uint8_t *a, int cap) { return __atomic_load_n(&quiet, __ATOMIC_ACQUIRE) ? -1 : raw_ask(d, n, a, cap); }
static int bus_tell(const uint8_t *d, int n) { return __atomic_load_n(&quiet, __ATOMIC_ACQUIRE) ? -1 : raw_tell(d, n); }
#include "speed.h"
#include "video.h"
#include "budget.h"
static budget B; static int share = 1;      /* %, until the goggles say what the user allows */
static struct { int n, bad; long long sum; } J; static int answers;      /* J: since the last judgement, under sm; answers: the goggles do */
static struct { int good, bad, min, max; long long sum, out, in, at; } T = { .min = 1 << 30 };      /* since the goggles last asked how the link is; under sm */
/* --- live data: the clocks, on a thread of their own because every question waits for its answer --- */
static int64_t us64(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static f4v_clock VC; static int64_t live_at; static int live_sum, live_rate; static uint16_t live_seq[CLIENTS];      /* VC: under sm; live_at: ms, the last live message */
static void *clocks(void *arg) {
    (void)arg; uint32_t num = 0; int got = 0;
    for (;;) {
        int64_t at = __atomic_load_n(&live_at, __ATOMIC_RELAXED); int mode = __atomic_load_n(&B.mode, __ATOMIC_RELAXED);
        if (!at || ms() - at > 3000 || !__atomic_load_n(&answers, __ATOMIC_RELAXED)) { if (got) { got = 0; f4rt(0); } usleep(20000); continue; }
        if (mode >= B_URGENT) { usleep(200000); continue; }
        if (!got) { pthread_mutex_lock(&sm); VC.n = 0; pthread_mutex_unlock(&sm); if (f4rt(1)) say("clocks: no real-time priority"); }      /* after a pause: afresh */
        uint8_t q[F4V_ASK], a[64]; f4v_ask(q, ++num); int64_t own = f4_chip_us() - us64(), t0 = us64(); int r = bus_ask(q, sizeof q, a, sizeof a); int64_t t1 = us64();
        pthread_mutex_lock(&sm); T.out += F4V_ASK; if (r > 0 && !a[0]) { T.in += r; if (!f4v_heard(&VC, num, t0, t1, own, a + 1, r - 1)) got++; } pthread_mutex_unlock(&sm);
        static int said = -1; int has = VC.has; if (got == 8 || (got > 8 && has != said)) { said = has; pthread_mutex_lock(&sm); int64_t off = 0; uint32_t un = 0; f4v_clock c = VC; pthread_mutex_unlock(&sm); c.has = 0; f4v_offset(&c, &off, &un);
            if (has) say("clocks: from the radio; by asking it would be %lld us off, +-%u", (long long)(off - VC.exact), un); else say("clocks: by asking, +-%u us, %d from the radio did not fit", un, c.odd); }
        if (r <= 0) usleep(200000);
        usleep(got < 8 ? 30000 : 250000);
    }
    return NULL;
}
static int inflight;      /* datagrams handed to the bus thread and not asked yet */
static int busy; static void pass(void *u, const uint8_t *d, int n) { (void)u; if (d[3] != F4P_HELLO) busy = 1; send(sp[1], d, n, MSG_DONTWAIT | MSG_NOSIGNAL); }
static void *bus(void *arg) {
    (void)arg; uint8_t d[F4P_MAX_DGRAM], a[1024]; int bad = 0, up = -1; int64_t active = 0;
    for (;;) {
        if (__atomic_load_n(&quiet, __ATOMIC_ACQUIRE)) {
            while (recv(sp[1], d, sizeof d, MSG_DONTWAIT) > 0) __atomic_sub_fetch(&inflight, 1, __ATOMIC_RELAXED);
            up = -1; bad = 0; active = 0; __atomic_store_n(&answers, 0, __ATOMIC_RELAXED); usleep(50000); continue;
        }
        /* while something moves, also ask with nothing in hand: that is how the goggles get to speak */
        int fast = up == 1 && ms() - active < 3000; struct pollfd p = { sp[1], POLLIN, 0 }; int n = 0, mode = __atomic_load_n(&B.mode, __ATOMIC_RELAXED);
        if (poll(&p, 1, !fast || mode == B_OFF ? 1000 : mode == B_URGENT ? 200 : 60) > 0 && (n = recv(sp[1], d, sizeof d, 0)) <= 0) return NULL;
        if (!n && !fast) continue;
        if (n && d[3] != F4P_HELLO) active = ms();
        uint32_t t0 = us32(); int r = bus_ask(d, n, a, sizeof a), took = (int)(us32() - t0); busy = 0; if (n) __atomic_sub_fetch(&inflight, 1, __ATOMIC_RELAXED);
        int good = r >= 3 && !a[0] && !f4peer_split(a + 1, r - 1, pass, NULL);
        if (busy) active = ms();
        pthread_mutex_lock(&sm); lat_add(&S_bus, good, took); T.out += n; J.n++; J.bad += !good; if (good) J.sum += took;
        if (good) { T.good++; T.sum += took; T.in += r; if (took < T.min) T.min = took; if (took > T.max) T.max = took; } else T.bad++;
        pthread_mutex_unlock(&sm);
        if (good) { bad = 0; if (up != 1) { up = 1; __atomic_store_n(&answers, 1, __ATOMIC_RELAXED); say("goggles answer"); } continue; }
        if (++bad >= 5) { if (up) { up = 0; __atomic_store_n(&answers, 0, __ATOMIC_RELAXED); say("no answer from the goggles (%d)", r); } usleep(1000000); while (recv(sp[1], d, sizeof d, MSG_DONTWAIT) > 0) __atomic_sub_fetch(&inflight, 1, __ATOMIC_RELAXED); }
    }
}
static int to_bus(void *u, const uint8_t *d, int n) { 
    /* one question at a time: more than a few waiting ones would only be resent. Answers (ACK) may queue */
    (void)u; if (sp[0] < 0 || quiet || __atomic_load_n(&inflight, __ATOMIC_RELAXED) >= (d[3] == F4P_DATA ? 3 : 24)) return -1;
    __atomic_add_fetch(&inflight, 1, __ATOMIC_RELAXED);
    if (send(sp[0], d, n, MSG_DONTWAIT | MSG_NOSIGNAL) == n) return 0;
    __atomic_sub_fetch(&inflight, 1, __ATOMIC_RELAXED); return -1;
}

/* --- the mods' side --- */
static void hang_up(int i) { close(C[i].fd); C[i].fd = -1; for (int k = 0; k < 2 * F4P_QUEUE; k++) if (W[k].id && W[k].client == i) W[k].client = -1; }
/* who has room, five times a second and at every change (f4mods.h) */
static budget_plan plan; static f4m_place RK[CLIENTS]; static int nrk;
static void tell_limit(int i) {
    char s[100]; int k = C[i].off, w = C[i].state != F4M_RUNS, n = snprintf(s, sizeof s, "lim=%d,mode=%d,share=%d,why=%s", k ? 0 : w ? C[i].left : B.rate, k ? B_OFF : w && B.mode < B_OFF ? 4 : B.mode, share, k || !share ? "user" : quiet ? video_level() == 2 ? "race" : "none" : "ok");
    C[i].told = C[i].left; if (f4link_put(C[i].fd, F4L_MSG, 0, 0, H_LINK, s, n)) hang_up(i);
}
static int hears(int i, uint32_t h) { if (C[i].hash == h) return 1; for (int k = 0; k < C[i].nl; k++) if (C[i].lis[k] == h) return 1; return 0; }
static void rank(void) {
    int room = budget_room(&plan, ms(), share, video_kbps()); nrk = 0;
    for (int i = 0; i < CLIENTS; i++) if (C[i].fd >= 0 && *C[i].name) RK[nrk++] = (f4m_place){ .name = C[i].name, .need = C[i].need, .off = f4m_in(offs, C[i].name), .tag = i };
    f4m_rank(RK, nrk, tops, room);
    for (int k = 0; k < nrk; k++) {
        int i = RK[k].tag, st = RK[k].state == F4M_OFF ? F4M_RUNS : RK[k].state, l = RK[k].left, news = C[i].off != RK[k].off || C[i].state != st || (st && (l > C[i].told * 5 / 4 || l < C[i].told * 3 / 4));
        if (C[i].state != st) say("%s: %s, needs %d B/s of %d", C[i].name, st == F4M_RUNS ? "has room" : "no room", C[i].need, l);
        C[i].off = RK[k].off; C[i].state = st; C[i].left = l; if (news && R.ok && B.at && hears(i, H_LINK)) tell_limit(i);
    }
}
/* the first mod in the user's order that has no room, and the share it would take. Over a weak link a higher limit would not help */
static int needs(int cap, const char **by) {
    if (B.mode != B_FULL) return 0;
    for (int k = 0; k < nrk; k++) if (RK[k].state == F4M_WAITS || RK[k].state == F4M_TOO_BIG) { int s = budget_share(plan.room - RK[k].left + RK[k].need, cap); *by = RK[k].name; return s > share ? s : 0; }
    return 0;
}
static void allow_race(int x); static int64_t race_at = -10000;      /* when the goggles spoke unasked */
static void choice(const char *m, int n);
static void deliver(void *u, int ch, const uint8_t *m, int n) {
    (void)u; int k = 0;
    if (ch == F4CH_LINK) {       /* the round trip of one question, ms, how many of 100 got no answer, and bytes per second */
        pthread_mutex_lock(&sm); __typeof__(T) t = T; T = (__typeof__(T)){ .min = 1 << 30, .at = ms() }; pthread_mutex_unlock(&sm); long long w = t.at && T.at > t.at ? T.at - t.at : 0; char s[220]; const char *by; int want;
        if (n < 20) { char q[20]; int x; memcpy(q, m, n); q[n] = 0; if (sscanf(q, "share=%d", &x) == 1 && x >= 0 && x <= 100 && x != share) { share = x; say("the goggles allow %d %% of the video's share", x); } char *z = strstr(q, ",race="); if (z && (z[6] == '1' || ms() - race_at > 3000)) allow_race(z[6] == '1'); }      /* just enabled: a "no" may be an old one, from the goggles' queue. A real one comes again every second */
        int k = snprintf(s, sizeof s, "rtt=%d,lost=%d", t.good ? (int)(t.sum / t.good / 1000) : -1, t.good + t.bad ? 100 * t.bad / (t.good + t.bad) : 0);
        if (t.good && w) k += snprintf(s + k, sizeof s - k, ",min=%d,max=%d,out=%d,in=%d", t.min / 1000, t.max / 1000, (int)(t.out * 1000 / w), (int)(t.in * 1000 / w));
        int v = video_kbps(); if (v >= 0) k += snprintf(s + k, sizeof s - k, ",cap=%d", v);
        k += snprintf(s + k, sizeof s - k, ",lim=%d,mode=%d,share=%d", B.rate, B.mode, share);
        rank(); if ((want = needs(v, &by))) k += snprintf(s + k, sizeof s - k, ",need=%d,by=%s", want, by);
        f4p_send_urgent(P, ch, (uint8_t *)s, k, ms()); return;
    }
    if (ch == F4CH_MODS) { choice((const char *)m, n); return; }
    if (ch == F4CH_SPEED && R.ok) {
        static int64_t ran; pthread_t t; const char *no = !R.speed ? "not allowed: speed=1 is missing in link.conf" : __atomic_load_n(&S_run, __ATOMIC_ACQUIRE) ? "running already" : ran && ms() - ran < 60000 ? "wait a minute" : NULL;
        if (!no) { ran = ms(); S_run = 1; if (pthread_create(&t, NULL, speed, NULL)) { S_run = 0; no = "no thread"; } else pthread_detach(t); }
        if (no) tell("refused=%s", no); else say("speed test starts");
        return;
    }
    uint32_t h = H_ECHO; int topic = 0; if (ch == F4CH_MOD) { if (n < F4M_PRE) return; memcpy(&h, m, 4); topic = m[4]; m += F4M_PRE; n -= F4M_PRE; } else if (ch != F4CH_ECHO) return;
    const char *who = ch == F4CH_ECHO ? "echo" : "a mod that is not here";
    for (int i = 0; i < CLIENTS; i++) if (C[i].fd >= 0 && !C[i].off && hears(i, h)) { if (C[i].hash == h) who = C[i].name; if (f4link_put(C[i].fd, F4L_MSG, topic, 0, h, m, n)) hang_up(i); else k++; }
    static struct { uint32_t h; int64_t at; } told[8]; int o = 0; for (int i = 0; i < 8; i++) { if (told[i].at && told[i].h == h && ms() - told[i].at < 60000) return; if (told[i].at < told[o].at || told[i].h == h) o = i; }      /* one line per mod and minute */
    told[o].at = ms(); told[o].h = h; say("received for %s, topic %d, %d bytes, %d readers", who, topic, n, k);
}
static void result(void *u, uint32_t id, int ok) {
    (void)u; uint8_t v = ok;
    for (int k = 0; k < 2 * F4P_QUEUE; k++) if (W[k].id == id) { if (W[k].client >= 0) { C[W[k].client].wait--; C[W[k].client].bytes -= W[k].n; f4link_put(C[W[k].client].fd, F4L_RESULT, 0, W[k].cid, 0, &v, 1); } else say("message %u %s", id, ok ? "arrived" : "did not arrive"); W[k].id = 0; }
}
/* a mod keeps to what it said it needs, with 2 seconds in hand; a single bigger message is paid off afterwards */
static int credit(int i) {
    double r = C[i].need > 0 ? C[i].need * 1.25 : F4M_SMALL, cap = r * 2 < 4096 ? 4096 : r * 2; int64_t now = ms();
    C[i].credit += (now - C[i].at) * r / 1000; C[i].at = now; if (C[i].credit > cap) C[i].credit = cap;
    return C[i].credit > 0;
}
static int queue(int client, uint32_t cid, uint32_t mod, int topic, const uint8_t *d, int n, int urgent) {
    int k = 0; while (k < 2 * F4P_QUEUE && W[k].id) k++;
    if (k == 2 * F4P_QUEUE || !R.ok || B.mode == B_OFF || (client >= 0 && (C[client].off || C[client].state != F4M_RUNS || !credit(client) || C[client].wait >= F4M_WAIT || (C[client].wait && C[client].bytes + n > F4M_WAIT_BYTES)))) return 0;
    static uint8_t b[F4P_MAX_MSG]; int echo = mod == H_ECHO, p = echo ? 0 : F4M_PRE; if (mod == H_LINK || n < 0 || n > F4L_MAX) return 0;
    memcpy(b, &mod, 4); b[4] = topic; if (n) memcpy(b + p, d, n);
    uint32_t id = (urgent ? f4p_send_urgent : f4p_send)(P, echo ? F4CH_ECHO : F4CH_MOD, b, n + p, ms()); if (!id) return 0;
    W[k].id = id; W[k].cid = cid; W[k].client = client; W[k].n = n;
    if (client >= 0) { C[client].wait++; C[client].bytes += n; C[client].sent += n; C[client].credit -= n; }
    return 1;
}
/* the user's choice, kept over a restart; the answer says who is here, what they send and who has room */
static void keep(char *list, const char *m, int n, const char *file, const char *what) {
    if (n >= F4M_LIST || (n == (int)strlen(list) && !memcmp(list, m, n)) || memchr(m, 0, n)) return;
    memcpy(list, m, n); list[n] = 0; say("%s: %s", what, n ? list : "none");
    char tmp[256], to[256]; snprintf(to, sizeof to, "%s/%s", root, file); snprintf(tmp, sizeof tmp, "%s.new", to); FILE *f = n ? fopen(tmp, "we") : NULL;
    if (!n) unlink(to); else if (f) { int bad = fputs(list, f) < 0; if (!fclose(f) && !bad) rename(tmp, to); else unlink(tmp); }
}
static void kept(char *list, const char *file) { FILE *f = fopen(P_(file), "re"); if (!f) return; if (!fgets(list, F4M_LIST, f)) *list = 0; fclose(f); }
static void choice(const char *m, int n) {
    static int64_t at; int64_t now = ms(), w = at ? now - at : 0; static char s[64 * 60]; if (n < 4 || memcmp(m, "off=", 4)) return;
    m += 4; n -= 4; const char *t = memmem(m, n, ";top=", 5); int k = t ? (int)(t - m) : n; keep(offs, m, k, "state/mods_off", "switched off by the user"); if (t) keep(tops, t + 5, n - k - 5, "state/mods_top", "the user's order");
    rank(); k = snprintf(s, sizeof s, "%d;", plan.room); at = now;
    for (int r = 0; r < nrk; r++) { int i = RK[r].tag; k += snprintf(s + k, sizeof s - k, "%s:%d:%d:%d;", C[i].name, w > 0 ? (int)(C[i].sent * 1000 / w) : 0, C[i].need, RK[r].state); C[i].sent = 0; }
    f4p_send_urgent(P, F4CH_MODS, (uint8_t *)s, k, ms());
}
/* goes out now or not at all; within what the mod said it needs, and what all may send */
static void live(int i, const f4link_msg *m) {
    static double tokens; static int64_t at; int64_t now = ms(), t; int n = m->len - 8; uint8_t b[F4V_HDR + F4LIVE_MAX];
    if (n < 0 || n > F4LIVE_MAX || !R.ok || !*C[i].name) return;
    tokens += (double)(now - at) * B.rate / 1000; at = now; if (tokens > B.rate / 4.0 + 1000) tokens = B.rate / 4.0 + 1000;
    if (B.mode > B_CAREFUL || C[i].off || C[i].state != F4M_RUNS || !credit(i) || tokens < 0 || !__atomic_load_n(&answers, __ATOMIC_RELAXED)) return;
    memcpy(&t, m->data, 8); pthread_mutex_lock(&sm); n = f4v_data(b, m->topic, live_seq[i]++, C[i].hash, &VC, t, m->data + 8, n); pthread_mutex_unlock(&sm);
    static int64_t rt; if (!rt || now - rt > 1000) f4rt(1);
    rt = now; if (bus_tell(b, n)) return;
    __atomic_store_n(&live_at, now, __ATOMIC_RELAXED); tokens -= n; live_sum += n; C[i].credit -= n; C[i].sent += n; pthread_mutex_lock(&sm); T.out += n; pthread_mutex_unlock(&sm);
}
static void from_mod(int i) {
    static f4link_msg m; int r = f4link_recv(C[i].fd, &m, 0); if (!r) return;
    if (r < 0) { hang_up(i); return; }
    uint32_t id, mod; memcpy(&id, m.id, 4); memcpy(&mod, m.mod, 4); if (!mod) mod = C[i].hash;
    if (m.op == F4L_SUB) { if (C[i].nl < F4M_LISTEN && !hears(i, mod)) C[i].lis[C[i].nl++] = mod; if (mod == H_LINK && R.ok && B.at) tell_limit(i); }
    else if (m.op == F4L_NAME && !*C[i].name) { if (f4m_name(C[i].name, (char *)m.data, m.len)) { C[i].hash = f4link_hash(C[i].name); C[i].credit = 4096; C[i].at = ms(); rank(); } }
    else if (m.op == F4L_NEED && m.len < 16) { char t[16]; memcpy(t, m.data, m.len); t[m.len] = 0; C[i].need = atoi(t); if (C[i].need < 0 || C[i].need > 10000000) C[i].need = 0; rank(); }
    else if (m.op == F4L_LIVE) live(i, &m);
    else if ((m.op == F4L_PUB || m.op == F4L_URGENT) && !queue(i, id, mod, m.topic, m.data, m.len, m.op == F4L_URGENT)) { uint8_t no = 0; f4link_put(C[i].fd, F4L_RESULT, 0, id, 0, &no, 1); }
}
static void outbox(void) {
    static uint8_t b[F4L_MAX + 1]; DIR *d = opendir(P_("run/outbox")); struct dirent *e;
    while (d && (e = readdir(d))) {
        char p[400], who[F4M_NAME], *end, *c = strchr(e->d_name, ','); if (!c || !f4m_name(who, e->d_name, c - e->d_name)) continue;
        long topic = strtol(c + 1, &end, 10); if (end == c + 1 || *end != '.' || topic < 0 || topic > 255) continue;
        snprintf(p, sizeof p, "%s/%s", P_("run/outbox"), e->d_name); int f = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW); if (f < 0) continue;
        int n = read(f, b, sizeof b); close(f); unlink(p);
        say("outbox: %s, topic %ld, %d bytes: %s", who, topic, n, n >= 0 && n <= F4L_MAX && queue(-1, 0, f4link_hash(who), topic, b, n, 0) ? "queued" : R.ok ? "refused (too long, or the queue is full)" : "refused, no route set");
    }
    if (d) closedir(d);
}
static void allow_race(int x) {
    if (x == race_ok) return;
    race_ok = x; say("messages in Race Mode: %s", x ? "allowed" : "no");
    if (x) { int f = open(P_("state/race_ok"), O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (f >= 0) close(f); } else unlink(P_("state/race_ok"));
}
static void on_sig(int s) { (void)s; quit = 1; }

/* 1 = the silence began or ended */
static int race(void) {
    static int was = -2; static int64_t since; int l = video_level(); if (l != was) since = ms();
    int q = !race_ok && (l != 1 || ms() - since < SETTLE_MS);
#ifdef SIM
    if (l < 0 && !getenv("F4_SHM")) q = 0;
#endif
    if (l == was && q == quiet) return 0;
    if (l == 1 && q) ; else if (l == 2) say("Race Mode: %s", q ? "silent" : "the user allows messages"); else if (q) say("silent: %s", l < 0 ? "cannot tell whether Race Mode is on" : "no transmission mode from the goggles yet"); else say("transmission mode %d", l);
    int news = q != quiet; was = l; __atomic_store_n(&quiet, q, __ATOMIC_RELEASE); return news;
}

/* starts over, now without a route: the only way to give the address back */
static void restart(char **v) { v[1] = NULL; fflush(stdout); execv(v[0], v); say("restart: %s", strerror(errno)); _exit(1); }

int main(int argc, char **argv) {
    if (argc < 1) return 1;
    const char *r = getenv("F4_ROOT"); snprintf(root, sizeof root, "%s", r ? r : "/data/free04"); umask(077);
    signal(SIGPIPE, SIG_IGN); struct sigaction sa = { .sa_handler = on_sig }; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    for (int i = 0; i < CLIENTS; i++) C[i].fd = -1;
    read_route(argv); mkdir(P_("run/outbox"), 0700);
    if (R.join) { if (unlink(P_("state/link.conf")) || bus_open()) return 1; restart(argv); }
    if (R.ok) {
        if (R.ask && unlink(P_("state/link.conf"))) { say("cannot delete link.conf: not asking"); return 1; }
        if (R.ask) {
            if (!R.unplug) say("one question to 0x%04x %02x/%02x in %d s", R.host, R.set, R.id, R.wait);
            int go = !R.unplug || !wait_unplugged();
            for (int64_t end = ms() + R.wait * 1000LL; ms() < end && !quit; ) usleep(200000);
            if (quit) _exit(0);
            if (go && bus_open()) return 1;
            uint8_t a[1024]; char h[260] = ""; int n = go ? bus_ask(R.data, R.len, a, sizeof a) : 0;
            for (int i = 0; i < n && i < 128; i++) sprintf(h + 2 * i, "%02x", a[i]);
            if (!go) say("nothing was asked"); else say("asked 0x%04x %02x/%02x: %d %s", R.host, R.set, R.id, n, h);
            restart(argv);
        }
        if (bus_open()) return 1;
    }
    say(R.ok ? "route 0x%04x %02x/%02x" : "no route set: nothing is sent", R.host, R.set, R.id);
    f4p_config c = { .send = to_bus, .deliver = deliver, .result = result, .rto_ms = 1000, .tries = 15 }; int u = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (u < 0 || read(u, &c.session, 4) != 4) return 1;
    close(u); c.session |= 1; if (!(P = f4p_new(&c))) return 1;
    pthread_t t; if (R.ok) { if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sp) || pthread_create(&t, NULL, bus, NULL) || pthread_create(&t, NULL, clocks, NULL)) return 1; }

    struct sockaddr_un a; socklen_t al = f4link_addr(&a); int l = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (l < 0 || bind(l, (struct sockaddr *)&a, al) || listen(l, 4)) { say("socket: %s", strerror(errno)); return 1; }
    kept(offs, "state/mods_off"); kept(tops, "state/mods_top");
    race_ok = !access(P_("state/race_ok"), F_OK); if (R.ok) race();
    int64_t box = 0; int peer = -1;
    while (!quit) {
        struct pollfd p[CLIENTS + 2]; int ix[CLIENTS + 2], n = 0; p[n++] = (struct pollfd){ l, POLLIN, 0 };
        if (sp[0] >= 0) p[n++] = (struct pollfd){ sp[0], POLLIN, 0 };
        int first = n; for (int i = 0; i < CLIENTS; i++) if (C[i].fd >= 0) { ix[n] = i; p[n++] = (struct pollfd){ C[i].fd, POLLIN, 0 }; }
        poll(p, n, R.ok ? 40 : 1000);
        if (p[0].revents) { int fd = accept4(l, NULL, NULL, SOCK_CLOEXEC), i = 0; while (i < CLIENTS && C[i].fd >= 0) i++; if (fd >= 0 && i == CLIENTS) close(fd); else if (fd >= 0) { struct timeval tv = { 0, 200000 }; setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv); memset(&C[i], 0, sizeof C[i]); C[i].fd = fd; C[i].off = 1; } }
        for (int i = first; i < n; i++) if (p[i].revents && C[ix[i]].fd == p[i].fd) from_mod(ix[i]);
        uint8_t d[F4P_MAX_DGRAM]; int k; while (sp[0] >= 0 && (k = recv(sp[0], d, sizeof d, MSG_DONTWAIT)) > 0) f4p_input(P, d, k, ms());
        { int x = __atomic_exchange_n(&race_said, -1, __ATOMIC_ACQ_REL); if (x >= 0) { allow_race(x); race_at = ms(); } }
        static int64_t look; if (R.ok && (race() || ms() - look >= 200)) { look = ms(); int v = video_kbps(); if (v >= 0) { pthread_mutex_lock(&sm); if (!S_cap.n || v < S_cap.low) S_cap.low = v; S_cap.n++; S_cap.sum += v; pthread_mutex_unlock(&sm); }
            static int64_t judged; int n = 0, bad = 0, rtt = 0, was = B.mode;
            if (look - judged >= 1000) { judged = look; pthread_mutex_lock(&sm); n = J.n; bad = J.bad; rtt = n > bad ? (int)(J.sum / (n - bad) / 1000) : 0; memset(&J, 0, sizeof J); pthread_mutex_unlock(&sm); }
            int news = budget_step(&B, look, quiet ? 0 : share, __atomic_load_n(&answers, __ATOMIC_RELAXED), v, n, bad, rtt);
            static int64_t summed; if (look - summed >= 1000) { live_rate = summed ? (int)(live_sum * 1000LL / (look - summed)) : 0; live_sum = 0; summed = look; if (live_at && look - live_at > 2000) { live_at = 0; f4rt(0); } }
            int left = B.rate - live_rate; f4p_limit(P, left < 500 ? 500 : left, B.mode == B_FULL ? F4P_MAX_DGRAM : 220, B.mode >= B_URGENT);
            if (B.mode != was && (B.mode >= B_URGENT || was >= B_URGENT)) if (!quiet) say("%s: radio %d kbit/s, round trip %d ms, %d of %d lost", B.mode == B_OFF ? "messages are off" : B.mode == B_URGENT ? "weak link, only urgent messages" : "all messages again", v, rtt, bad, n);
            rank(); for (int i = 0; news && i < CLIENTS; i++) if (C[i].fd >= 0 && hears(i, H_LINK)) tell_limit(i); }
        static char line[200]; if (!*line && told(line)) say("speed: %s", line);
        if (*line && f4p_send_urgent(P, F4CH_SPEED, (uint8_t *)line, strlen(line), ms())) *line = 0;      /* queue full: again next time */
        if (R.ok && !quiet) f4p_tick(P, ms());
        if (ms() - box >= 1000) {
            box = ms(); outbox(); const f4p_stats *s = f4p_get_stats(P);
            if (R.ok && s->peer != peer) { peer = s->peer; say("link %s: sent %u, received %u, failed %u, resent %u, round trip %d ms", peer ? "up" : "down", s->sent, s->delivered, s->failed, s->retx, s->rtt_ms); }
        }
    }
    _exit(0);      /* the bus thread may be waiting inside DJI's library */
}
