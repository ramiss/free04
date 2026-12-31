# SPDX-License-Identifier: AGPL-3.0-or-later
# python3 saved.py <gyro.bin> <O4 video of the same time>    the gyro as a mod on the goggles got it (page "Camera gyro", OK): complete? late? the same as in the video's metadata?
import sys, os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); from pb import parse, packets
R = np.fromfile(sys.argv[1], np.dtype([("t", "<i8"), ("came", "<i8"), ("frame", "<u4"), ("q", "<f4", 3)])); R = R[1:]; R = R[R["t"] > 0]
t = R["t"]; d = np.diff(t); age = (R["came"] - t) / 1000.
print("saved: %d orientations in %.1f s; steps between them, us: middle %.0f, 1 in 1000 above %.0f, longest %d; more than 1.5 ms: %d; backwards: %d" % (len(t), (t[-1] - t[0]) / 1e6, np.median(d), np.percentile(d, 99.9), d.max(), (d > 1500).sum(), (d <= 0).sum()))
new = np.r_[np.diff(R["came"]) != 0, True]; a = age[new]; print("newest of each message when it reached the mod: middle %.1f ms, 99 %% %.1f, 99.9 %% %.1f, worst %.1f; longest wait between two messages %.1f ms" % (np.median(a), np.percentile(a, 99), np.percentile(a, 99.9), a.max(), np.diff(R["came"]).max() / 1000))
def sub(m, *p):
    o = [m]
    for k in p: o = [v for x in o for f, v in parse(x) if f == k]
    return o
V = []; F = []
for b in packets(sys.argv[2], 1):
    x = sub(b, 3, 3, 2)
    if not x: continue
    for f, v in parse(x[0]):
        if f == 3: k = dict(parse(v)); V.append([k.get(i, ("f", 0.))[1] for i in (1, 2, 3, 4)])
V = np.array(V, float); w = np.sqrt(np.clip(1 - (R["q"].astype(float) ** 2).sum(1), 0, 1)); S = np.c_[w, R["q"]]; V *= np.where(V[:, :1] < 0, -1, 1)
print("video metadata: %d orientations" % len(V))
# each saved one: the nearest in the metadata, looked for near the place where the one before was
from collections import defaultdict
B = defaultdict(list); s = 2e4
for i, q in enumerate(V): B[tuple(np.round(q[1:] * s / 20).astype(int))].append(i)
hit = []; miss = 0
for j in range(0, len(S), 7):
    k = np.round(S[j, 1:] * s / 20).astype(int); c = [i for dx in (-1, 0, 1) for dy in (-1, 0, 1) for dz in (-1, 0, 1) for i in B.get((k[0] + dx, k[1] + dy, k[2] + dz), ())]
    if not c: miss += 1; continue
    e = np.abs(V[c, 1:] - S[j, 1:]).max(1); i = int(e.argmin()); hit.append((j, c[i], e[i]))
H = np.array(hit); ok = H[H[:, 2] < 4e-6]; print("looked up %d, exactly the same in the video: %d" % (len(H) + miss, len(ok)))
if len(ok) > 50:      # the video has 2000 a second, every second one is a repetition in between
    jt = (t[ok[:, 0].astype(int)] - t[0]) / 1000.; o = ok[:, 1] - 2 * jt; h, e = np.histogram(o, np.arange(o.min(), o.max() + 20, 20)); m = e[h.argmax()] + 10; near = np.abs(o - m) < 40
    all_t = (t[::7] - t[0]) / 1000.; inside = ((all_t * 2 + m > 50) & (all_t * 2 + m < len(V) - 50)).sum(); print("while both ran: looked up %d, the same value at the right place in the video: %d" % (inside, near.sum()))
