#!/usr/bin/env python3
"""Draw the Orb's Home Screen guide pictures into src/home_guide_pics.h.

    python3 tools/make_home_guide_pics.py

The Phone screen shows these while someone puts the phone app on their Home Screen
(phone_qr.cpp, guide mode): a small drawing of Safari for each of the four taps, with the
tap circled, and one of the Home Screen with the new icon. Safari's own menus cover the
phone app's guide, but not the Orb, so the Orb's screen is where the pictures stay in view
(Kevin, 2026-12-16; agreed on the Orb Hub mockup canvas).

The drawings are SVG files in tools/assets/home_guide, the same ones as the canvas. Google
Chrome (headless) paints them with a clear background; the result is decoded here (no
imaging library needed) and written as LV_IMG_CF_TRUE_COLOR_ALPHA arrays: RGB565 little
endian plus 8-bit alpha, as LVGL wants for LV_COLOR_DEPTH 16 without LV_COLOR_16_SWAP.
Each picture is PIC_W x PIC_H, about 99 KB of flash. Part of this fork.
"""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
SRC = os.path.join(HERE, "assets", "home_guide")
OUT = os.path.join(ROOT, "src", "home_guide_pics.h")
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
NAMES = ["step1", "step2", "step3", "step4", "allset"]
PIC_W, PIC_H = 150, 219          # the SVGs are 174 x 254; this keeps their shape
GAP = 10


def read_png(path):
    """(width, height, rows of RGBA bytes) for an 8-bit RGBA or RGB, non-interlaced PNG."""
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and ctype in (2, 6) and inter == 0, (depth, ctype, inter)
            bpp = 4 if ctype == 6 else 3
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride, rows, prev = w * bpp, [], bytearray(w * bpp)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        if bpp == 3:
            rgba = bytearray()
            for x in range(w):
                rgba += line[x * 3:x * 3 + 3] + b"\xff"
            rows.append(rgba)
        else:
            rows.append(line)
        prev = line
    return w, h, rows


def render():
    """All five pictures side by side in one headless Chrome screenshot."""
    tmp = tempfile.mkdtemp()
    html = os.path.join(tmp, "pics.html")
    imgs = "".join(
        f'<img src="file://{os.path.join(SRC, n + ".svg")}" style="position:absolute;left:{i * (PIC_W + GAP)}px;top:0;width:{PIC_W}px;height:{PIC_H}px">'
        for i, n in enumerate(NAMES))
    open(html, "w").write("<!doctype html><html style='background:transparent'><body style='margin:0;background:transparent'>" + imgs + "</body></html>")
    png = os.path.join(tmp, "pics.png")
    width = len(NAMES) * (PIC_W + GAP)
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
                    "--default-background-color=00000000", f"--window-size={width},{PIC_H + 40}",
                    "--allow-file-access-from-files", f"--screenshot={png}", "file://" + html],
                   check=True, capture_output=True)
    return read_png(png)


def main():
    for n in NAMES:
        if not os.path.exists(os.path.join(SRC, n + ".svg")):
            sys.exit(f"missing {n}.svg in {SRC}")
    w, h, rows = render()
    out = ["// Drawn by tools/make_home_guide_pics.py from tools/assets/home_guide/*.svg. Do not edit.",
           "// The Phone screen's Home Screen guide pictures (phone_qr.cpp). Part of this fork.",
           "#pragma once", "#include <lvgl.h>", ""]
    for i, n in enumerate(NAMES):
        x0 = i * (PIC_W + GAP)
        px = bytearray()
        for y in range(PIC_H):
            row = rows[y]
            for x in range(x0, x0 + PIC_W):
                r, g, b, a = row[x * 4:x * 4 + 4]   # PNG alpha is straight, not premultiplied
                c =((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                px += bytes((c & 255, c >> 8, a))
        assert any(px[2::3]), f"{n}: nothing drawn (Chrome could not read the SVG?)"
        out.append(f"static const uint8_t home_guide_{n}_px[] = {{")
        for k in range(0, len(px), 24):
            out.append("  " + ",".join(str(v) for v in px[k:k + 24]) + ",")
        out.append("};")
        out.append(f"static const lv_img_dsc_t home_guide_{n} = {{")
        out.append(f"    {{ LV_IMG_CF_TRUE_COLOR_ALPHA, 0, 0, {PIC_W}, {PIC_H} }}, {len(px)}, home_guide_{n}_px }};")
        out.append("")
    open(OUT, "w").write("\n".join(out) + "\n")
    print(f"wrote {os.path.relpath(OUT, ROOT)}: {len(NAMES)} pictures, {PIC_W}x{PIC_H}, {len(NAMES) * PIC_W * PIC_H * 3} bytes")


if __name__ == "__main__":
    main()
