/* SPDX-License-Identifier: AGPL-3.0-or-later
 * The video comes first: how much our own messages may use, decided five times a second from what the radio
 * offers the video (video.h) and from the round trips of our questions. No I/O: device/test/budget_test.c.
 * Measured on a Pro .0800 (docs/hardware-log.md): the radio takes our data out of the video's share, about one
 * for one. 1 % is about 12 KB/s in low power mode and 150 KB/s at full power; 400 KB/s is the most ever tested.
 * WEAK_KBPS, SLOW_MS and the loss limits are careful guesses until there is a test at long range. */
#include <stdint.h>
#define BUDGET_MAX 400000        /* bytes per second */
#define BUDGET_MIN 8000          /* at most this with a weak link, or while the radio's offer is unknown */
#define WEAK_KBPS 3000
#define SLOW_MS 40
#define HOLD_MS 2000             /* how long it stays careful after the last bad sign */
enum { B_FULL, B_CAREFUL, B_URGENT, B_OFF };        /* the share; less, small packets; only urgent messages; none */
typedef struct { int rate, mode, told; int64_t weak, slow, at; } budget;

#define GUESS_KBPS 5000          /* the offer, while it is unknown */
/* share: how much of the video's share the user allows, %; 0 = nothing. That is also the most the video can lose.
 * cap: kbit/s, -1 unknown. n questions in the last window, bad of them unanswered, average round trip in ms (n = 0:
 * no new window). up: the goggles answer. Returns 1 when mods should hear about it. */
static int budget_step(budget *b, int64_t now, int share, int up, int cap, int n, int bad, int rtt) {
    int mode = b->mode; if (!b->at) { b->weak = b->slow = -HOLD_MS; b->mode = mode = B_CAREFUL; b->at = now; }
    if (up && ((cap >= 0 && cap < WEAK_KBPS) || (bad >= 3 && bad * 4 >= n) || (n > bad && rtt >= 100))) b->weak = now;
    if ((bad >= 2 && bad * 10 >= n) || (n > bad && rtt >= SLOW_MS)) b->slow = now;
    int known = cap >= 0 && up; int64_t want = (known ? cap : GUESS_KBPS) * 5LL * share / 4;            /* % of kbit/s in bytes/s */
    int64_t low = want < BUDGET_MIN ? want : BUDGET_MIN;               /* never more than the user allows */
    b->mode = share <= 0 ? B_OFF : up && now - b->weak < HOLD_MS ? B_URGENT : !known || now - b->slow < HOLD_MS ? B_CAREFUL : B_FULL;
    if (b->mode == B_CAREFUL) want /= 2;
    if (want > BUDGET_MAX) want = BUDGET_MAX;
    if (want < low || !known || b->mode == B_URGENT) want = low;
    int64_t up_by = want * (now - b->at) / 2000; b->at = now;          /* down at once, up again within 2 s */
    b->rate = want <= b->rate ? (int)want : b->rate + up_by < want ? (int)(b->rate + up_by) : (int)want;
    if (b->mode == mode && b->told && b->rate <= b->told * 5 / 4 && b->rate >= b->told * 3 / 4) return 0;
    b->told = b->rate; return 1;
}
/* What the mods may plan with: the user's share of the offer without its short dips, so that nobody is stopped and
 * started all the time. More counts at once, less only after 5 s. */
typedef struct { int room, share; int64_t ok; } budget_plan;
static int budget_room(budget_plan *p, int64_t now, int share, int cap) {
    int64_t want = (cap > 0 ? cap : GUESS_KBPS) * 5LL * share / 4; if (want > BUDGET_MAX) want = BUDGET_MAX;
    if (want * 10 >= p->room * 9LL) p->ok = now;
    if (want > p->room || share != p->share || now - p->ok > 5000) { p->room = (int)want; p->share = share; p->ok = now; }
    return p->room;
}
/* The share that would carry `bytes` per second, %, rounded up */
static int budget_share(int bytes, int cap) { return cap > 0 ? (int)((bytes * 4LL + cap * 5LL - 1) / (cap * 5LL)) : 0; }
