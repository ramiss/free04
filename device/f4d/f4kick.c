/* SPDX-License-Identifier: AGPL-3.0-or-later
 * f4kick <command>: has DJI's log service (dji_blackbox) run one shell line, over the unit's own message bus, the same
 * request that the installer sends over USB. Why: what starts at power-on lives in SELinux domain start_dji_system,
 * which may not read the radio's state; what this service starts lives in dji_services, which may.
 * 0 = taken. Uses the address 0x1204 for a moment: before the link mod starts, which has the same one. */
#include "duss.h"
#include <unistd.h>
int main(int c, char **v) {
    uint8_t q[260] = { 1, 2, 0 }, a[64]; duss d = { 0 }; char e[160]; if (c != 2) return 2;
    int n = snprintf((char *)q + 4, 256, "foo;(%s)", v[1]); if (n > 255) { puts("command too long"); return 2; }      /* why this form: core/duml.js */
    q[3] = (uint8_t)n; alarm(8);
    if (duss_open(&d, "perception_service", "perception_agent", NULL, e, sizeof e)) { printf("bus: %s\n", e); return 1; }
    int r = duss_ask(&d, 0x1d00, 0x19, 0x31, q, 4 + n + 1, 3000, a, sizeof a);
    printf("answer: %d, status %d\n", r, r > 0 ? a[0] : -1); fflush(stdout); _exit(r > 0 && !a[0] ? 0 : 1);
}
