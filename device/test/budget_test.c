/* SPDX-License-Identifier: AGPL-3.0-or-later */
#include "../../mods/link/src/budget.h"
#include "f4mods.h"
#include <assert.h>
#include <stdio.h>
static budget B; static int64_t T = 1000; static int S = 4;
static void run(int msec, int up, int cap, int n, int bad, int rtt) { for (int64_t e = T + msec; T < e; T += 200) budget_step(&B, T, S, up, cap, n, bad, rtt); }
int main(void) {
    run(3000, 1, -1, 50, 0, 10); assert(B.mode == B_CAREFUL && B.rate == BUDGET_MIN);           /* offer unknown */
    run(400, 1, 9600, 50, 0, 14); assert(B.mode == B_FULL && B.rate < 30000);                  /* rises slowly */
    run(3000, 1, 9600, 50, 0, 14); assert(B.rate == 48000);                                    /* low power mode */
    run(3000, 1, 125000, 50, 0, 10); assert(B.rate == BUDGET_MAX);                             /* recording */
    run(200, 1, 9300, 50, 0, 10); assert(B.rate == 46500);                                     /* recording ends: down at once */
    run(200, 1, 2500, 50, 0, 10); assert(B.mode == B_URGENT && B.rate == BUDGET_MIN);
    run(1600, 1, 9600, 50, 0, 10); assert(B.mode == B_URGENT); run(3000, 1, 9600, 50, 0, 10); assert(B.mode == B_FULL && B.rate == 48000);
    run(200, 1, 9600, 50, 0, 60); assert(B.mode == B_CAREFUL && B.rate == 24000);              /* slow answers */
    run(5000, 1, 9600, 50, 1, 14); assert(B.mode == B_FULL);                                   /* a single lost one is nothing */
    run(200, 1, 9600, 8, 3, 14); assert(B.mode == B_URGENT);                                   /* losses */
    run(3000, 0, 125000, 3, 3, 0); assert(B.mode == B_CAREFUL && B.rate == BUDGET_MIN);        /* no goggles: the offer is stale */
    B = (budget){ 0 }; int said = 0; for (int i = 0; i < 500; i++, T += 200) said += budget_step(&B, T, S, 1, 8900 + i * 397 % 1300, 50, 0, 14);
    printf("told mods %d times in 100 s of a normal link\n", said); assert(said < 12);
    S = 1; run(4000, 1, 9600, 50, 0, 10); assert(B.mode == B_FULL && B.rate == 12000); run(4000, 1, 9600, 50, 0, 60); assert(B.rate == 8000);
    run(3000, 1, 2000, 50, 0, 10); assert(B.mode == B_URGENT && B.rate == 2500);               /* the cap also holds over a weak link */
    S = 0; run(1000, 1, 125000, 50, 0, 10); assert(B.mode == B_OFF && !B.rate);
    S = 3; run(5000, 1, 9600, 50, 0, 10); assert(B.mode == B_FULL && B.rate == 36000);
    assert(budget_share(36000, 9600) == 3 && budget_share(36001, 9600) == 4 && budget_share(500, 9600) == 1 && budget_share(500, -1) == 0);
    budget_plan p = { 0 }; assert(budget_room(&p, 1000, 3, 9600) == 36000); assert(budget_room(&p, 2000, 3, 4000) == 36000);      /* a dip */
    assert(budget_room(&p, 4000, 3, 9600) == 36000 && budget_room(&p, 8000, 3, 4000) == 36000 && budget_room(&p, 9100, 3, 4000) == 15000);      /* it lasts */
    assert(budget_room(&p, 9200, 3, 9600) == 36000 && budget_room(&p, 9300, 1, 9600) == 12000 && budget_room(&p, 9400, 0, 9600) == 0);      /* the slider counts at once */
    f4m_place r[] = { { .name = "small", .need = 1000 }, { .name = "mic", .need = 9000 }, { .name = "gyro", .need = 90000 }, { .name = "Audio", .need = 30000 }, { .name = "off", .need = 5000, .off = 1 }, { .name = "quiet" } };
    f4m_rank(r, 6, "gyro,mic,gone,off", 36000); const char *want[] = { "gyro", "mic", "off", "Audio", "quiet", "small" }; int st[] = { F4M_TOO_BIG, F4M_RUNS, F4M_OFF, F4M_WAITS, F4M_RUNS, F4M_RUNS };
    for (int i = 0; i < 6; i++) assert(!strcmp(r[i].name, want[i]) && r[i].state == st[i]);
    assert(r[3].left == 27000 && r[5].left == 27000);
    puts("budget ok"); return 0;
}
