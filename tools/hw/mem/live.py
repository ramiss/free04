# SPDX-License-Identifier: AGPL-3.0-or-later
# python3 live.py <mem.bin of iccmem live or now>   per 5 seconds: rate, gaps, losses, video frames, time since the frame's start
import sys, struct
F = struct.Struct("<QBHHHBBQI4f3x"); d = open(sys.argv[1], "rb").read(); R = [F.unpack_from(d, i) for i in range(0, len(d) - F.size + 1, F.size)]
if not R: sys.exit("no records")
W = {}; t0 = R[0][0]
for r in R: W.setdefault((r[0] - t0) // 19200000, []).append(r)
for k, w in sorted(W.items()):
    if len(w) < 3: continue
    g = [(b[0] - a[0]) / 3840 for a, b in zip(w, w[1:])]; s = (w[-1][0] - w[0][0]) / 3840000; a = sorted(r[0] / 3840 - r[7] / 1000 for r in w)
    print("%4d s: %.0f/s, gap %.2f to %.2f ms, not seen %d, damaged %d, length %s, samples %s, %.1f frames/s, frame start %.1f to %.1f ms ago, turned %.3f" % (k * 5, (len(w) - 1) / s, min(g), max(g), sum(r[1] - 1 for r in w), sum(not r[6] for r in w), sorted({r[2] for r in w}), sorted({r[4] for r in w}), (w[-1][8] - w[0][8]) / s, a[0], a[-1], max(abs(x - y) for x, y in zip(w[0][9:13], w[-1][9:13]))))
