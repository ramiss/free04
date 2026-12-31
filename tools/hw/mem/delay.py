# SPDX-License-Identifier: AGPL-3.0-or-later
# python3 delay.py <mem.bin> <copy of the end of the FLY log> <size of the log at the copy>
import sys, struct, statistics as st, collections
m = open(sys.argv[1], "rb").read(); f = open(sys.argv[2], "rb").read(); base = int(sys.argv[3]) - len(f)
R = {}; i = 0; order = []                    # quaternion bytes -> (tick, end of the record in the file)
while i + 12 < len(f):
    L = f[i+1] | (f[i+2] & 3) << 8
    if f[i] == 0x55 and L > 12 and i + L < len(f) and f[i+L] == 0x55:
        if f[i+4] | f[i+5] << 8 == 3006:
            p = bytes(b ^ f[i+6] for b in f[i+10:i+L-2]); t = struct.unpack_from("<I", f, i+6)[0]; R.setdefault(p[5:21], []).append(t); order.append((t, base + i + L))
        i += L
    else: i += 1
M = []; G = []; i = 0
while i + 32 <= len(m):
    k, l, tick, us, x = struct.unpack_from("<IIQqQ", m, i); i += 32
    (M if k == 1 else G).append((tick, us, x, m[i:i+l])); i += l
hz = (M[-1][0] - M[0][0]) / (M[-1][1] - M[0][1]) * 1e6; print("log samples %d, messages %d, log blocks %d, our clock %.0f Hz" % (len(order), len(M), len(G), hz))
print("message lengths", collections.Counter(len(a[3]) for a in M).most_common(4), "kinds", collections.Counter(a[3][9:11].hex() for a in M).most_common(4), "arrived together", collections.Counter(a[2] for a in M))
def show(n, v): v = sorted(v); print("%s: n %d  min %.2f  median %.2f  99%% %.2f  max %.2f  spread %.2f ms" % (n, len(v), v[0], st.median(v), v[int(len(v)*.99)-1], v[-1], v[-1]-v[0]))
Y = [a for a in M if a[3][9:11] == b"\x02\xf7"]; show("gap between gyro messages", [(b[1]-a[1])/1000 for a, b in zip(Y, Y[1:])])
seq = [struct.unpack_from("<H", a[3], 6)[0] for a in Y]; print("missing by sequence number", sum((b-a) % 65536 != 1 for a, b in zip(seq, seq[1:])))
new = []; old = []; hit = miss = 0
for tick, us, x, p in Y:
    n = struct.unpack_from("<H", p, 11)[0]; at = 11 + 2 + 1 + 8 + 16
    for j in range(n):
        s = p[at + j*21: at + j*21 + 21]; c = R.get(s[4:20])
        if not c: miss += 1; continue
        hit += 1; t = c[-1]; e = ((tick) - t) % 2**32; e = e - 2**32 if e > 2**31 else e; (new if j == n-1 else old if j == 0 else []).append(e / 3840)
print("samples found in the log", hit, "not found", miss)
if new: show("message, newest sample's age (offset of the clocks included)", new); show("message, oldest sample's age", old)
j = 0; late = []; order.sort(key=lambda a: a[1])
for tick, us, size, _ in G:
    while j < len(order) and order[j][1] <= size:
        if (order[j][0] - M[0][0]) % 2**32 < 2**31: late.append(((tick - order[j][0]) % 2**32) / 3840)      # taken after the test began
        j += 1
if late: show("log file, sample's age when it can be read", late); show("gap between log blocks", [(b[1]-a[1])/1000 for a, b in zip(G, G[1:])])
