/* SPDX-License-Identifier: AGPL-3.0-or-later
 * f4d: runs each mod as its own process and makes sure DJI's software always wins.
 *   - a mod gets a low priority, a memory limit, no core dumps, and dies first when memory runs out
 *   - 3 crashes in 120 s switch a mod off for this boot, and for good after two such boots
 *   - if DJI's camera service restarts twice in a minute, or free memory stays low, all mods stop
 *   - healthy for 35 s: the failure count is cleared (mods.sh pauses or rolls back after 2 failures)
 * Usage: f4d <root> <release>. Stops when <root>/run/stop appears. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#define MAX_MODS 64
#ifndef HEALTH_S
#define HEALTH_S 35
#endif
#define CRASHES 3
#ifndef CRASH_WINDOW_S
#define CRASH_WINDOW_S 120
#endif
#define LOG_BYTES (256 * 1024)
#define MOD_LOG_BYTES (128 * 1024)
#define LINES_PER_S 80

typedef struct {
    char id[40], bin[260], args[260];
    int mem_mb, off, pid, fd, log, len, lines, dropped, backoff, proven;
    double started, next, crash[CRASHES], sec;
    char buf[512];
} mod;
static mod M[MAX_MODS];
static int n_mods, log_fd = -1;
static char root[128], rel[96];
static volatile sig_atomic_t quit;

static double now(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static char *P(const char *fmt, ...) {
    static char b[4][400]; static int k; char *o = b[k++ & 3]; int n = snprintf(o, 400, "%s/", root);
    va_list a; va_start(a, fmt); vsnprintf(o + n, 400 - n, fmt, a); va_end(a); return o;
}
static void put(const char *path, const char *text) {   /* atomic */
    char t[420]; snprintf(t, sizeof t, "%s.new", path);
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (fd < 0) return;
    int ok = write(fd, text, strlen(text)) == (ssize_t)strlen(text) && !fsync(fd); close(fd);
    if (ok) rename(t, path); else unlink(t);
}
static int num(const char *path) { char b[16] = ""; int fd = open(path, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0; if (read(fd, b, 15) < 0) b[0] = 0; close(fd); return atoi(b); }
/* f4d's own lines go to log/mods.log, a mod's to log/mod.<id>.log, so that a talkative mod can't push out the rest.
 * Each is two files (the older one is .1) of LOG_BYTES or MOD_LOG_BYTES, never more. */
static void logto(int *fd, const char *file, long max, const char *who, const char *fmt, va_list a) {
    struct stat st; struct timespec w; struct tm tm; char b[680]; clock_gettime(CLOCK_REALTIME, &w); localtime_r(&w.tv_sec, &tm);
    int n = strftime(b, 32, "%Y-%m-%d %H:%M:%S", &tm); n += snprintf(b + n, sizeof b - n, " [%.2f] %s: ", now(), who);
    n += vsnprintf(b + n, sizeof b - n - 1, fmt, a);
    if (n > (int)sizeof b - 2) n = sizeof b - 2;
    b[n++] = '\n';
    if (*fd < 0) *fd = open(P("log/%s", file), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (*fd >= 0 && !fstat(*fd, &st) && st.st_size + n > max) { close(*fd); *fd = -1; rename(P("log/%s", file), P("log/%s.1", file)); }
    if (*fd < 0) *fd = open(P("log/%s", file), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (*fd >= 0 && write(*fd, b, n) < 0) { /* full disk: nothing to do */ }
}
static void logline(const char *who, const char *fmt, ...) { va_list a; va_start(a, fmt); logto(&log_fd, "mods.log", LOG_BYTES, who, fmt, a); va_end(a); }
static void modline(mod *m, const char *fmt, ...) { char f[60]; snprintf(f, sizeof f, "mod.%s.log", m->id); va_list a; va_start(a, fmt); logto(&m->log, f, MOD_LOG_BYTES, m->id, fmt, a); va_end(a); }
static void state(mod *m, const char *s) { put(P("run/mod.%s", m->id), s); }

static int good_id(const char *s) { if (!*s || *s == '.' || strlen(s) > 32) return 0; for (; *s; s++) if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789_-", *s)) return 0; return 1; }
static void load(void) {
    DIR *d = opendir(P("v/%s/mods", rel)); struct dirent *e;
    while (d && (e = readdir(d)) && n_mods < MAX_MODS) {
        if (!good_id(e->d_name)) continue;
        FILE *f = fopen(P("v/%s/mods/%s/mod.conf", rel, e->d_name), "re"); char l[260]; if (!f) continue;
        mod *m = &M[n_mods]; memset(m, 0, sizeof *m); snprintf(m->id, sizeof m->id, "%s", e->d_name); m->mem_mb = 16; m->fd = m->log = -1; m->backoff = 1;
        while (fgets(l, sizeof l, f)) {
            l[strcspn(l, "\r\n")] = 0;
            if (!strncmp(l, "bin=", 4) && !strchr(l + 4, '/')) snprintf(m->bin, sizeof m->bin, "%s", l + 4);
            else if (!strncmp(l, "args=", 5)) snprintf(m->args, sizeof m->args, "%s", l + 5);
            else if (!strncmp(l, "mem_mb=", 7)) { m->mem_mb = atoi(l + 7); if (m->mem_mb < 4) m->mem_mb = 4; if (m->mem_mb > 64) m->mem_mb = 64; }
        }
        fclose(f);
        if (!*m->bin) { logline("f4d", "%s: mod.conf names no program", m->id); continue; }
        m->off = !access(P("state/off/%s", m->id), F_OK);
        state(m, m->off ? "off" : "starting"); n_mods++;
    }
    if (d) closedir(d);
}
static void start(mod *m) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return;
    char bin[440]; const char *x = getenv("F4_BIN");       /* the runnable copies, see mods.sh */
    if (x) snprintf(bin, sizeof bin, "%.100s/%s/%s", x, m->id, m->bin); else snprintf(bin, sizeof bin, "%s", P("v/%s/mods/%s/bin/%s", rel, m->id, m->bin));
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); m->next = now() + 10; return; }
    if (!pid) {
        setsid(); signal(SIGPIPE, SIG_DFL);
        int nul = open("/dev/null", O_RDWR); dup2(nul, 0); dup2(p[1], 1); dup2(p[1], 2);
        struct rlimit r;
#define LIM(what, v) (r.rlim_cur = r.rlim_max = (v), setrlimit(what, &r))
        LIM(RLIMIT_DATA, (rlim_t)m->mem_mb << 20); LIM(RLIMIT_CORE, 0); LIM(RLIMIT_NOFILE, 256 /* the linker holds every library open while loading; DJI's need over 64 */); LIM(RLIMIT_FSIZE, 4 << 20);
        setpriority(PRIO_PROCESS, 0, 10);
        /* DJI's programs have -1000 (never), so ours still go first. Not 12 or more: then the kernel kills already below 64 MB of file
         * cache, which is normal on the standard O4 with its 376 MB. From 6 on it waits until cache and free memory are both below 16 MB. */
        int o = open("/proc/self/oom_score_adj", O_WRONLY); if (o >= 0) { if (write(o, "11", 2) < 0) {} close(o); }
        char *av[18], *s = m->args; int n = 0; av[n++] = bin;
        for (char *t; n < 17 && (t = strsep(&s, " ")); ) if (*t) av[n++] = t;
        av[n] = NULL; setenv("F4_ROOT", root, 1); setenv("F4_MOD", m->id, 1);
        execv(bin, av); dprintf(2, "cannot start %s: %s", bin, strerror(errno)); _exit(127);
    }
    close(p[1]); fcntl(p[0], F_SETFL, O_NONBLOCK);
    if (m->fd >= 0) close(m->fd);
    m->fd = p[0]; m->pid = pid; m->started = now(); m->len = m->proven = 0;
    logline("f4d", "%s started, pid %d", m->id, pid); state(m, m->crash[0] ? "restarted" : "running");      /* restarted: runs, but crashed before */
}
static void drain(mod *m) {   /* the mod's stdout and stderr, line by line, rate limited */
    char b[512]; ssize_t n;
    while ((n = read(m->fd, b, sizeof b)) > 0) for (ssize_t i = 0; i < n; i++) {
        if (b[i] != '\n' && m->len < 400) { m->buf[m->len++] = b[i]; continue; }
        m->buf[m->len] = 0; m->len = 0; double t = now();
        if (t - m->sec >= 1) { if (m->dropped) modline(m, "(%d lines dropped)", m->dropped); m->sec = t; m->lines = m->dropped = 0; }
        if (++m->lines > LINES_PER_S) m->dropped++; else if (*m->buf) modline(m, "%s", m->buf);
    }
    if (n == 0) { close(m->fd); m->fd = -1; }
}
static void exited(mod *m, int st) {
    double t = now(); if (m->fd >= 0) drain(m);
    kill(-m->pid, SIGKILL); m->pid = 0;      /* whatever it left behind */
    if (WIFSIGNALED(st)) logline("f4d", "%s died from signal %d after %.0f s", m->id, WTERMSIG(st), t - m->started);
    else logline("f4d", "%s ended with %d after %.0f s", m->id, WEXITSTATUS(st), t - m->started);
    if (WIFEXITED(st) && !WEXITSTATUS(st)) { m->off = 1; state(m, "finished"); return; }
    memmove(m->crash + 1, m->crash, sizeof m->crash - sizeof *m->crash); m->crash[0] = t;
    if (m->crash[CRASHES - 1] && t - m->crash[CRASHES - 1] < CRASH_WINDOW_S) {
        char b[16]; int k = num(P("state/bad.%s", m->id)) + 1; snprintf(b, sizeof b, "%d", k); put(P("state/bad.%s", m->id), b);
        m->off = 1; state(m, "crashed");
        if (k >= 2) { mkdir(P("state/off"), 0700); put(P("state/off/%s", m->id), "crashed"); unlink(P("state/bad.%s", m->id)); }
        logline("f4d", "%s crashed %d times: off %s", m->id, CRASHES, k >= 2 ? "until you turn it on again" : "for this boot"); return;
    }
    m->next = t + m->backoff; m->backoff = m->backoff < 16 ? m->backoff * 2 : 16; state(m, "restarting");
}
static void reap(void) { int st, pid; while ((pid = waitpid(-1, &st, WNOHANG)) > 0) for (int i = 0; i < n_mods; i++) if (M[i].pid == pid) exited(&M[i], st); }
static void stop_all(const char *why) {
    logline("f4d", "stopping all mods: %s", why);
    for (int i = 0; i < n_mods; i++) { if (M[i].pid) kill(-M[i].pid, SIGTERM); M[i].off = 1; }
    for (double end = now() + 3; now() < end; ) {
        int left = 0; for (int i = 0; i < n_mods; i++) if (M[i].pid) { if (waitpid(M[i].pid, NULL, WNOHANG) == M[i].pid) { kill(-M[i].pid, SIGKILL); M[i].pid = 0; } else left++; }
        if (!left) break;
        usleep(50000);
    }
    for (int i = 0; i < n_mods; i++) { if (M[i].pid) { kill(-M[i].pid, SIGKILL); waitpid(M[i].pid, NULL, 0); M[i].pid = 0; } state(&M[i], "stopped"); }
}
static int mem_free_mb(void) {
    const char *p = getenv("F4_MEMINFO"); FILE *f = fopen(p ? p : "/proc/meminfo", "re"); char l[128]; int v = -1;
    while (f && fgets(l, sizeof l, f)) if (sscanf(l, "MemAvailable: %d", &v) == 1) break;
    if (f) fclose(f);
    return v < 0 ? -1 : v / 1024;
}
static int camera_running(void) {   /* 1 running, 0 not, -1 unknown */
    char v[96] = "";
#ifdef __ANDROID__
    __system_property_get("init.svc.dji_camera3", v);
#else
    const char *p = getenv("F4_CAMERA"); int fd = p ? open(p, O_RDONLY | O_CLOEXEC) : -1; if (fd >= 0) { if (read(fd, v, 90) < 0) v[0] = 0; close(fd); }
#endif
    return !*v ? -1 : !strncmp(v, "running", 7);
}
static void on_sig(int s) { (void)s; quit = 1; }

int main(int c, char **v) {
    if (c != 3) return 2;
    snprintf(root, sizeof root, "%s", v[1]); snprintf(rel, sizeof rel, "%s", v[2]);
    umask(077); signal(SIGPIPE, SIG_IGN); signal(SIGTERM, on_sig); signal(SIGINT, on_sig); signal(SIGHUP, SIG_IGN);
    char pid[16]; snprintf(pid, sizeof pid, "%d", getpid()); put(P("run/f4d.pid"), pid);
    load(); logline("f4d", "release %s, %d mods", rel, n_mods);
    double t0 = now(), slow = 0, cam_fall[2] = { 0, 0 }; int healthy = 0, low = 0, cam = 1, least = 85; const char *why = NULL;
    while (!why) {
        struct pollfd pf[MAX_MODS]; int ix[MAX_MODS], n = 0;
        for (int i = 0; i < n_mods; i++) if (M[i].fd >= 0) { pf[n].fd = M[i].fd; pf[n].events = POLLIN; ix[n++] = i; }
        poll(pf, n, 250);
        for (int i = 0; i < n; i++) if (pf[i].revents) drain(&M[ix[i]]);
        reap(); double t = now();
        for (int i = 0; i < n_mods; i++) {
            mod *m = &M[i];
            if (!m->off && !m->pid && t >= m->next) start(m);
            if (m->pid && !m->proven && t - m->started > CRASH_WINDOW_S) { m->proven = 1; m->backoff = 1; state(m, "running"); unlink(P("state/bad.%s", m->id)); }
        }
        if (quit) why = "asked by signal";
        else if (!access(P("run/stop"), F_OK)) why = "asked";
        int now_cam = camera_running();
        if (now_cam == 0 && cam == 1) { cam_fall[1] = cam_fall[0]; cam_fall[0] = t; logline("f4d", "DJI's camera service went down"); if (cam_fall[1] && t - cam_fall[1] < 60) why = "DJI's camera service keeps restarting"; }
        if (now_cam >= 0) cam = now_cam;
        if (t - slow >= 2) { slow = t; int mb = mem_free_mb(); if (mb >= 0 && mb <= least - 5) { least = mb; logline("f4d", "free memory down to %d MB", mb); } low = mb >= 0 && mb < 40 ? low + 1 : 0; if (low >= 3) why = "free memory below 40 MB"; }
        if (!healthy && t - t0 >= HEALTH_S && cam == 1) {
            healthy = 1; put(P("state/modfails"), "0"); unlink(P("state/trial")); unlink(P("state/modrun")); unlink(P("state/modcuts")); logline("f4d", "healthy");
        }
    }
    int asked = !strncmp(why, "asked", 5);
    if (asked) put(P("state/modfails"), "0");      /* a stop from the host or a restart is not a failure; note it before time runs out */
    unlink(P("state/modrun"));      /* judged: from here a power cut changes nothing */
    stop_all(why);
    if (!asked && healthy) put(P("state/modfails"), "1");
    unlink(P("run/f4d.pid")); unlink(P("run/stop"));
    return 0;
}
