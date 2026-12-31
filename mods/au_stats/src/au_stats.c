/* SPDX-License-Identifier: AGPL-3.0-or-later
 * au_stats (AU Stats): CPU, memory, storage and temperature, only read, never stored on flash.
 *   web page   every 2 s as the NAME of an empty file in $F4_BIN/au_stats/now (RAM). An ADB shell may list that
 *              folder but not read files in it, so the name is the message.
 *   goggles    as "au_stats", topic 0, only when asked:
 *                {"once":1}                 one answer
 *                {"every":500,"for":10}     every 500 ms for 10 s; ask again before that to go on
 *              Limits: 200 ms at least, 60 s at most. Several mods may ask: the fastest request that
 *              is still running counts, and every answer reaches all that listen.
 * Text: up=s,cpu=%,f4cpu=%,mem=freeMB/totalMB,f4mem=KB,data=freeMB/totalMB,rec=freeMB/totalMB,temp=C
 *       f4data=KB (all of free04 on flash)
 *       chip=C,radio=C,amp=C,flash=C,board=C  temperatures from DJI's log, about every 6 s; one that DJI does not measure
 *       at the moment is left out. motor=<n>: 0 = DJI says the motors are off, other values not seen yet
 *       lowpower=1: low power mode, 0: full power. What DJI's radio manager set, from the same log; left out if it says neither
 *       gyro=<n>: DJI's number for the kind of gyro chip, from the camera's log; gyro_chip=<name>: the part, if known
 *       model=<n>: the unit, 5305 = O4 Air Unit Pro, 530 = O4 Air Unit (the digits of DJI's product name)
 * A value that can't be read is left out. rec is missing while USB shares the storage with a computer: then
 * reclast=freeMB/totalMB is the last reading since power-on, recage=s how old it is. */
#include "f4link.h"
#include <dirent.h>
#include <fcntl.h>
#include <mntent.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#define LINE 380      /* bytes per answer, with some to spare */
static int once;
static const char *syslog_ = "/blackbox/system/system.log", *proc = "/proc", *thermal = "/sys/class/thermal"; static char dir[160], shown[400];
static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static int slurp(const char *path, char *b, int cap) { int fd = open(path, O_RDONLY | O_CLOEXEC); if (fd < 0) return -1; int n = read(fd, b, cap - 1); close(fd); b[n < 0 ? 0 : n] = 0; return n; }

