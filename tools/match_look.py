#!/usr/bin/env python3
"""Make every screen of a look match its clock face, from the look's own art.

    python3 tools/match_look.py "theme-backups/Steampunk Kight (2).orb" out/ [--bezel 212] [--mode auto|light|dark]

Writes a new version of the look (same slug, same name, same designer credit) into out/.
This fork, gift-v2 (2026-12-07). Kevin: every screen (menu, Settings, Flights, News, Alarm,
Timer, Weather, splash) should match the look's clock face the way Aviator's do, with NO new
artwork, only what the look already has.

Aviator matches because its designer drew each screen in the dial's own material. Most looks
were made with Orb Studio's stock screens (a dark plate under a glass dome), so their menus
look like every other look's menus. This tool rebuilds those screens from the look itself:

  background  the clock face, with its numerals and hands' clutter softened away (a heavy
              blur inside the bezel, the bezel itself left sharp), so a screen of words sits
              on the same dial, rim and colours as the clock
  colours     read off the face: the dial's own tone, its ink (the numerals' colour), its
              light (the brightest tone), and its rim (the accent, used for the selection
              band, the radar sweep and the gauge)
  glass       the look's own screen glass, unchanged
  splash      the same softened face with "The Orb" set in the look's own typeface and ink,
              which is what Orb Studio itself bakes into a splash, in the look's colours
  typeface    the face's own lettering (the font its date is set in, when the designer
              picked one) carried to the menu's big word, the selected row of Settings,
              Alarm and Timer, the Weather screen's main lines and the winding title.
              Rows that are read rather than glanced at keep their plain face.

A light dial keeps its tone and gets the ink for words, like a printed face. A dark or busy
dial is dimmed and gets its light tone for words, with a dark glow so they read over it.

Looks whose screens were already drawn by their designer (Aviator, the two Steam Punks) are
left alone unless --force is given. Nothing here talks to the Orb: tools/load_looks.py sends
the result, which re-bakes on the Orb because the look's assetsHash changes.
"""
import argparse
import io
import json
import os
import struct
import sys
import zlib

import shutil
import subprocess
import tempfile
import urllib.parse
import urllib.request

import numpy as np
from PIL import Image, ImageFilter

MAGIC = b"ORBTHM01"
N = 466
R = N / 2.0

# Orb Studio's stock faces. A look whose date is set in one of these has no typeface of its
# own to carry, and keeps its fonts as they are.
STOCK_FONTS = {"inter", "montserrat", "space-mono"}

# Which of the look's font files take the face's lettering, at the size the look already
# uses for each (read from the file, so a designer's size choice stands). Headline slots
# only: a display face is right for one word at a glance and wrong for a paragraph.
FACE_FONT_SLOTS = ["font_menu_current.bin", "font_settings_sel.bin", "font_wind_title.bin"]
FALLBACK_SIZE = {"font_menu_current.bin": 46, "font_settings_sel.bin": 27, "font_wind_title.bin": 28}

# Looks whose designer drew matching screens already. Left alone without --force.
DESIGNED = {"Aviator", "Steam Punk", "Steam Punk Animated"}


# ---- the .orb container ---------------------------------------------------------------------

def read_orb(path):
    d = open(path, "rb").read()
    if d[:8] != MAGIC:
        raise SystemExit(f"{path}: not an Orb look")
    at = 8
    (n,) = struct.unpack_from("<H", d, at); at += 2
    slug = d[at:at + n].decode(); at += n
    (count,) = struct.unpack_from("<H", d, at); at += 2
    files = {}
    order = []
    for _ in range(count):
        (n,) = struct.unpack_from("<H", d, at); at += 2
        name = d[at:at + n].decode(); at += n
        (size,) = struct.unpack_from("<I", d, at); at += 4
        files[name] = d[at:at + size]; at += size
        order.append(name)
    return slug, files, order


def write_orb(path, slug, files, order):
    out = bytearray(MAGIC)
    sb = slug.encode()
    out += struct.pack("<H", len(sb)) + sb
    out += struct.pack("<H", len(order))
    for name in order:
        nb = name.encode()
        data = files[name]
        out += struct.pack("<H", len(nb)) + nb + struct.pack("<I", len(data)) + data
    open(path, "wb").write(bytes(out))


