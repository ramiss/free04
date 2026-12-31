/* SPDX-License-Identifier: AGPL-3.0-or-later
 * recname: watches DCIM on the internal memory and the SD card, and sends as "recname", topic 0
 *   {"rec":1,"file":"DJI_001/DJI_20261230132419_0001_D.MP4"}   when a video appears, and every 5 s while it grows
 *   {"rec":0,"file":"..."}                                     when it stopped growing
 * Uses folder events and file sizes only (the O4's clock may be wrong); opens no video. */
#include "f4link.h"
#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>

#define WATCHES 64
static struct { int wd; char dir[300]; } W[WATCHES]; static int nw, ino;
static char cur[480], name[160]; static long long size = -1; static time_t grew, sent; static time_t tried; static int rec, fd = -1; static uint32_t id;
static time_t now(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec; }
static int is_video(const char *n) { size_t l = strlen(n); if (l < 5 || l > 100 || strcasecmp(n + l - 4, ".MP4")) return 0; for (; *n; n++) if (!isalnum((unsigned char)*n) && !strchr("._-", *n)) return 0; return 1; }
static long long size_of(const char *p) { struct stat s; return stat(p, &s) || !S_ISREG(s.st_mode) ? -1 : (long long)s.st_size; }
static void follow(const char *dir, const char *file) {
    const char *f = strrchr(dir, '/'); snprintf(cur, sizeof cur, "%s/%s", dir, file); snprintf(name, sizeof name, "%.40s/%.100s", f ? f + 1 : "", file); size = size_of(cur); grew = now();
}
/* connected all the time, so that the user sees the mod in the list before the first recording */
static void join(void) { if (fd < 0 && (!tried || now() - tried >= 3)) { tried = now(); fd = f4link_open("recname"); } }
static void tell(void) {
    char j[260]; int n = snprintf(j, sizeof j, "{\"rec\":%d,\"file\":\"%s\"}", rec, name); sent = now();
    tried = 0; join();
    if (fd >= 0 && f4link_send_urgent(fd, 0, ++id, j, n)) { close(fd); fd = -1; }
}
static void state(int r) { rec = r; printf("%s %s\n", r ? "recording" : "finished", name); fflush(stdout); tell(); }
/* watch every <base>/<volume>/DCIM/<folder>; the first time, follow the last video by name: it may be growing already */
static void watch(const char *base, int first) {
    DIR *v = opendir(base); struct dirent *a, *b, *c; char p[300], last[300] = "", lastf[256] = "";
    while (v && (a = readdir(v))) {
        if (*a->d_name == '.' || snprintf(p, sizeof p, "%s/%.60s/DCIM", base, a->d_name) >= (int)sizeof p) continue;
        DIR *d = opendir(p);
        while (d && (b = readdir(d))) {
            if (*b->d_name == '.' || snprintf(p, sizeof p, "%s/%.60s/DCIM/%.60s", base, a->d_name, b->d_name) >= (int)sizeof p) continue;
            int wd = inotify_add_watch(ino, p, IN_CREATE | IN_MOVED_TO | IN_ONLYDIR), i = 0; if (wd < 0) continue;
            while (i < nw && W[i].wd != wd) i++;
            if (i < nw) continue;
            if (nw == WATCHES) { inotify_rm_watch(ino, wd); continue; }
            W[nw].wd = wd; snprintf(W[nw++].dir, sizeof W[0].dir, "%s", p);
            DIR *e = opendir(p);          /* a new folder may have got its first video before we looked */
            while (e && (c = readdir(e))) if (is_video(c->d_name) && strcmp(c->d_name, lastf) > 0) { snprintf(lastf, sizeof lastf, "%s", c->d_name); snprintf(last, sizeof last, "%s", p); }
            if (e) closedir(e);
        }
        if (d) closedir(d);
    }
    if (v) closedir(v);
    if (*last && (first || !rec)) follow(last, lastf);
}
int main(void) {
    const char *base = getenv("F4_MEDIA"); if (!base) base = "/mnt/media_rw";
    signal(SIGPIPE, SIG_IGN); static f4link_msg m; if ((ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) < 0) return 1;
    watch(base, 1);
    for (int turn = 1;; turn++) {
        struct pollfd p = { ino, POLLIN, 0 }; poll(&p, 1, 1000);
        char b[4096] __attribute__((aligned(8))); ssize_t n;
        while ((n = read(ino, b, sizeof b)) > 0) for (char *q = b; q < b + n; ) {
            struct inotify_event *e = (void *)q; q += sizeof *e + e->len; int i = 0; while (i < nw && W[i].wd != e->wd) i++;
            if (i == nw) continue;
            if (e->mask & IN_IGNORED) { W[i] = W[--nw]; continue; }      /* folder or card gone */
            if (e->len && is_video(e->name)) { if (rec) state(0); follow(W[i].dir, e->name); state(1); }
        }
        join(); if (turn % 3 == 0) watch(base, 0);
        if (*cur) {
            long long z = size_of(cur); time_t s = now();
            if (z >= 0 && z != size) { grew = s; size = z; if (!rec) state(1); }
            if (rec && (z < 0 || s - grew >= 5)) state(0); else if (rec && s - sent >= 5) tell();
        }
        while (fd >= 0) { int r = f4link_recv(fd, &m, 0); if (!r) break; if (r < 0) { close(fd); fd = -1; } }
    }
}