/* CPU time since the last call. Two askers would shorten each other's window, so each has its own. */
typedef struct { long long total, idle, own; } cpu;
static int fields(const char *p, char *b, int cap, int *ppid, long long *ticks, long *rss) {   /* /proc/<pid>/stat */
    char path[64], *e; snprintf(path, sizeof path, "%s/%s/stat", proc, p); long long u, s;
    if (slurp(path, b, cap) <= 0 || !(e = strrchr(b, ')'))) return -1;
    if (sscanf(e + 1, " %*c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lld %lld %*d %*d %*d %*d %*d %*d %*u %*u %ld", ppid, &u, &s, rss) != 4) return -1;
    *ticks = u + s; return 0;
}
static void own(long long *ticks, long *kb) {    /* f4d and the mods it started */
    char b[1024]; int f4d = getppid(), pp; long long t; long r; struct dirent *e; DIR *d = opendir(proc); *ticks = 0; *kb = 0;
    while (d && (e = readdir(d))) { int pid = atoi(e->d_name); if (pid <= 1 || fields(e->d_name, b, sizeof b, &pp, &t, &r)) continue; if (pid == f4d || (pp == f4d && f4d > 1)) { *ticks += t; *kb += r * (sysconf(_SC_PAGESIZE) / 1024); } }
    if (d) closedir(d);
}
static int put(char *o, int n, int cap, const char *f, long a, long b) { int k = snprintf(o + n, cap - n, f, n ? "," : "", a, b); return k < 0 || n + k >= cap ? n : n + k; }
static int space(const char *path, long *f, long *t) { struct statvfs s; if (statvfs(path, &s) || !s.f_blocks) return -1; *f = (long)((unsigned long long)s.f_bavail * s.f_frsize >> 20); *t = (long)((unsigned long long)s.f_blocks * s.f_frsize >> 20); return 0; }
static long tree(int at, const char *name, int depth) {   /* KB in use below a folder */
    struct stat s; if (fstatat(at, name, &s, AT_SYMLINK_NOFOLLOW)) return 0;
    long kb = s.st_blocks / 2; if (!S_ISDIR(s.st_mode) || depth > 6) return kb;
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); if (fd < 0) return kb;
    DIR *d = fdopendir(fd); struct dirent *e; if (!d) { close(fd); return kb; }
    while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) kb += tree(fd, e->d_name, depth + 1);
    closedir(d); return kb;
}
/* temperatures and motor state, from the end of DJI's own log; read at most every 3 s */
static int dji(char *o, int n, int cap) {
    static const char *const key[5][2] = { { "e3t_temperature_group", "%schip=%ld" }, { "s2_temperature_group", "%sradio=%ld" }, { "rf_temperature_group", "%samp=%ld" }, { "nand_temperature_group", "%sflash=%ld" }, { "ntc_temperature_group", "%sboard=%ld" } };
    static long t[5], motor, level = -1; static int64_t at, seen; static char b[48 << 10];
    if (!at || ms() - at >= 3000) {
        at = ms(); struct stat s; int fd = open(syslog_, O_RDONLY | O_CLOEXEC); ssize_t r = -1;
        if (fd >= 0) { if (!fstat(fd, &s)) r = pread(fd, b, sizeof b - 1, s.st_size > (off_t)sizeof b - 1 ? s.st_size - (off_t)sizeof b + 1 : 0); close(fd); }
        if (r > 0) {
            b[r] = 0; char *p = b, *q; int any = 0;
            for (int i = 0; i < 5; i++) { q = NULL; for (p = b; (p = strstr(p, key[i][0])); p++) q = p; if (q && sscanf(q + strlen(key[i][0]), ", %*d<-> %ld", &t[i]) == 1) any = 1; }
            for (q = NULL, p = b; (p = strstr(p, "motor_status ")); p++) q = p;
            if (q) { motor = atol(q + 13); any = 1; }
            for (q = NULL, p = b; (p = strstr(p, "agent_type SDR, power_level ")); p++) q = p;      /* 0 full, 1 low power mode, 5 off (USB). Written at every change and every few seconds */
            if (q) { level = atol(q + 28); any = 1; }
            if (any) seen = at;
        }
    }
    if (!seen || ms() - seen > 20000) return n;      /* old values are no values */
    for (int i = 0; i < 5; i++) if (t[i] > 0 && t[i] < 2000) n = put(o, n, cap, key[i][1], (t[i] + 5) / 10, 0);
    if (level == 0 || level == 1) n = put(o, n, cap, "%slowpower=%ld", level, 0);
    return put(o, n, cap, "%smotor=%ld", motor, 0);
}
/* DJI's number for the gyro chip. It can't change, so: looked for every 30 s until found, newest log first; -1 not known */
static int gyro(void) {
    static int kind = -1; static int64_t at; static char b[(64 << 10) + 1]; const char *base = getenv("F4_CAMLOG"); if (!base) base = "/blackbox/camera/log/cam.log";
    if (kind >= 0 || (at && ms() - at < 30000)) return kind;
    at = ms();
    for (int k = 0; k < 2 && kind < 0; k++) {
        char p[200]; snprintf(p, sizeof p, "%.190s%s", base, k ? ".1" : ""); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) continue;
        off_t o = 0; ssize_t r;
        while ((r = pread(fd, b, sizeof b - 1, o)) > 0) {
            int v; b[r] = 0; for (ssize_t i = 0; i < r; i++) if (!b[i]) b[i] = ' ';
            for (char *q = b; (q = strstr(q, "info is valid 1, imu_type ")); q++) if (sscanf(q + 26, "%d", &v) == 1 && v >= 0 && v < 1000) kind = v;
            if (r < (ssize_t)sizeof b - 1) break;
            o += r - 64;      /* a line across two pieces */
        }
        close(fd);
    }
    return kind;
}
/* "e3t_za5305" -> 5305; 0 = not known */
static int model(void) {
    char v[128] = ""; const char *e = getenv("F4_PRODUCT"), *z;
#ifdef __ANDROID__
    __system_property_get("ro.product.device", v);
#endif
    z = strstr(e ? e : v, "za"); return z ? atoi(z + 2) : 0;
}
/* The names are ours, from the owners of the units. 0 is known on the standard O4 only: there it is the part that the Pro calls 2 */
static const char *chip(int kind) { return kind == 2 || (kind == 0 && model() == 530) ? "ICM-40609-D" : kind == 1 ? "MPU-6600" : NULL; }
static int measure(cpu *c, char *o, int cap) {
    char b[4096], p[200], *q; long f, t, kb; long long v[8] = { 0 }, ticks; int n = put(o, 0, cap, "%sup=%ld", ms() / 1000, 0);
    own(&ticks, &kb); snprintf(p, sizeof p, "%s/stat", proc);
    if (slurp(p, b, sizeof b) > 0 && sscanf(b, "cpu %lld %lld %lld %lld %lld %lld %lld %lld", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) >= 4) {
        long long total = 0; for (int i = 0; i < 8; i++) total += v[i];
        long long dt = total - c->total, idle = v[3] + v[4];
        if (c->total && dt > 0) { n = put(o, n, cap, "%scpu=%ld", (long)(100 * (dt - (idle - c->idle)) / dt), 0); if (ticks >= c->own) n = put(o, n, cap, "%sf4cpu=%ld", (long)(100 * (ticks - c->own) / dt), 0); }
        c->total = total; c->idle = idle; c->own = ticks;
    }
    snprintf(p, sizeof p, "%s/meminfo", proc);
    if (slurp(p, b, sizeof b) > 0 && (q = strstr(b, "MemTotal:")) && sscanf(q, "MemTotal: %ld", &t) == 1 && (q = strstr(b, "MemAvailable:")) && sscanf(q, "MemAvailable: %ld", &f) == 1) n = put(o, n, cap, "%smem=%ld/%ld", f >> 10, t >> 10);
    n = put(o, n, cap, "%sf4mem=%ld", kb, 0);
    static long used; static int64_t used_at; const char *root = getenv("F4_ROOT");
    if (!used_at || ms() - used_at > 30000) { used_at = ms(); used = tree(AT_FDCWD, root ? root : "/data/free04", 0); }
    n = put(o, n, cap, "%sf4data=%ld", used, 0); if (!space(root ? root : "/data", &f, &t)) n = put(o, n, cap, "%sdata=%ld/%ld", f, t);
    snprintf(p, sizeof p, "%s/mounts", proc); FILE *m = setmntent(p, "re"); struct mntent *e; long rf = 0, rt = 0;   /* internal and card together */
    while (m && (e = getmntent(m))) if (!strncmp(e->mnt_dir, "/mnt/media_rw/", 14) && !space(e->mnt_dir, &f, &t)) { rf += f; rt += t; }
    if (m) endmntent(m);
    static long lf, lt; static int64_t lat;
    if (rt) { n = put(o, n, cap, "%srec=%ld/%ld", rf, rt); lf = rf; lt = rt; lat = ms(); }
    else if (lt) { n = put(o, n, cap, "%sreclast=%ld/%ld", lf, lt); n = put(o, n, cap, "%srecage=%ld", (ms() - lat) / 1000, 0); }
    DIR *d = opendir(thermal); struct dirent *z; long hot = -1000;
    while (d && (z = readdir(d))) if (!strncmp(z->d_name, "thermal_zone", 12)) { snprintf(p, sizeof p, "%s/%.40s/temp", thermal, z->d_name); if (slurp(p, b, 32) > 0) { long x = atol(b); if (x > 1000 || x < -1000) x /= 1000; if (x > -50 && x < 200 && x > hot) hot = x; } }
    if (d) closedir(d);
    n = dji(o, n, cap); if (gyro() >= 0) n = put(o, n, cap, "%sgyro=%ld", gyro(), 0);
    if (chip(gyro())) { snprintf(b, sizeof b, "%%sgyro_chip=%s", chip(gyro())); n = put(o, n, cap, b, 0, 0); }
    if (model() > 0) n = put(o, n, cap, "%smodel=%ld", model(), 0);
    if (hot > -1000) n = put(o, n, cap, "%stemp=%ld", hot, 0);
    return n;
}
static void show(const char *s) {     /* rename: the folder never holds half a reading */
    char a[600], b[600], name[400]; snprintf(name, sizeof name, "%s", s); for (char *p = name; *p; p++) if (*p == '/') *p = '_';
    snprintf(b, sizeof b, "%s/%.250s", dir, name);
    if (*shown) snprintf(a, sizeof a, "%s/%.250s", dir, shown); else { snprintf(a, sizeof a, "%s/.new", dir); int fd = open(a, O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (fd < 0) return; close(fd); }
    if (!rename(a, b)) snprintf(shown, sizeof shown, "%s", name); else *shown = 0;
}
static long number(const char *s, const char *key) { const char *p = strstr(s, key); return p ? strtol(p + strlen(key), NULL, 10) : -1; }

int main(void) {
    const char *x = getenv("F4_BIN"), *t; static f4link_msg m; char s[400]; int fd = -1, n; uint32_t id = 0; cpu web = { 0 }, gog = { 0 };
    if ((t = getenv("F4_PROC"))) proc = t;
    if ((t = getenv("F4_THERMAL"))) thermal = t;
    if ((t = getenv("F4_SYSLOG"))) syslog_ = t;
    signal(SIGPIPE, SIG_IGN); snprintf(dir, sizeof dir, "%s/au_stats", x ? x : "/dev/socket/free04");
    /* the mod's own program folder has the same name: readings go into a folder below it */
    mkdir(dir, 0700); strncat(dir, "/now", sizeof dir - strlen(dir) - 1); mkdir(dir, 0700);
    DIR *d = opendir(dir); struct dirent *e; while (d && (e = readdir(d))) if (*e->d_name != '.') unlinkat(dirfd(d), e->d_name, 0);
    if (d) closedir(d);
    measure(&web, s, sizeof s); measure(&gog, s, sizeof s);
    int64_t next_web = ms() + 1000, next = 0, open_at = 0; long every = 0; struct { long every; int64_t end; } ask[4] = { 0 };
    for (;;) {
        int64_t now = ms(), w = next_web; if (every && next < w) w = next;
        if (fd < 0 && now >= open_at) { fd = f4link_open("au_stats"); open_at = now + 3000; }
        int wait = w > now ? (int)(w - now) : 0, r = 0;
        if (fd >= 0) r = f4link_recv(fd, &m, wait); else usleep(wait * 1000);
        if (r < 0) { close(fd); fd = -1; every = 0; }
        now = ms();
        if (r == 1 && m.op == F4L_MSG && f4link_is(&m, "au_stats") && m.len < 200) {
            m.data[m.len] = 0; const char *q = (const char *)m.data; long ev = number(q, "\"every\":"), len = number(q, "\"for\":");
            if (number(q, "\"once\":") == 1) next = now, once = 1;
            else if (ev > 0) {
                if (ev < 200) ev = 200;
                int k = 0; while (k < 4 && ask[k].every != ev) k++;                         /* the same rate again: renewed */
                if (k == 4) for (k = 0; k < 3 && ask[k].end > now; k++) ;
                if (!every) next = now;
                ask[k].every = ev; ask[k].end = now + 1000 * (len < 1 ? 5 : len > 60 ? 60 : len);
            }
        }
        long was = every; every = 0; for (int k = 0; k < 4; k++) if (ask[k].end > now && (!every || ask[k].every < every)) every = ask[k].every;
        if (every != was) { if (fd >= 0) f4link_need(fd, every ? (int)(LINE * 1000 / every) : 0); if (every && next > now + every) next = now; }
        if ((every || once) && now >= next) {
            n = measure(&gog, s, sizeof s); if (f4link_send(fd, 0, ++id, s, n)) { close(fd); fd = -1; every = 0; }
            once = 0; next += every; if (next < now) next = now + every;
        }
        if (now >= next_web) { measure(&web, s, sizeof s); show(s); next_web = now + 2000; }
    }
}
