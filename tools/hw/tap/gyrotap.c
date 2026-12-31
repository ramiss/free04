/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Bench test, not part of a release. Loaded into DJI's camera program beside DJI's own add-on library (LD_PRELOAD), it
 * copies every message with motion samples (02/f7, docs/data.md) into a file in RAM and passes it on unchanged. It
 * looks at one single call: the creation of the bus client 0x0206. Whatever is not exactly as expected, it leaves alone. */
#include "gyrotap.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef TAP_FILE
#define TAP_FILE "/dev/socket/free04-gyro/ring"
#endif
typedef struct __attribute__((packed)) { uint32_t id; uint8_t pad[12]; uint32_t len; uint8_t data[]; } msg;      /* as duss_msg */
typedef int (*handler)(void *client, msg *m, void *user);
typedef struct { handler fn; void *a, *b; } entry;
typedef struct { void *x0, *rt; uint16_t host; uint8_t pad[6]; entry **table; uint32_t *count; uint32_t sets; } attr;
_Static_assert(__builtin_offsetof(attr, host) == 16 && __builtin_offsetof(attr, table) == 24 && __builtin_offsetof(attr, count) == 32 && __builtin_offsetof(attr, sets) == 40 && sizeof(entry) == 24, "layout");
static handler real_fn; static tap_ring *R;

static int tapped(void *client, msg *m, void *user) {
    tap_ring *r = R;
    if (r && m && m->len <= TAP_LEN) {
        struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); uint32_t n = __atomic_load_n(&r->n, __ATOMIC_RELAXED); tap_slot *s = &r->s[n % TAP_SLOTS];
        s->at = t.tv_sec * 1000000LL + t.tv_nsec / 1000; s->len = m->len; memcpy(s->d, m->data, m->len);
        __atomic_store_n(&r->n, n + 1, __ATOMIC_RELEASE);
    }
    return real_fn(client, m, user);
}
__attribute__((visibility("default"))) int duss_event_create_client_with_attribution(void *a, void **client) {
    static int (*real)(void *, void **); if (!real) real = (int (*)(void *, void **))dlsym(RTLD_NEXT, "duss_event_create_client_with_attribution");
    if (!real) return -1;
    attr *q = a;
    if (q && q->host == 0x0206 && q->table && q->count && q->sets > 2 && q->sets < 0x100 && q->table[2] && q->count[2] == 0xf8 && q->table[2][0xf7].fn && q->table[2][0xf7].fn != tapped) {
        int f = open(TAP_FILE, O_RDWR | O_CLOEXEC | O_NOFOLLOW); struct stat s; void *p = MAP_FAILED;
        if (f >= 0) { if (!fstat(f, &s) && s.st_size == (off_t)sizeof(tap_ring)) p = mmap(NULL, sizeof(tap_ring), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); close(f); }
        if (p != MAP_FAILED) { R = p; R->clients++; real_fn = q->table[2][0xf7].fn; __atomic_thread_fence(__ATOMIC_SEQ_CST); q->table[2][0xf7].fn = tapped; }
    }
    return real(a, client);
}
