# SPDX-License-Identifier: AGPL-3.0-or-later
# python3 video.py <mem.bin of iccmem live> <video of the same time>    the stream read from memory against what DJI stored in the video
import sys, struct, os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); from pb import parse, packets
F = struct.Struct("<QBHHHBBQI4f3x"); d = open(sys.argv[1], "rb").read(); R = [r for r in (F.unpack_from(d, i) for i in range(0, len(d) - F.size + 1, F.size)) if r[6]]
def sub(m, *p):
    o = [m]
    for k in p: o = [v for x in o for f, v in parse(x) if f == k]
    return o
fr = []; V = {}; n = 0
for b in packets(sys.argv[2], 1):
    x = sub(b, 3, 3, 2)
    if not x: continue
    m = parse(x[0]); vs = [v for f, v in m if f == 1][0]; cnt = [v for f, v in m if f == 2][0]; off = [v for f, v in m if f == 4]; qs = [tuple(np.float32(dict(parse(v)).get(k, ("f", 0.0))[1]) for k in (1, 2, 3, 4)) for f, v in m if f == 3]
    fr.append((vs, cnt, off[0][1] if off else None, len(qs)))
    for i, q in enumerate(qs): V.setdefault(q, []).append((len(fr) - 1, i))
    n += len(qs)
print("video: %d frames, %d orientations, %.1f per frame; time %.3f to %.3f s, frame counter %d to %d" % (len(fr), n, n / len(fr), fr[0][0] / 1e6, fr[-1][0] / 1e6, fr[0][1], fr[-1][1]))
W = [r for r in R if fr[0][0] + 100000 < r[0] / 3.84 < fr[-1][0] - 100000]; print("stream: %d messages in that time; first vsync %d frame %d q %s" % (len(W), W[0][7], W[0][8], W[0][9:13]))
hit = [(r, V[tuple(np.float32(v) for v in r[9:13])]) for r in W if tuple(np.float32(v) for v in r[9:13]) in V]
print("the very same values, all bits: %d of %d" % (len(hit), len(W)))
by = {f[1]: i for i, f in enumerate(fr)}
if hit:
    dc = [r[8] - fr[h[0][0]][1] for r, h in hit]; print("frame number of the stream minus that of the video, for the same value:", {k: dc.count(k) for k in sorted(set(dc))})
    dt = np.array([r[0] / 3.84 - (fr[h[0][0]][0] + h[0][1] * 1000 + (fr[h[0][0]][2] or 0) ) for r, h in hit]) / 1000; print("read minus (frame start + place x 1 ms): median %.2f, 1%% %.2f, 99%% %.2f ms" % (np.median(dt), np.percentile(dt, 1), np.percentile(dt, 99)))
dv = [r[7] - fr[by[r[8]]][0] for r in W if r[8] in by]; print("frame start of the stream minus that of the video, same frame number:", len(dv), np.percentile(dv, [0, 50, 100]) if dv else "")
Q = np.array([k for k in V]); e = []
for r in W[::7]: q = np.array(r[9:13]); c = np.abs(Q @ q); e.append(np.degrees(2 * np.sqrt(max(0, 2 * (1 - min(1, c.max()))))) / 1)
print("nearest orientation in the video, degrees: median %.4f worst %.4f" % (np.median(e), max(e)))
