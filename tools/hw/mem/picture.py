# SPDX-License-Identifier: AGPL-3.0-or-later
# python3 picture.py <goggles video> <O4 video of the same time>    does the motion in the goggles' picture follow the gyro, and how evenly?
# The O4 video must be recorded with stabilisation off. Gyro from its metadata track, which equals the live stream (video.py). Needs ffmpeg, numpy.
import sys, subprocess, numpy as np, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); from pb import parse, packets
def sub(m, *p):
    o = [m]
    for k in p: o = [v for x in o for f, v in parse(x) if f == k]
    return o
def times(path):      # when each picture was taken: a recording may leave some out
    o = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", path], capture_output=True, text=True).stdout
    return np.sort([float(x.strip(",")) for x in o.split() if x.strip(",") not in ("", "N/A")])
def rate(path, w, h, fps, vf=""):
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", path, "-map", "0:v:0", "-vf", vf + "scale=%d:%d:flags=area,format=gray" % (w, h), "-fps_mode", "passthrough", "-f", "rawvideo", "-"], stdout=subprocess.PIPE)
    win = np.outer(np.hanning(h), np.hanning(w)); last = None; o = []
    while True:
        b = p.stdout.read(w * h)
        if len(b) < w * h: break
        a = np.frombuffer(b, np.uint8).reshape(h, w).astype(float); F = np.fft.rfft2((a - a.mean()) * win)
        if last is not None:
            c = F * np.conj(last); r = np.fft.irfft2(c / (np.abs(c) + 1e-3 * np.abs(c).max() + 1e-9), (h, w)); y, x = np.unravel_index(r.argmax(), r.shape); k = r[y, x]
            f = lambda l, m, n: 0 if l + n - 2 * m == 0 else .5 * (l - n) / (l + n - 2 * m)
            dy = y + f(r[y - 1, x], k, r[(y + 1) % h, x]); dx = x + f(r[y, x - 1], k, r[y, (x + 1) % w]); o.append((dx - w if dx > w / 2 else dx, dy - h if dy > h / 2 else dy, k))
        last = F
    return np.array(o) * [fps / w, fps / h, 1]
T = []; Q = []; V = []
for b in packets(sys.argv[2], 1):
    x = sub(b, 3, 3, 2)
    if not x: continue
    m = parse(x[0]); vs = [v for f, v in m if f == 1][0]; off = [v[1] for f, v in m if f == 4]; q = [[dict(parse(v)).get(k, ("f", 0.))[1] for k in (1, 2, 3, 4)] for f, v in m if f == 3]; V.append(vs)
    for i in range(0, len(q)): T.append(vs + (off[0] if off else 0) + i * 500 if len(q) > 12 else vs + (off[0] if off else 0) + i * 1000); Q.append(q[i])
T = np.array(T, float) / 1e6; Q = np.array(Q); T -= V[0] / 1e6; i = np.argsort(T, kind="stable"); T = T[i]; Q = Q[i]; k = np.r_[True, np.diff(T) > 1e-5]; T = T[k]; Q = Q[k]
print("gyro: %d orientations in %.2f s; %d frames" % (len(T), T[-1], len(V)))
G = np.arange(0, T[-1], .001); s = np.sign(np.r_[1, np.cumprod(np.where((Q[1:] * Q[:-1]).sum(1) < 0, -1, 1))]); Q = Q * s[:, None]; q = np.stack([np.interp(G, T, Q[:, j]) for j in range(4)], 1); q /= np.linalg.norm(q, axis=1)[:, None]
C = np.r_[0:1]; 
def at(t0, dt):        # turning between t0 and t0 + dt, about the camera's axes, rad/s
    a = np.stack([np.interp(t0, G, q[:, j]) for j in range(4)], 1); b = np.stack([np.interp(t0 + dt, G, q[:, j]) for j in range(4)], 1); w = (a * b).sum(1); k = np.where(w < 0, -2, 2) / dt
    v = np.stack([a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0] - a[:, 2] * b[:, 3] + a[:, 3] * b[:, 2], a[:, 0] * b[:, 2] + a[:, 1] * b[:, 3] - a[:, 2] * b[:, 0] - a[:, 3] * b[:, 1], a[:, 0] * b[:, 3] - a[:, 1] * b[:, 2] + a[:, 2] * b[:, 1] - a[:, 3] * b[:, 0]], 1); return v * k[:, None]
for name, path, fps in (("goggles", sys.argv[1], 50.),) + ((("O4's own", sys.argv[2], 100.),) if len(sys.argv) > 3 else ()):
    M = rate(path, 192, 108, fps); p = times(path); d = np.diff(p)
    if len(d) != len(M): sys.exit("%d pictures, %d times" % (len(M) + 1, len(p)))
    t = p[:-1] - p[0]; M[:, :2] /= (d * fps)[:, None]; miss = d > 1.5 / fps; print("%s: pictures left out at %s s" % (name, ", ".join("%.1f" % x for x in t[miss])))
    np.save(name[:3] + ".npy", M); good = (M[:, 2] > np.percentile(M[:, 2], 20)) & ~miss
    print("%s: %d picture steps, moving strongly (> 0.5 pictures/s) %d" % (name, len(M), (np.hypot(M[:, 0], M[:, 1]) > .5).sum()))
    def fit(off, sel):
        t0 = t + off; ok = sel & good & (t0 > 0) & (t0 < G[-1] - .05)
        if ok.sum() < 40: return 0, None
        X = np.c_[at(t0[ok], 1 / fps), np.ones(ok.sum())]; Y = M[ok, :2]; c = np.linalg.lstsq(X, Y, rcond=None)[0]; r = Y - X @ c; return 1 - (r ** 2).sum() / ((Y - Y.mean(0)) ** 2).sum(), c
    al = np.ones(len(t), bool); co = np.arange(-3, 3, .01); r = [fit(o, al)[0] for o in co]; b = co[int(np.argmax(r))]; fi = np.arange(b - .03, b + .03, .001); r = [fit(o, al)[0] for o in fi]; b = fi[int(np.argmax(r))]
    print("  best offset %.0f ms, the gyro explains %.1f %% of the picture's motion" % (b * 1000, 100 * max(r)))
    for a in np.arange(0, t[-1], 5):
        sel = (t >= a) & (t < a + 5); v = [fit(o, sel)[0] for o in fi]; j = int(np.argmax(v)); print("  %2d-%2d s: offset %+.0f ms from that, %.1f %%, motion %.2f" % (a, a + 5, (fi[j] - b) * 1000, 100 * v[j], np.hypot(M[sel, 0], M[sel, 1]).mean()))
