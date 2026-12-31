/* SPDX-License-Identifier: AGPL-3.0-or-later
 * A small client for DJI's message bus (libduml_frwk.so, loaded at run time). Structures and call order
 * from tinkerglass device/core/hub/{duss.h,mcu_duss.c}. Header only; one client per process. */
#ifndef F4_DUSS_H
#define F4_DUSS_H
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct __attribute__((packed)) { uint32_t msg_id; uint16_t machine, host, attrib, pad0, seq, pad1; uint32_t len; uint8_t data[]; } duss_msg;
#define DUSS_ID(set, id) (((uint32_t)(set) << 16) | (uint16_t)(id))
#define DUSS_ACK 0x0040
#define DUSS_SEQ 0x1000
typedef struct { void *client; uint16_t host, seq; int (*sync)(void *, duss_msg *, uint32_t, void *, uint32_t *); int (*send)(void *, duss_msg *); } duss;

typedef struct { int (*req)(void *client, duss_msg *m, void *user); void *ack; uint32_t flags, pad; void *user, *reserved; } duss_cmd;
static void (*duss_hear)(duss_msg *m);      /* set before duss_open: gets the messages of the list `quiet`, on DJI's thread */
static int duss_quiet(void *c, duss_msg *m, void *u) { (void)c; (void)u; if (duss_hear && m) duss_hear(m); return 0; }
/* Joins the bus as `service`/`role` of /system/etc/dji.json. 0, or -1 with the reason in err. */
static inline int duss_open(duss *d, const char *service, const char *role, const uint32_t *quiet, char *err, int cap) {
    static uint8_t sketch[0xd0] __attribute__((aligned(16))), rt[0x810] __attribute__((aligned(16))), a1[0x778] __attribute__((aligned(16))), a2[0x3bc] __attribute__((aligned(16)));
    void *l = dlopen("/system/lib64/libduml_frwk.so", RTLD_NOW); if (!l) { snprintf(err, cap, "%s", dlerror()); return -1; }
#define F(ret, name, ...) ret (*name)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))dlsym(l, "duss_" #name); if (!name) { snprintf(err, cap, "no duss_" #name); return -1; }
    F(int, sketch_initialize, void *) F(const char *, sketch_get_config_file_name, void)
    F(int, mb_create_route_table, const char *, const char *, const char *, uint16_t *, void *) F(void, mb_destroy_route_table, void *)
    F(int, event_create_client, void *, uint16_t, void *, void *, void *, void **) F(int, event_register_dynamic_command_with_user_data, void *, int, uint32_t, duss_cmd *) F(int, event_start_client, void *)
    F(int, event_send_sync_v2, void *, duss_msg *, uint32_t, void *, uint32_t *) F(int, event_send, void *, duss_msg *)
#undef F
    const char *cfg = sketch_get_config_file_name(); uint64_t five = 5; uint32_t k = 0x100;
    memcpy(sketch, &five, 8); memcpy(sketch + 8, &k, 4); memcpy(sketch + 0xa8, &cfg, 8); sketch[0xbc] = 1;
    struct sigaction s[3]; int sig[3] = { SIGTERM, SIGINT, SIGHUP };          /* the framework installs its own handlers */
    for (int i = 0; i < 3; i++) sigaction(sig[i], NULL, &s[i]);
    int r = sketch_initialize(sketch);
    for (int i = 0; i < 3; i++) sigaction(sig[i], &s[i], NULL);
    if (r) { snprintf(err, cap, "initialize: %d", r); return -1; }
    if ((r = mb_create_route_table(cfg, service, role, &d->host, rt))) { snprintf(err, cap, "routes of %s/%s: %d", service, role, r); return -1; }
    r = event_create_client(rt, d->host, a1, a2, NULL, &d->client); 
    /* messages DJI sends to this address anyway: without a handler the library answers "unknown command" */
    static duss_cmd q = { .req = duss_quiet }; for (; !r && quiet && *quiet; quiet++) r = event_register_dynamic_command_with_user_data(d->client, *quiet >> 16, *quiet & 0xffff, &q);
    if (!r) r = event_start_client(d->client);
    mb_destroy_route_table(rt);
    if (r) { snprintf(err, cap, "client 0x%04x: %d", d->host, r); return -1; }
    d->sync = event_send_sync_v2; d->send = event_send; return 0;
}
/* Several threads may ask and tell at the same time. Asks `host` and waits for the answer. Its length (first byte: DJI's return code), or DJI's error (< 0). */
static inline int duss_ask(duss *d, uint16_t host, int set, int id, const void *data, int len, int timeout_ms, uint8_t *ans, int cap) {
    uint8_t b[0x14 + 1024] __attribute__((aligned(8))), a[0x14 + 1024] __attribute__((aligned(8))); duss_msg *m = (duss_msg *)b, *r = (duss_msg *)a; uint32_t n = sizeof a;
    if (len < 0 || len > 1024) return -1;
    memset(b, 0, 0x14); memset(a, 0, 0x14); m->msg_id = DUSS_ID(set, id); m->host = host; m->attrib = DUSS_ACK | DUSS_SEQ; m->seq = __atomic_fetch_add(&d->seq, 1, __ATOMIC_RELAXED); m->len = len; if (len) memcpy(m->data, data, len);
    int e = d->sync(d->client, m, (uint32_t)timeout_ms * 1000, r, &n); if (e) return e < 0 ? e : -e;
    if (r->len > 1024 || (int)r->len > cap) return -2;
    memcpy(ans, r->data, r->len); return (int)r->len;
}
/* Sends without wanting an answer, as DJI does with its own steady streams. 0 = handed over, which says nothing about arriving. */
static inline int duss_tell(duss *d, uint16_t host, int set, int id, const void *data, int len) {
    uint8_t b[0x14 + 1024] __attribute__((aligned(8))); duss_msg *m = (duss_msg *)b; if (len < 0 || len > 1024) return -1;
    memset(b, 0, 0x14); m->msg_id = DUSS_ID(set, id); m->host = host; m->attrib = DUSS_SEQ; m->seq = __atomic_fetch_add(&d->seq, 1, __ATOMIC_RELAXED); m->len = len; if (len) memcpy(m->data, data, len);
    return d->send(d->client, m);
}
#endif
