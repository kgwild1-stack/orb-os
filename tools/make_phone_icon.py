#!/usr/bin/env python3
# Draws the phone app's Home Screen icon (web/phone/icon.png): a glowing amber orb in a brass
# ring on a dark ground. Pure Python, no imaging library, so it runs anywhere.
#
#   python3 tools/make_phone_icon.py [out.png]
import math, struct, sys, zlib

N = 180

def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))

def clamp01(x):
    return 0.0 if x < 0 else 1.0 if x > 1 else x

def pixel(x, y):
    cx = cy = N / 2
    dx, dy = (x + 0.5 - cx) / (N / 2), (y + 0.5 - cy) / (N / 2)
    r = math.hypot(dx, dy)
    # ground: warm near-black, a little lighter at the top
    col = mix((38, 31, 24), (16, 13, 10), clamp01((y / N) * 1.1))
    # soft glow around the orb
    col = mix(col, (190, 110, 40), clamp01(0.35 * math.exp(-((r - 0.62) ** 2) / 0.02)))
    R_ORB, R_RING = 0.60, 0.70
    # brass ring
    ring = clamp01(1 - abs(r - R_RING) / 0.045)
    if ring > 0:
        shade = 0.55 + 0.45 * clamp01(0.5 - dy * 0.8 - dx * 0.3)
        col = mix(col, (int(200 * shade), int(150 * shade), int(80 * shade)), ring)
    # the orb: a lit sphere, light from the upper left
    if r < R_ORB + 0.01:
        t = clamp01((R_ORB + 0.01 - r) / 0.02)   # anti-aliased edge
        nz = math.sqrt(max(0.0, 1 - (r / R_ORB) ** 2))
        lx, ly, lz = -0.45, -0.55, 0.70
        ln = (dx / R_ORB) * lx + (dy / R_ORB) * ly + nz * lz
        light = clamp01(0.25 + 0.85 * ln)
        body = mix((60, 22, 6), (245, 150, 55), light)
        # hot centre glow
        body = mix(body, (255, 214, 140), clamp01(0.5 * math.exp(-(r / R_ORB) ** 2 / 0.25)))
        # specular highlight
        hx, hy = dx / R_ORB + 0.38, dy / R_ORB + 0.42
        spec = clamp01(math.exp(-(hx * hx + hy * hy) / 0.025))
        body = mix(body, (255, 246, 228), spec * 0.9)
        col = mix(col, body, t)
    return tuple(int(max(0, min(255, c))) for c in col)

def png(path):
    rows = b"".join(b"\x00" + bytes(c for x in range(N) for c in pixel(x, y)) for y in range(N))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 2, 0, 0, 0))
    out += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(out)
    print(f"wrote {path} ({len(out)} bytes)")

if __name__ == "__main__":
    png(sys.argv[1] if len(sys.argv) > 1 else "web/phone/icon.png")