# ---- reading the face -----------------------------------------------------------------------

def rgba(files, name):
    return Image.open(io.BytesIO(files[name])).convert("RGBA")


def radius_grid():
    y, x = np.mgrid[0:N, 0:N]
    return np.hypot(x - R + 0.5, y - R + 0.5)


def luma(c):
    c = np.asarray(c, dtype=float)
    return (0.299 * c[..., 0] + 0.587 * c[..., 1] + 0.114 * c[..., 2]) / 255.0


def hexint(c):
    c = [int(max(0, min(255, round(v)))) for v in c[:3]]
    return (c[0] << 16) | (c[1] << 8) | c[2]


def mix(a, b, t):
    return [a[i] * (1 - t) + b[i] * t for i in range(3)]


def dist(a, b):
    return float(np.linalg.norm(np.asarray(a[:3], float) - np.asarray(b[:3], float)))


def contrast(a, b):
    la, lb = float(luma(a)) + 0.05, float(luma(b)) + 0.05
    return max(la, lb) / min(la, lb)


def read_face(files, bezel_r):
    """The face as the clock shows it with nothing moving: plate, then glass, on black."""
    plate = rgba(files, "clock_plate.png")
    face = Image.new("RGBA", (N, N), (0, 0, 0, 255))
    face.alpha_composite(plate)
    arr = np.asarray(face.convert("RGB"), dtype=float)
    r = radius_grid()

    interior = arr[r < bezel_r * 0.92]
    rim = arr[(r > bezel_r + 2) & (r < R * 0.985)]
    lum = luma(interior)

    dial = np.median(interior, axis=0)
    dial_l = float(np.median(lum))
    # The ink: the tone the numerals and markings are printed in. Whichever end of the
    # face's brightness is further from the dial's own tone, averaged over its few percent.
    dark_end = interior[lum <= np.percentile(lum, 4)].mean(axis=0)
    light_end = interior[lum >= np.percentile(lum, 96)].mean(axis=0)
    rim_c = np.median(rim, axis=0) if len(rim) else dial
    # A rim close to the dial's tone is not an accent; the most saturated part of the
    # rim is, so a brass bezel round a cream dial reads as brass and not cream.
    if len(rim):
        sat = rim.max(axis=1) - rim.min(axis=1)
        strong = rim[sat >= np.percentile(sat, 70)]
        if len(strong):
            rim_c = np.median(strong, axis=0)
    return {
        "face": face,
        "dial": list(dial), "dial_l": dial_l,
        "dark": list(dark_end), "light": list(light_end),
        "rim": list(rim_c),
        "busy": float(np.std(lum)),
    }


