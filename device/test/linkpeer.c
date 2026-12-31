/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Plays the goggles for link_test.sh: answers questions on $F4_SIM like AU Comms does, drops
 * some of them, echoes channel 2 and prints the rest. linkpeer send <ch> <text> / urgent <ch> <text> / listen <ch>: a mod. */
#include "f4link.h"
#include "f4mods.h"
#include "f4peer.h"
#include "f4probe.h"
#include <fcntl.h>
#include <pthread.h>
#include <time.h>
static f4peer *P; static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
/* the tests' numbers: 1 recname, 2 echo, 3 au_stats, 4 link, 5 speed test, 6 list of mods; from 7 a topic of "Test mod" */
static const char *const NAME[] = { 0, "recname", "echo", "au_stats", "link" };
static int number(uint32_t h, int topic) { for (int i = 1; i < 5; i++) if (h == f4link_hash(NAME[i])) return i; return topic; }
static uint32_t to(int num, const char *t) { uint8_t b[400]; uint32_t h = f4link_hash(num < 5 ? NAME[num] : "Test mod"); int n = strlen(t); memcpy(b, &h, 4); b[4] = num < 5 ? 0 : num; memcpy(b + 5, t, n); return f4peer_send(P, F4CH_MOD, b, n + 5, ms()); }
static void got(void *u, int ch, const uint8_t *m, int n) { (void)u; if (ch == F4CH_MOD) { uint32_t h; memcpy(&h, m, 4); ch = number(h, m[4]); m += 5; n -= 5; } if (ch == F4CH_ECHO) f4peer_send(P, ch, m, n, ms()); else printf("goggles got %d: %.*s\n", ch, n > 200 ? 200 : n, (const char *)m); fflush(stdout); }
static f4probe B; static pthread_mutex_t bm = PTHREAD_MUTEX_INITIALIZER;
static uint32_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000000ULL + t.tv_nsec / 1000); }
static int loss;
static void *serve(void *x) {      /* one of the O4's threads; the first byte 1: wants no answer */
    int fd = (int)(intptr_t)x, n; uint8_t q[1100], o[1 + F4B_MAX];
    while ((n = recv(fd, q, sizeof q, 0)) > 0) {
        o[0] = 0;
        if (f4b_is(q + 1, n - 1)) { pthread_mutex_lock(&bm); int r = f4probe_input(&B, q + 1, n - 1, us(), o + 1); pthread_mutex_unlock(&bm); if (!q[0]) send(fd, o, r + 1, MSG_NOSIGNAL); continue; }
        if (getenv("F4_COUNT")) { int f = open(getenv("F4_COUNT"), O_WRONLY | O_CREAT | O_APPEND, 0600); if (write(f, ".", 1) != 1) exit(9); close(f); }
        if (rand() % 100 < loss) continue;
        int r = f4peer_answer(P, q + 1, n - 1, o + 1, F4PEER_ANSWER, ms()); if (rand() % 100 < loss) continue;
        send(fd, o, r + 1, MSG_NOSIGNAL);
    }
    close(fd); return NULL;
}
/* like AU Comms: tells the share the user allows, again and again */
static void *ask(void *u) { (void)u; char t[20]; int n = snprintf(t, sizeof t, "share=%s", getenv("F4_SHARE")); for (;; usleep(400000)) f4peer_send_urgent(P, F4CH_LINK, (const uint8_t *)t, n, ms()); return NULL; }
int main(int c, char **v) {
    static f4link_msg m; setvbuf(stdout, NULL, _IOLBF, 0);
    if (c == 3 || c == 4) {        /* send/listen */
        int ch = atoi(v[2]), fd = f4link_open(getenv("F4_NAME") ? getenv("F4_NAME") : "Test mod"); if (fd < 0) return 1;
        const char *who = ch < 5 ? NAME[ch] : "Test mod"; if (ch < 5) f4link_listen(fd, who);
        uint32_t h = f4link_hash(who);
        if (c == 4 && !strcmp(v[1], "need")) { f4link_need(fd, atoi(v[3])); sleep(2); return 0; }
        if (c == 4) { static char big[F4L_MAX]; int n = atoi(v[3]); if (n > 0) { memset(big, 'x', n); f4link_put(fd, F4L_PUB, ch, 7, h, big, n); } else f4link_put(fd, !strcmp(v[1], "urgent") ? F4L_URGENT : F4L_PUB, ch, 7, h, v[3], strlen(v[3])); }
        time_t end = time(NULL) + 15; int need = c == 4 ? 1 + (ch == F4CH_ECHO) : 1;
        while (need && time(NULL) < end) if (f4link_recv(fd, &m, 500) == 1) { if (m.op == F4L_RESULT) printf("result %d\n", m.data[0]); else { uint32_t from; memcpy(&from, m.mod, 4); printf("mod got %d: %d bytes %.40s\n", number(from, m.topic), m.len, (char *)m.data); } need--; }
        return need;
    }
    loss = c > 1 ? atoi(v[1]) : 0; f4p_config k = { .deliver = got, .session = 0x1234567 + getpid() * 2, .bytes_per_s = 40000 }; P = f4peer_new(&k);
    struct sockaddr_un a = { .sun_family = AF_UNIX }; snprintf(a.sun_path, sizeof a.sun_path, "%s", getenv("F4_SIM")); unlink(a.sun_path);
    int l = socket(AF_UNIX, SOCK_SEQPACKET, 0); bind(l, (struct sockaddr *)&a, sizeof a); listen(l, 4);
    to(20, "from goggles");
    if (getenv("F4_ASK")) to(3, getenv("F4_ASK"));
    if (getenv("F4_ASK")) f4peer_send(P, F4CH_LINK, (const uint8_t *)"?", 1, ms());
    if (getenv("F4_SHARE")) { pthread_t t; if (pthread_create(&t, NULL, ask, NULL)) return 1; }
    if (getenv("F4_SPEED")) f4peer_send(P, F4CH_SPEED, (const uint8_t *)"go", 2, ms());
    for (int fd; (fd = accept(l, NULL, NULL)) >= 0; ) { pthread_t t; if (!pthread_create(&t, NULL, serve, (void *)(intptr_t)fd)) pthread_detach(t); }
}
