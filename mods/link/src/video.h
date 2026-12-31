/* SPDX-License-Identifier: AGPL-3.0-or-later
 * What the radio can carry for the video right now, kbit/s, as DJI's link manager (dji_wlm) tells the camera:
 * read from the file the two share, never written. New about once a second. Layout from DJI's own log of it,
 * "stream_bw size-[15] shm_offset-[443]": three stream numbers 0 1 2, then three u32. Checked at every reading.
 * After the link is lost the last value stays: only meaningful while the goggles answer. */
#include <glob.h>
static int shared(void *b, int n, int at) {
    static int fd = -1; const char *t = getenv("F4_SHM");
    static int64_t again; if (fd < 0 && ms() >= again) { again = ms() + 1000;      /* every refusal is a line in the kernel's log */
        glob_t g; if (!glob(t ? t : "/tmp/wlm_shm_[!s]*", 0, NULL, &g)) { if (g.gl_pathc) fd = open(g.gl_pathv[0], O_RDONLY | O_CLOEXEC | O_NOFOLLOW); globfree(&g); } }
    return fd < 0 || pread(fd, b, n, at) != n ? -1 : 0;
}
static int video_kbps(void) {        /* -1 = unknown */
    uint8_t b[15]; if (shared(b, 15, 443) || b[0] != 0 || b[1] != 1 || b[2] != 2) return -1;
    uint32_t v = b[3] | b[4] << 8 | b[5] << 16 | (uint32_t)b[6] << 24; return v <= 1000000 ? (int)v : -1;
}
/* DJI's delay_level, which the goggles send when the link comes up and when it changes: 0 not told yet, 1 normal,
 * 2 Race Mode (seen on a Pro .0800, docs/hardware-log.md); -1 = cannot be read. "features size-[32] shm_offset-[481]",
 * second byte, lowest three bits. */
static int video_level(void) { uint8_t b[40]; if (video_kbps() < 0 || shared(b, 1, 482)) return -1; return b[0] & 7; }
