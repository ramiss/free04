/* SPDX-License-Identifier: AGPL-3.0-or-later
 * For a thread that has to wake up in time: in low power mode the O4 let ours wait up to 30 ms. The lowest real-time priority is above all
 * normal programs and below DJI's own real-time threads. A thread that then runs 0.2 s without a pause is ended by the kernel. */
#ifndef F4RT_H
#define F4RT_H
#include <sched.h>
#include <sys/resource.h>
static inline int f4rt(int on) {
    struct rlimit r = { 200000, 400000 }; if (on && setrlimit(RLIMIT_RTTIME, &r)) return -1;
    struct sched_param p = { .sched_priority = on ? 1 : 0 }; return sched_setscheduler(0, on ? SCHED_FIFO | SCHED_RESET_ON_FORK : SCHED_OTHER, &p);
}
#endif
