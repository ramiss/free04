/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Two ends over a link that loses, repeats, reorders and damages datagrams, on a simulated clock. */
#include "f4proto.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NQ 1024
typedef struct { uint8_t d[F4P_MAX_DGRAM]; int len, to; int64_t at; } pkt;
static pkt Q[NQ]; static int64_t T; static int loss, damage, dup, down, bytes;
typedef struct { int side, got, ok, bad, ch, len; uint8_t last[F4P_MAX_MSG]; } end;
static int chance(int pct) { return rand() % 100 < pct; }
static int tx(void *u, const uint8_t *d, int n) {
    end *e = u; if (down) return -1;
    bytes += n;
    for (int k = 0; k < 1 + chance(dup); k++) {
        if (chance(loss)) continue;
        int i = 0; while (i < NQ && Q[i].len) i++;
        assert(i < NQ); memcpy(Q[i].d, d, n); Q[i].len = n; Q[i].to = !e->side; Q[i].at = T + 5 + rand() % 60;
        if (chance(damage)) Q[i].d[rand() % n] ^= 1 << rand() % 8;
    }
    return 0;
}
static void rx(void *u, int ch, const uint8_t *m, int n) { end *e = u; e->got++; e->ch = ch; e->len = n; memcpy(e->last, m, n); }
static void res(void *u, uint32_t id, int ok) { end *e = u; (void)id; if (ok) e->ok++; else e->bad++; }
static f4p *P[2]; static end E[2];
static void run(int ms) { for (int64_t stop = T + ms; T < stop; T += 10) { for (int i = 0; i < NQ; i++) if (Q[i].len && Q[i].at <= T) { int n = Q[i].len; Q[i].len = 0; if (P[Q[i].to]) f4p_input(P[Q[i].to], Q[i].d, n, T); } for (int s = 0; s < 2; s++) if (P[s]) f4p_tick(P[s], T); } }
static f4p *mk(int side, uint32_t session, int rate) { f4p_config c = { .send = tx, .deliver = rx, .result = res, .user = &E[side], .bytes_per_s = rate, .tries = 40, .session = session }; memset(&E[side], 0, sizeof E[side]); E[side].side = side; return f4p_new(&c); }
static void reset(int rate) { for (int s = 0; s < 2; s++) { f4p_free(P[s]); P[s] = mk(s, 100 + rand() % 60000 * 2 + s, rate); } memset(Q, 0, sizeof Q); }

int main(void) {
    static uint8_t m[F4P_MAX_MSG + 1]; int sizes[] = { 0, 1, 199, 200, 201, 400, 5000, 32768 };
    srand(7);
    for (unsigned i = 0; i < sizeof m; i++) m[i] = rand();
    for (int bad = 0; bad <= 30; bad += 15) for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        loss = bad; damage = bad / 3; dup = bad; reset(40000);
        assert(f4p_send(P[0], 5, m, sizes[k], T)); assert(f4p_send(P[1], 6, m + 1, 77, T)); run(60000);
        assert(E[1].got == 1 && E[1].ch == 5 && E[1].len == sizes[k] && !memcmp(E[1].last, m, sizes[k]));
        assert(E[0].got == 1 && E[0].ch == 6 && E[0].len == 77 && E[0].ok == 1 && E[1].ok == 1 && !E[0].bad);
    }
    loss = 20; damage = 0; dup = 20; reset(40000);              /* order and exactly once, over many messages */
    for (int i = 0; i < 300; i++) { m[0] = i; while (!f4p_send(P[0], 1, m, 1 + i, T)) run(100); }
    run(60000); assert(E[1].got == 300 && E[0].ok == 300 && E[1].last[0] == (uint8_t)299);

    loss = dup = 0; reset(4000); run(3000); bytes = 0;           /* the rate limit holds */
    f4p_send(P[0], 1, m, 20000, T); run(5000); printf("bytes in 5 s at 4000/s: %d\n", bytes); assert(bytes < 24000 && bytes > 15000);

    reset(40000); down = 1; f4p_send(P[0], 1, m, 100, T); run(20000); /* link not up yet: waits, does not give up */
    assert(!E[0].bad); down = 0; run(2000); assert(E[0].ok == 1 && E[1].got == 1);

    reset(8000); f4p_send(P[0], 1, m, 16000, T); run(1000);      /* the receiver restarts half way */
    f4p_free(P[1]); P[1] = mk(1, 999999, 8000); run(20000); assert(E[1].got == 1 && E[1].len == 16000 && !memcmp(E[1].last, m, 16000) && E[0].ok == 1);

    reset(40000); f4p_free(P[1]); P[1] = NULL; f4p_send(P[0], 1, m, 100, T); run(60000); assert(E[0].bad == 1 && !f4p_get_stats(P[0])->peer);
    P[1] = mk(1, 5, 40000);
    assert(!f4p_send(P[0], 1, m, F4P_MAX_MSG + 1, T));
    for (int i = 0; i < F4P_QUEUE; i++) assert(f4p_send(P[0], 1, m, 1, T));
    assert(!f4p_send(P[0], 1, m, 1, T));
    for (int i = 0; i < 100000; i++) {                           /* garbage with a valid start never crashes */
        uint8_t g[F4P_MAX_DGRAM]; int n = rand() % 120; for (int j = 0; j < n; j++) g[j] = rand();
        if (n > 4) { g[0] = 'F'; g[1] = '4'; g[2] = 1; g[3] = rand() % 4; }
        f4p_input(P[1], g, n, T);
    }
    loss = damage = dup = 0; reset(8000);                        /* urgent overtakes; the rest waits while held, and then arrives */
    f4p_send(P[0], 1, m, 20000, T); run(500); f4p_send_urgent(P[0], 2, m, 50, T); run(500); assert(E[1].got == 1 && E[1].ch == 2);
    run(5000); assert(E[1].got == 2 && E[1].len == 20000);
    f4p_limit(P[0], 8000, 220, 1); f4p_send(P[0], 1, m, 100, T); f4p_send_urgent(P[0], 2, m, 60, T); run(30000); assert(E[1].got == 3 && E[1].ch == 2 && !E[0].bad);
    f4p_send(P[0], 1, m, 3000, T); f4p_limit(P[0], 40000, 1000, 0); f4p_send(P[0], 3, m, 3000, T); run(3000); assert(E[1].got == 6 && E[1].ch == 3 && E[1].len == 3000 && !memcmp(E[1].last, m, 3000));
    f4p_free(P[0]); f4p_free(P[1]); puts("f4proto ok"); return 0;
}