def make_plate(face, bezel_r, mode, dim):
    """The face with its markings softened away inside the bezel, the bezel left sharp."""
    src = face.convert("RGB")
    # Markings out first, then smooth. A blur alone leaves every numeral as a grey smudge on
    # a plain dial; a median at quarter size removes anything thinner than about twenty
    # pixels (numerals, indices, hands' text) and keeps the dial's own tone and shading.
    #
    # A dark or busy dial (a painting, a skeleton movement) is a picture rather than a plain
    # surface with marks on it. A median turns a picture into blotches, so it is frosted
    # instead: a light blur and a dim, which keeps it recognisably the same picture behind
    # the words, as the winding screen does.
    if mode == "dark":
        soft = src.filter(ImageFilter.GaussianBlur(5))
    else:
        small = src.resize((N // 4, N // 4), Image.BOX)
        small = small.filter(ImageFilter.MedianFilter(9)).filter(ImageFilter.MedianFilter(9))
        soft = small.resize((N, N), Image.BICUBIC).filter(ImageFilter.GaussianBlur(8))
    a = np.asarray(src, dtype=float)
    b = np.asarray(soft, dtype=float)
    if mode == "dark":
        b = b * dim
    else:
        # A light dial stays light; the blur already took the markings, and a touch toward
        # its own median tone keeps a mottled face (enamel, parchment) calm under words.
        med = np.median(b.reshape(-1, 3), axis=0)
        b = b * 0.8 + med * 0.2
    r = radius_grid()
    feather = np.clip((r - bezel_r) / 6.0, 0.0, 1.0)[..., None]
    out = b * (1 - feather) + a * feather
    out[r >= R] = 0
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGB").convert("RGBA")


def png_bytes(im):
    buf = io.BytesIO()
    im.save(buf, "PNG", optimize=True)
    return buf.getvalue()


# ---- the look's screens ---------------------------------------------------------------------

def palette(f, mode):
    dial = f["dial"]
    if mode == "light":
        ink = f["dark"]
        soft = mix(ink, dial, 0.35)
        glow = None
    else:
        ink = f["light"]
        if luma(ink) < 0.75:
            ink = mix(ink, [245, 240, 228], 0.5)
        soft = mix(ink, [0, 0, 0], 0.3)
        glow = [0, 0, 0]
    accent = f["rim"]
    # The selected word is always the ink: the Weather, Alarm and Timer screens print their
    # main lines in the selected colour straight onto the dial, so it has to read there.
    sel = ink
    # The band behind it is the rim's colour when that is its own colour (not the dial's
    # tone again) and the ink reads on it. Otherwise a light wash of the ink itself, the way
    # a printed face marks something.
    band_opa = 215
    if dist(accent, dial) < 70 or contrast(ink, accent) < 2.5:
        accent, band_opa = ink, 55
    return {"ink": ink, "soft": soft, "accent": accent, "sel": sel, "glow": glow, "dial": dial, "band_opa": band_opa}


def restyle(files, p, mode):
    ink, soft, acc, glow = hexint(p["ink"]), hexint(p["soft"]), hexint(p["accent"]), p["glow"]
    gl = 2 if glow is not None else 0
    glc = hexint(glow) if glow is not None else 0

    def load(name):
        return json.loads(files[name].decode()) if name in files else None

    def save(name, obj):
        files[name] = json.dumps(obj, separators=(",", ":")).encode()

    if (s := load("settings_style.json")) is not None:
        s.update({
            "selColor": hexint(p["sel"]), "selOpa": 255,
            "itemColor": ink, "itemOpa": 255,
            # Rows fade with distance by opacity, which on a light dial lightens dark ink fast.
            "wheelFade": 1.4 if mode == "light" else s.get("wheelFade", 2),
            "glow": gl, "glowColor": glc, "selGlow": 0, "selGlowColor": glc,
            "itemGlow": gl, "itemGlowColor": glc,
            "hlShow": True, "hlColor": acc, "hlOpacity": p["band_opa"],
        })
        save("settings_style.json", s)

    if (m := load("menu_style.json")) is not None:
        for k in ("current", "prev", "next"):
            if k in m:
                m[k].update({"color": ink if k == "current" else soft, "glow": gl * 2 if k == "current" else gl,
                             "glowColor": glc})
        save("menu_style.json", m)

    if (i := load("intel_style.json")) is not None:
        i.update({
            "bg": hexint(p["dial"]), "titleColor": ink, "textColor": ink, "sourceColor": soft,
            "ageColor": soft, "ageGlow": gl, "ageGlowColor": glc,
            "selBarColor": acc, "selBarOpa": 90, "briefColor": ink,
        })
        save("intel_style.json", i)

    if (rd := load("radar_style.json")) is not None:
        rd.update({
            "sweepColor": acc, "sweepLeadColor": ink, "mapRoadColor": ink, "mapRoadOpacity": 110,
            "mapAirportColor": soft, "centerColor": acc, "centerInnerColor": ink,
            "blipFixedColorMode": True, "blipFixedColor": ink, "offRangeColor": acc,
        })
        for t in rd.get("rtext", []):
            if "color" in t:
                t["color"] = ink
                t["glow"] = gl
                t["glowColor"] = glc
        save("radar_style.json", rd)

    if (sp := load("splash_style.json")) is not None:
        for k, v in sp.items():
            if isinstance(v, dict) and "color" in v:
                v.update({"color": hexint(p["soft"]) if k != "version" else ink,
                          "glow": gl, "glowColor": glc, "bg": 0, "bgOpa": 0})
        save("splash_style.json", sp)


# ---- typeface -------------------------------------------------------------------------------

def font_size(blob):
    """The pixel size an lv_font_conv binary was made at (its 'head' table)."""
    if not blob or blob[4:8] != b"head":
        return None
    return struct.unpack_from("<H", blob, 14)[0]


def fetch_font(family, cache):
    """The family's regular TTF from Google Fonts' own repository (OFL), cached."""
    os.makedirs(cache, exist_ok=True)
    camel = "".join(w.capitalize() for w in family.split("-"))
    folder = family.replace("-", "")
    for name in (f"{camel}-Regular.ttf", f"{camel}[wght].ttf", f"{camel}[opsz,wght].ttf",
                 f"{camel}-Regular[wght].ttf"):
        local = os.path.join(cache, name)
        if os.path.exists(local):
            return local
        for lic in ("ofl", "apache"):
            url = f"https://raw.githubusercontent.com/google/fonts/main/{lic}/{folder}/{urllib.parse.quote(name)}"
            try:
                data = urllib.request.urlopen(url, timeout=30).read()
            except Exception:
                continue
            open(local, "wb").write(data)
            return local
    return None


def convert_font(ttf, size):
    from fontTools.ttLib import TTFont
    have = set(TTFont(ttf).getBestCmap().keys())
    want = list(range(0x20, 0x7F)) + [0xB0, 0x2019, 0x2013, 0x2014, 0x2022, 0x2026]
    cps = [c for c in want if c in have]
    if not cps:
        return None
    ranges = ",".join(hex(c) for c in cps)
    tool = shutil.which("lv_font_conv")
    if not tool:
        raise SystemExit("lv_font_conv not found (npm install -g lv_font_conv)")
    with tempfile.TemporaryDirectory() as td:
        out = os.path.join(td, "f.bin")
        subprocess.run([tool, "--font", ttf, "--size", str(size), "--bpp", "4", "--format", "bin",
                        "--no-compress", "-r", ranges, "-o", out], check=True, capture_output=True)
        return open(out, "rb").read()


def face_typeface(files):
    """The family the designer set the face's own lettering in, or None."""
    try:
        t = json.loads(files["studio.json"].decode())["theme"]["clock"]
    except Exception:
        return None
    for key in ("banner1", "banner2"):
        b = t.get(key) or {}
        if b.get("show") and b.get("font") and b["font"] not in STOCK_FONTS:
            return b["font"]
    return None


def carry_typeface(files, cache):
    family = face_typeface(files)
    if not family:
        return None, []
    ttf = fetch_font(family, cache)
    if not ttf:
        print(f"    (could not fetch the {family} typeface; fonts left as they are)")
        return None, []
    made = []
    for slot in FACE_FONT_SLOTS:
        # The selected row usually has no file of its own and borrows the rows' size.
        size = font_size(files.get(slot))
        if size is None and slot == "font_settings_sel.bin":
            size = font_size(files.get("font_settings.bin"))
        size = size or FALLBACK_SIZE[slot]
        blob = convert_font(ttf, size)
        if blob:
            files[slot] = blob
            made.append(slot)
    return family, made


def splash_title(plate, files, family, ink, glow, cache):
    """'The Orb' on the softened face, in the look's own typeface: what Studio bakes."""
    from PIL import ImageDraw, ImageFont
    fam = family
    if not fam:
        try:
            fam = json.loads(files["studio.json"].decode())["theme"]["splash"].get("titleFont")
        except Exception:
            fam = None
    ttf = fetch_font(fam or "inter", cache) or fetch_font("inter", cache)
    im = plate.copy()
    if not ttf:
        return im
    text = "The Orb"
    size = 120
    while size > 30:
        font = ImageFont.truetype(ttf, size)
        x0, y0, x1, y1 = font.getbbox(text)
        if x1 - x0 <= 300:
            break
        size -= 4
    x = (N - (x1 - x0)) / 2 - x0
    y = 214 - (y1 - y0) / 2 - y0
    fill = tuple(int(v) for v in ink[:3]) + (255,)
    if glow is not None:
        halo = Image.new("RGBA", (N, N), (0, 0, 0, 0))
        ImageDraw.Draw(halo).text((x, y), text, font=font, fill=tuple(int(v) for v in glow[:3]) + (200,))
        im.alpha_composite(halo.filter(ImageFilter.GaussianBlur(4)))
    d = ImageDraw.Draw(im)
    d.text((x, y), text, font=font, fill=fill)
    return im


def match(path, outdir, bezel_r, mode_arg, dim, force, fontcache="/tmp/orb-fonts"):
    slug, files, order = read_orb(path)
    meta = json.loads(files["theme.json"].decode())
    name = meta.get("name", slug)
    if name in DESIGNED and not force:
        print(f"  {name}: screens already drawn by its designer, left as it is")
        return None
    if "clock_plate.png" not in files:
        print(f"  {name}: no clock face to match, left as it is")
        return None

    f = read_face(files, bezel_r)
    mode = mode_arg if mode_arg != "auto" else ("light" if f["dial_l"] > 0.55 and f["busy"] < 0.22 else "dark")
    p = palette(f, mode)
    plate = make_plate(f["face"], bezel_r, mode, dim)
    pb = png_bytes(plate)

    new = {"menu_plate.png": pb, "settings_plate.png": pb, "radar_plate.png": pb, "intel_plate.png": pb,
           }
    for k, v in new.items():
        files[k] = v
        if k not in order:
            order.insert(order.index("theme.json") if "theme.json" in order else len(order), k)
    restyle(files, p, mode)
    family, fonts = carry_typeface(files, fontcache)
    new["splash.png"] = files["splash.png"] = png_bytes(
        splash_title(plate, files, family, p["ink"], p["glow"], fontcache))
    if "splash.png" not in order:
        order.insert(order.index("theme.json") if "theme.json" in order else len(order), "splash.png")
    for k in fonts:
        new[k] = files[k]
        if k not in order:
            order.insert(order.index("theme.json") if "theme.json" in order else len(order), k)

    # The look's own list of its files and their versions. The Orb only opens files the
    # look declares, and re-bakes a look whose assetsHash changed.
    assets = meta.setdefault("assets", [])
    for k in new:
        if k not in assets:
            assets.append(k)
    fh = meta.setdefault("fileHashes", {})
    for k in list(new) + ["settings_style.json", "menu_style.json", "intel_style.json",
                          "radar_style.json", "splash_style.json"]:
        if k in files:
            fh[k] = zlib.crc32(files[k])
    meta["assetsHash"] = zlib.crc32(json.dumps(fh, sort_keys=True).encode())
    meta["matchedFace"] = {"by": "tools/match_look.py", "mode": mode, "bezel": bezel_r, "typeface": family}
    files["theme.json"] = json.dumps(meta, separators=(",", ":")).encode()

    os.makedirs(outdir, exist_ok=True)
    out = os.path.join(outdir, os.path.basename(path))
    write_orb(out, slug, files, order)
    print(f"  {name}: {mode} dial, ink #{hexint(p['ink']):06x}, accent #{hexint(p['accent']):06x}, "
          f"typeface {family or 'unchanged'} -> {out}")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("looks", nargs="+", help=".orb files")
    ap.add_argument("out", help="folder for the matched versions")
    ap.add_argument("--bezel", type=float, default=212, help="radius in px where the sharp rim starts (default 212)")
    ap.add_argument("--mode", default="auto", choices=["auto", "light", "dark"])
    ap.add_argument("--dim", type=float, default=0.42, help="brightness kept on a dark dial (default 0.42)")
    ap.add_argument("--force", action="store_true", help="also redo looks whose designer drew their screens")
    a = ap.parse_args()
    for p in a.looks:
        match(p, a.out, a.bezel, a.mode, a.dim, a.force)


if __name__ == "__main__":
    main()
