/* SPDX-License-Identifier: AGPL-3.0-or-later
 * sdk/au_gyro.h and sdk/f4live.h without a radio */
#include "au_gyro.h"
#include "f4live.h"
static int bad; static void is(int ok, const char *s) { printf("%s gyro: %s\n", ok ? "ok  " : "FAIL", s); bad |= !ok; }
static double rnd(void) { return rand() / (double)RAND_MAX * 2 - 1; }
int main(void) {
    double worst = 0; for (int i = 0; i < 200000; i++) {
        double v[4], l = 0; for (int k = 0; k < 4; k++) { v[k] = i < 8 ? (k == i / 2) * (i % 2 ? -1. : 1.) : rnd(); l += v[k] * v[k]; }
        float q[4], r[4]; for (int k = 0; k < 4; k++) q[k] = (float)(v[k] / sqrt(l));
        au_gyro_unpack(au_gyro_pack(q), r); double a = 0, b = 0; for (int k = 0; k < 4; k++) { a += (q[k] - r[k]) * (q[k] - r[k]); b += (q[k] + r[k]) * (q[k] + r[k]); }
        a = 2 * sqrt(a < b ? a : b) * 57.3; if (a > worst) worst = a;
    }
    printf("     packing: wrong by %.6f degrees at most\n", worst); is(worst < 0.0005, "orientations survive packing");
    float a[4] = { 1, 0, 0, 0 }, b[4] = { cosf(.005f), 0, sinf(.005f), 0 }, r[3]; au_gyro_rate(a, b, 5000, r); is(fabsf(r[1] - 2) < .01f && fabsf(r[0]) < .001f, "turning speed");

    f4v_clock c = { 0 }; int64_t off = 0, real = -7123456789LL, t = 1000000; uint32_t un = 0; is(!f4v_offset(&c, &off, &un), "clocks unknown at first");
    for (uint32_t i = 1; i <= 40; i++) { uint8_t q[F4V_ANSWER] = { 0 }; int go = 1000 + rand() % 9000, back = 1000 + rand() % 9000; if (i % 8 == 0) go = 1000, back = 1200; f4v_ask(q, i); int64_t g = t + go + real; memcpy(q + 8, &g, 8); if (f4v_heard(&c, i, t, t + go + back, 5000, q, sizeof q)) is(0, "answer accepted"); if (!f4v_heard(&c, i + 1, t, t + 9, 5000, q, sizeof q)) is(0, "answer to another question refused"); t += 250000; }
    f4v_offset(&c, &off, &un); printf("     clocks: wrong by %lld us, said +-%u\n", (long long)(off - real), un); is(llabs(off - real) <= un && un <= 1100, "clocks matched, as sure as it says");

    { f4v_clock e = { 0 }; uint8_t q[F4V_ANSWER]; int64_t o, g = t + 7900 + real, x = t + 7900 + 5000; uint32_t u; f4v_ask(q, 1); memcpy(q + 8, &g, 8); memcpy(q + 16, &x, 8);      /* very uneven ways: 7.9 ms there, 0.1 ms back */
      is(!f4v_heard(&e, 1, t, t + 8000, 5000, q, sizeof q) && f4v_offset(&e, &o, &u) && o == real && u == F4V_EXACT, "the radio's clock: right however uneven the ways");
      x += 50000; memcpy(q + 16, &x, 8); is(!f4v_heard(&e, 1, t, t + 8000, 5000, q, sizeof q) && e.odd == 1 && f4v_offset(&e, &o, &u) && u == 4000, "one that cannot be right is not used");
      is(!f4v_heard(&e, 1, t, t + 8000, 5000, q, 16) && f4v_offset(&e, &o, &u) && u == 4000, "an answer without it still counts"); }
    uint8_t p[64]; f4v_seen s = { .mod = 5 }; f4live h; int n = f4v_data(p, 3, 65534, 5, &c, t, "abc", 3); is(n == F4V_HDR + 3 && f4v_is(p, n), "packet");
    f4v_take(&s, p, t + real + 4000, &h); is(llabs(h.t_us - (t + real)) <= un && abs((int)h.took_us - 4000) <= (int)un, "time and delay on the goggles' clock");
    int seq[] = { 65535, 1, 0, 2, 5 }; for (int i = 0; i < 5; i++) { f4v_data(p, 3, (uint16_t)seq[i], 5, &c, t, "abc", 3); f4v_take(&s, p, t + real + 5000 + i, &h); }
    is(h.lost == 2 && h.seq == 65541, "counts losses, over the end of the counter and out of order");
    f4v_data(p, 0, 9, 5, &c, t, "abc", 3); f4v_take(&s, p, t + real + 9000000, &h); is(h.lost == 0, "a new stream starts afresh");
    f4v_clock none = { 0 }; f4v_data(p, 0, 10, 5, &none, t, "abc", 3); f4v_take(&s, p, t + real + 9001000, &h); is(h.t_us == 0 && h.took_us == 0, "no time without matched clocks");
    /* what is missing: number, orientations in the message, step -> gap, all missed */
    { static const struct { int num, n, step, gap; unsigned missed; const char *s; } T[] = { { 65530, 5, 1000, 0, 0, "gyro: the first one misses nothing" }, { 65531, 5, 1000, 0, 0, "the next one neither" },
        { 65533, 5, 1000, 5, 5, "one message missing: 5 orientations" }, { 65532, 5, 1000, -1, 0, "it comes late: told, and not missing any more" }, { 1, 5, 1000, 15, 15, "over the end of the counter" },
        { 2, 1, 5000, 0, 15, "little room: only the newest, nothing missing" }, { 4, 1, 5000, 1, 16, "one of those missing" }, { 7, 1, 20000, 0, 16, "every fourth message, begun in between" }, { 11, 1, 20000, 0, 16, "every fourth message" }, { 19, 1, 20000, 1, 17, "one of those missing too" }, { 5019, 5, 1000, 24995, 25012, "after Race Mode: the whole pause" } };
      static f4link_msg m; static au_gyro g; for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
        memset(&m, 0, sizeof m); m.op = F4L_LIVE; uint32_t id = f4link_hash("au_gyro"); memcpy(m.mod, &id, 4); uint8_t *d = m.data + sizeof(f4live); f4live l = { .t_us = 1000000 }; memcpy(m.data, &l, sizeof l);
        uint16_t st = (uint16_t)T[i].step, nu = (uint16_t)T[i].num; d[0] = 2; d[1] = (uint8_t)T[i].n; memcpy(d + 2, &st, 2); memcpy(d + 12, &nu, 2); m.len = (int)sizeof l + AU_GYRO_HDR + 8 * T[i].n;
        int r = au_gyro_read(&m, &g); if (!r || g.gap != T[i].gap || g.missed != T[i].missed || g.step_us != T[i].step) printf("     gap %d, missed %u\n", g.gap, g.missed);
        is(r && g.gap == T[i].gap && g.missed == T[i].missed && g.step_us == T[i].step, T[i].s); } }
    /* one delay: a camera that turns by 500 degrees/s, messages of 5, one of them missing */
    { static au_gyro_track k; au_gyro g = { .n = 5 }; double w = 500 / 57.29578 / 2e6, far = 0, near = 0; float q[4]; int ah, most = 0, r = 0, st[3] = { 0 }; is(!au_gyro_at(&k, 5, q, &ah), "no orientation before any came");
      for (int m = 0; m < 200; m++) {
        if (m != 100) { for (int i = 0; i < 5; i++) { int64_t t = 1000000 + m * 5000 + i * 1000; g.s[i] = (au_gyro_step){ t, { (float)cos(w * t), 0, (float)sin(w * t), 0 } }; } au_gyro_add(&k, &g); }
        for (int d = 0; d < 5000 && m; d += 250) { int64_t t = 1000000 + m * 5000 + 4000 + 5500 + d - AU_GYRO_DELAY; r = au_gyro_at(&k, t, q, &ah); st[r]++; double e = 2 * 57.29578 * fabs(asin(q[2] * cos(w * t) - q[0] * sin(w * t))); if (r == 1 && e > near) near = e; if (r == 2 && e > far) far = e; if (ah > most) most = ah; } }
      printf("     one delay: %d measured, %d predicted up to %d us ahead, wrong by %.4f and %.4f degrees\n", st[1], st[2], most, near, far); is(!st[0] && st[1] && st[2] && near < .01 && far < .02 && most > 8000, "always an orientation, also over a gap");
      int64_t z = 1000000 + 199 * 5000 + 4000; is(au_gyro_at(&k, z + 20000, q, &ah) == 2 && !au_gyro_at(&k, z + 20001, q, &ah), "but none is made up for long"); is(!au_gyro_at(&k, z - 100000, q, &ah), "nor for long ago");
      g.s[0].t_us = z - 500; g.n = 1; unsigned n = k.n; au_gyro_add(&k, &g); is(k.n == n, "a late one does no harm"); }
    return bad;
}
