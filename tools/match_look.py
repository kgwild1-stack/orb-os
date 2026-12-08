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
  thumbnail   thumb.png, the clock as worn (face, hands at ten past ten, glass), which the
              phone app's Looks page shows; also added to the designer-drawn looks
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
STOCK_FONTS = {"inter", "space-mono"}

# Which of the look's font files take the face's lettering, at the size the look already
# uses for each (read from the file, so a designer's size choice stands). Headline slots
# only: a display face is right for one word at a glance and wrong for a paragraph.
FACE_FONT_SLOTS = ["font_menu_current.bin", "font_settings_sel.bin", "font_wind_title.bin"]
FALLBACK_SIZE = {"font_menu_current.bin": 46, "font_settings_sel.bin": 27, "font_wind_title.bin": 28}

# The few looks that need a hand, by name. Kept here, in one place, so a fix is visible and
# reversible rather than buried as a special case in the code below.
#   mode           force the light or dark treatment
#   bezel          where the sharp rim starts, for a look whose numerals run out to the edge
#   watermark      keep the dial's central figure as a faint watermark behind the words
#                  (Silly Walks: the walking man, whose legs are the hands)
#   glass_from     use another of the look's own glass layers for the Settings-family screens
#                  (Rusty: its Settings glass has the word SETTINGS cracked into it, which
#                  then showed on Weather, Alarm and Timer too; its menu glass is the same
#                  shattered crystal without the word)
#   erase_glass    a box (x0, y0, x1, y1) cleared out of the screens' glass (Rolex1 and RLX
#                  DAY-DATE Cyclopped: the date magnifier belongs over the date window, and on a screen of words it
#                  is a bump over nothing)
LOOK_FIXES = {
    "Silly Walks": {"mode": "light", "watermark": True, "bezel": 230},
    "Rolex1": {"mode": "light", "erase_glass": (332, 180, 455, 285)},
    "Rusty": {"glass_from": "menu_overlay.png"},
    "RLX DAY-DATE (Cyclopped)": {"erase_glass": (340, 178, 452, 275)},
}

# Looks whose designer chose no lettering of their own (only Orb Studio's stock faces): a
# typeface picked to suit the dial, the way Steam Punk sets its Roman dial in Cormorant.
for _n, _f in {"Clock 1": "cormorant", "Magical": "cinzel", "Star Trek": "antonio",
               "Top Gun theme": "bebas-neue", "Skeleton (gorb-os)": "cinzel"}.items():
    LOOK_FIXES.setdefault(_n, {})["typeface"] = _f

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
    # A "hand" the size of the whole dial, turning about its middle, is really the face
    # (The Watcher's eyeball is its second hand, on a plain red plate). It goes into the
    # face at rest.
    try:
        hands = json.loads(files["clock_style.json"].decode()).get("hands", {})
    except Exception:
        hands = {}
    for k, kind in (("hour", "clock_hand_hour.png"), ("minute", "clock_hand_minute.png"),
                    ("second", "clock_hand_second.png")):
        h = hands.get(k) or {}
        if kind in files and h.get("show"):
            im = rgba(files, kind)
            if dial_sized(im):
                x = int(h.get("centerX", 233) - h.get("pivotX", im.size[0] // 2))
                y = int(h.get("centerY", 233) - h.get("pivotY", im.size[1] // 2))
                layer = Image.new("RGBA", (N, N), (0, 0, 0, 0))
                layer.paste(im, (x, y), im)
                face.alpha_composite(layer)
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
    # The face's characteristic colour, if it has one: the strongest hue among its
    # clearly coloured pixels, provided that hue covers a real part of the face.
    whole = arr[r < R * 0.97]
    mx, mn = whole.max(axis=1), whole.min(axis=1)
    sat = mx - mn
    coloured = whole[(sat > 60) & (mx > 60)]
    hue_c = None
    if len(coloured) > 0.01 * len(whole):
        import colorsys
        hs = np.array([colorsys.rgb_to_hsv(*(c / 255.0))[0] for c in coloured[::max(1, len(coloured) // 4000)]])
        hist, edges = np.histogram(hs, bins=12, range=(0, 1))
        k = int(np.argmax(hist))
        pick = coloured[::max(1, len(coloured) // 4000)][(hs >= edges[k]) & (hs < edges[k + 1])]
        if len(pick):
            hue_c = list(np.median(pick, axis=0))
    rim_sat = float(np.median(rim.max(axis=1) - rim.min(axis=1))) if len(rim) else 0.0
    return {
        "hue": hue_c, "rim_sat": rim_sat,
        "face": face,
        "dial": list(dial), "dial_l": dial_l,
        "dark": list(dark_end), "light": list(light_end),
        "rim": list(rim_c),
        "busy": float(np.std(lum)),
    }


def marking_mask(a, dial_l):
    """Where the dial carries print rather than its own surface: anything that stands out
    from the dial's broad tone (numerals, indices, logos, lume dots, a date window, a
    silhouette), widened a little so no anti-aliased fringe is left behind."""
    from scipy import ndimage
    lum = luma(a)
    back = ndimage.median_filter(lum, size=41)
    dev = np.abs(lum - back)
    sat = a.max(axis=2) - a.min(axis=2)
    m = (dev > 0.10) | (np.abs(lum - dial_l) > 0.28) | (sat > 60)
    return ndimage.binary_dilation(m, iterations=4)


def inpaint(a, mask):
    """Fill the masked pixels from the dial around them (normalised convolution at the
    smallest scale that has enough surface nearby), so a printed mark of any size becomes
    the surface it was printed on, rather than a blur of itself."""
    from scipy import ndimage
    known = (~mask).astype(float)
    out = a.copy()
    todo = mask.copy()
    for sigma in (3, 6, 12, 24, 48, 96):
        den = ndimage.gaussian_filter(known, sigma)
        ok = todo & (den > 0.25)
        if ok.any():
            for c in range(3):
                num = ndimage.gaussian_filter(a[..., c] * known, sigma)
                out[..., c][ok] = (num[ok] / den[ok])
            todo &= ~ok
        if not todo.any():
            break
    if todo.any():
        out[todo] = np.median(a[~mask], axis=0)
    return out


def make_plate(face, bezel_r, mode, dim, dial_l=0.7, watermark=False):
    """The face with its markings taken away inside the bezel, the bezel left sharp."""
    src = face.convert("RGB")
    a = np.asarray(src, dtype=float)
    r = radius_grid()
    #
    # A light dial is a surface with print on it, so the print is lifted off and the
    # surface filled back in from around it: numerals, a logo, a date window or a whole
    # silhouette all become plain dial, with the dial's own grain and shading kept.
    #
    # The same goes for a dark dial that is a surface with print on it (a green Rolex, a
    # TAG, a black bridge watch). Only where the "print" covers so much of the face that
    # it is really a picture (the Knight's painting, a skeleton movement, a film poster) is
    # it frosted instead: a light blur and a dim, which keeps it recognisably the same
    # picture behind the words, as the winding screen does.
    inside = r < bezel_r - 2
    mask = marking_mask(a, dial_l) & inside
    coverage = float(mask.sum()) / float(inside.sum())
    if mode == "dark" and coverage > 0.32:
        # A picture: frost it.
        b = np.asarray(src.filter(ImageFilter.GaussianBlur(5)), dtype=float) * dim
    else:
        b = inpaint(a, mask)
        if mode == "dark":
            # A dark dial stays its own colour, brought down only as far as the words need.
            med = float(np.median(luma(b[inside])))
            if med > 0.30:
                b = b * (0.30 / med)
        b = np.asarray(Image.fromarray(np.clip(b, 0, 255).astype(np.uint8)).filter(
            ImageFilter.GaussianBlur(1.5)), dtype=float)
        if watermark:
            # The dial's central figure, faint, the way paper carries a watermark: the
            # largest printed shape near the middle, at a tenth of its strength.
            from scipy import ndimage
            lab, n = ndimage.label(mask & (r < bezel_r * 0.6))
            if n:
                sizes = ndimage.sum(np.ones_like(lab), lab, range(1, n + 1))
                fig = lab == (1 + int(np.argmax(sizes)))
                fig = ndimage.gaussian_filter(fig.astype(float), 1.0)[..., None]
                b = b * (1 - 0.12 * fig) + a * (0.12 * fig)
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
        # Dark enough to read across a room on a pale dial (Clock 1's darkest tone is a
        # soft grey, which read faintly once the dial was lifted).
        for _ in range(8):
            if luma(ink) <= 0.12:
                break
            ink = mix(ink, [0, 0, 0], 0.35)
        soft = mix(ink, dial, 0.35)
        glow = None
    else:
        ink = f["light"]
        # Light enough to read across a room on a dimmed dial (MUSEUM Watch's lightest tone
        # is a mid grey, which first came out as grey words on black).
        for _ in range(8):
            if luma(ink) >= 0.72:
                break
            ink = mix(ink, [245, 240, 228], 0.35)
        soft = mix(ink, [0, 0, 0], 0.3)
        glow = [0, 0, 0]
    # The selection band: the face's own accent colour, made deep enough (dark dial) or
    # pale enough (light dial) that the ink reads on it.
    #   1. the rim, when it is a colour of its own (the Knight's purple)
    #   2. else the face's characteristic colour: its most saturated hue that covers a
    #      real part of the face (a Rolex green, a Star Trek blue, gold hands and markers)
    #   3. else, on a dark dial, a smoked band of the dial's own tone; on a light dial, a
    #      light wash of the ink, as a printed face would mark something (Clock 1)
    sel = ink
    band_opa = 225
    if dist(f["rim"], dial) >= 70 and f["rim_sat"] >= 40:
        accent = f["rim"]
    elif f["hue"] is not None:
        accent = f["hue"]
    elif mode == "dark":
        # No colour of its own: a bar of the dial's tone, raised and so a shade LIGHTER than
        # a dark dial (a black dial's darker shade is still black; Bridge Watch).
        accent = mix(dial, [255, 255, 255], 0.20)
    else:
        accent, band_opa = ink, 55
    if band_opa > 100:
        target = [0, 0, 0] if mode == "dark" else [255, 255, 255]
        for _ in range(20):
            if contrast(ink, accent) >= 2.8:
                break
            accent = mix(accent, target, 0.12)
        if contrast(ink, accent) < 2.8:
            accent, band_opa = (mix(dial, [255, 255, 255], 0.2), 225) if mode == "dark" else (ink, 55)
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
            # The words stand off the dial with a drop shadow now (firmware, text_lift), so no
            # glow; and the selection band is part of the background (bake_plaque), the way
            # Aviator's brass bar is, so the firmware draws none.
            "glow": 0, "glowColor": glc, "selGlow": 0, "selGlowColor": glc,
            "itemGlow": 0, "itemGlowColor": glc,
            "hlShow": False, "hlColor": acc, "hlOpacity": p["band_opa"],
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


STATIC_WEIGHT_NAMES = {300: "Light", 400: "Regular", 500: "Medium", 600: "SemiBold", 700: "Bold", 800: "ExtraBold"}


def fetch_font(family, cache, weight=400):
    """The family's TTF from Google Fonts' own repository (OFL), cached: the variable font
    when the family has one (pinned to a weight later), else the static file nearest the
    weight asked for, else its regular."""
    os.makedirs(cache, exist_ok=True)
    camel = "".join(w.capitalize() for w in family.split("-"))
    folder = family.replace("-", "")
    statics = [f"{camel}-{STATIC_WEIGHT_NAMES[w]}.ttf" for w in sorted(STATIC_WEIGHT_NAMES, key=lambda w: abs(w - weight))]
    for name in [f"{camel}[wght].ttf", f"{camel}[opsz,wght].ttf", f"{camel}[wdth,wght].ttf",
                 f"{camel}-Regular[wght].ttf"] + statics:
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


def static_instance(ttf, weight):
    """A variable font pinned at one weight. lv_font_conv draws a variable font at its
    default instance, which for Inter and others is the hairline end of the axis; that is
    what made the first converted rows nearly invisible."""
    from fontTools.ttLib import TTFont
    f = TTFont(ttf)
    if "fvar" not in f:
        return ttf
    from fontTools.varLib import instancer
    loc = {}
    for ax in f["fvar"].axes:
        if ax.axisTag == "wght":
            loc["wght"] = max(ax.minValue, min(ax.maxValue, weight))
        elif ax.axisTag == "opsz":
            loc["opsz"] = max(ax.minValue, min(ax.maxValue, 24))
        else:
            loc[ax.axisTag] = ax.defaultValue
    out = ttf.replace(".ttf", f"-static{int(weight)}.ttf")
    if not os.path.exists(out):
        instancer.instantiateVariableFont(f, loc).save(out)
    return out


def convert_font(ttf, size, weight=400):
    from fontTools.ttLib import TTFont
    ttf = static_instance(ttf, weight)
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
            return b["font"], int(b.get("weight", 400) or 400)
    return None


def settings_family(files):
    """The family and weight the look set its Settings rows in."""
    try:
        st = json.loads(files["studio.json"].decode())["theme"]["settings"]
        return st.get("font"), int(st.get("weight", 400))
    except Exception:
        return None, 400


# Decorative faces are right for one word at a glance (the menu, the splash) and hard work
# in a list; rows take the family's plain sibling. Light-drawn faces get a heavier weight in
# rows, so they read at a glance across a room the way Steam Punk's and Aviator's do.
ROW_FAMILY = {"cinzel-decorative": "cinzel", "big-shoulders-stencil-display": "big-shoulders-display",
              "saira-stencil-one": "saira"}
ROW_WEIGHT = {"cormorant": 600, "playfair-display": 500, "josefin-sans": 500, "newsreader": 500}
ROW_SIZE, SEL_SIZE = 30, 34   # Studio's default was 27 for both; Aviator uses 29, Steam Punk 47


def look_typeface(files, name):
    """The typeface the look's designer chose for its own lettering: the face's date or
    title first, then Settings, the menu, the splash and the news screen, skipping Orb
    Studio's stock faces. LOOK_FIXES can name one for a look whose designer picked none."""
    fix = LOOK_FIXES.get(name, {}).get("typeface")
    if fix:
        return fix
    try:
        t = json.loads(files["studio.json"].decode())["theme"]
    except Exception:
        return None
    cands = []
    for key in ("banner1", "banner2"):
        b = (t.get("clock") or {}).get(key) or {}
        if b.get("show") and b.get("font"):
            cands.append(b["font"])

    def walk(o):
        if isinstance(o, dict):
            for k, v in o.items():
                if k in ("font", "titleFont", "selFont") and isinstance(v, str) and v:
                    cands.append(v)
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)
    for sec in ("settings", "menu", "splash", "intel", "clock"):
        walk(t.get(sec))
    for f in cands:
        if f not in STOCK_FONTS:
            return f
    return None


def menu_family(files):
    try:
        m = json.loads(files["studio.json"].decode())["theme"]["menu"]
    except Exception:
        return None
    for k in ("current", "font"):
        v = m.get(k)
        if isinstance(v, dict) and v.get("font"):
            return v["font"]
        if isinstance(v, str) and v:
            return v
    return None


def carry_look_typeface(files, name, cache):
    """Every row of Settings, Alarm, Timer and the Weather screen in the look's own
    typeface, at a size that reads across a room; the menu's word and the winding title
    in the face itself. Steam Punk and Aviator are the standard here: one typeface of the
    look's own throughout, large."""
    family = look_typeface(files, name)
    if not family:
        fam, _ = settings_family(files)
        family = fam or "inter"
    row = ROW_FAMILY.get(family, family)
    made = []
    plan = [("font_settings.bin", row, ROW_SIZE, ROW_WEIGHT.get(row, 400)),
            ("font_settings_sel.bin", row, SEL_SIZE, 700),
            ("font_wind_title.bin", row, font_size(files.get("font_wind_title.bin")) or 28, 700),
            ("font_menu_current.bin", family, font_size(files.get("font_menu_current.bin")) or 46, 400)]
    if menu_family(files) not in (None, "inter", "montserrat"):
        plan.pop()   # the designer chose the menu's face already (Leonardorb, Iron Sphere): keep it
    for slot, fam, size, weight in plan:
        ttf = fetch_font(fam, cache, weight)
        if not ttf:
            print(f"    (could not fetch {fam}; {slot} left as it is)")
            continue
        blob = convert_font(ttf, size, weight)
        if blob:
            files[slot] = blob
            made.append(slot)
    return family, made


def carry_typeface(files, cache):
    ft = face_typeface(files)
    family, fweight = ft if ft else (None, 400)
    if not family:
        # No lettering of its own on the face. Many such looks' Settings face came out of
        # Studio as a hairline (Sunken Treasure, TAG wanna be, RLX DAY-DATE), which is fine
        # for a row and too faint for the Weather screen's big numbers and the selected row
        # over a dial. The selected row gets the look's own Settings family at its regular
        # weight, which is also the weight the designer asked for (Studio's selWeight).
        fam, weight = settings_family(files)
        if fam and "font_settings_sel.bin" not in files:
            ttf = fetch_font(fam, cache)
            size = font_size(files.get("font_settings.bin")) or FALLBACK_SIZE["font_settings_sel.bin"]
            blob = convert_font(ttf, size, max(400, weight)) if ttf else None
            if blob:
                files["font_settings_sel.bin"] = blob
                return f"{fam} regular (selected row)", ["font_settings_sel.bin"]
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
        blob = convert_font(ttf, size, fweight)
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


def dial_sized(img):
    """A "hand" that is really part of the face: as big as the dial AND mostly ink (The
    Watcher's eyeball). Size alone is not enough: Aviator's minute hand ships on a canvas
    nearly the size of the dial, but is a thin hand on clear pixels."""
    if img.size[0] < 0.85 * N or img.size[1] < 0.85 * N:
        return False
    a = np.asarray(img.getchannel("A"))
    return float((a > 16).mean()) > 0.4


def face_thumbnail(files):
    """The look's clock as it is worn, for the phone app's Looks page: face, hands at ten
    past ten (the way every watch is photographed), their shadows, the glass, in a circle.
    The app used to show clock_plate.png alone, which is not the clock for a look whose
    face is partly its hands (The Watcher's eyeball is its second hand, on a red plate) or
    whose plate is a photograph with corners the round screen never shows (the Knight)."""
    try:
        cs = json.loads(files["clock_style.json"].decode())
    except Exception:
        cs = {}
    hands = cs.get("hands", {})
    face = Image.new("RGBA", (N, N), (0, 0, 0, 255))
    if "clock_plate.png" in files:
        face.alpha_composite(rgba(files, "clock_plate.png"))
    KIND = {0: "hour", 1: "minute", 2: "second", 3: "static1", 4: "static2"}
    FILE = {0: "clock_hand_hour.png", 1: "clock_hand_minute.png", 2: "clock_hand_second.png",
            3: "clock_static1.png", 4: "clock_static2.png"}
    SHADOW = {0: "clock_shadow_hour.png", 1: "clock_shadow_minute.png", 2: "clock_shadow_second.png"}
    ANGLE = {0: (10 + 10 / 60) * 30, 1: 10 * 6, 2: 35 * 6, 3: 0, 4: 0}

    def placed(img, h, angle, dx=0, dy=0):
        cx, cy = h.get("centerX", 233), h.get("centerY", 233)
        px, py = h.get("pivotX", img.size[0] // 2), h.get("pivotY", img.size[1] // 2)
        layer = Image.new("RGBA", (N, N), (0, 0, 0, 0))
        layer.paste(img, (int(cx - px + dx), int(cy - py + dy)), img)
        if angle:
            layer = layer.rotate(-angle, resample=Image.BICUBIC, center=(cx + dx, cy + dy))
        return layer

    def blend(base, layer, mode):
        if mode not in (1, 2):
            base.alpha_composite(layer)
            return base
        b = np.asarray(base, dtype=float)
        l = np.asarray(layer, dtype=float)
        a = l[..., 3:4] / 255.0
        if mode == 1:
            mixed = b[..., :3] * l[..., :3] / 255.0
        else:
            mixed = 255 - (255 - b[..., :3]) * (255 - l[..., :3]) / 255.0
        b[..., :3] = b[..., :3] * (1 - a) + mixed * a
        return Image.fromarray(np.clip(b, 0, 255).astype(np.uint8), "RGBA")

    order = hands.get("order") or [3, 4, 0, 1, 2]
    sh = hands.get("shadow") or {}
    for k in order:                       # statics and shadows first, under every hand
        h = hands.get(KIND.get(k, ""), {}) or {}
        if not h.get("show"):
            continue
        if k >= 3 and FILE[k] in files:
            face = blend(face, placed(rgba(files, FILE[k]), h, 0), h.get("blend", 0))
        elif sh.get("on") and SHADOW.get(k) in files:
            full = dial_sized(rgba(files, FILE[k])) if FILE[k] in files else False
            face.alpha_composite(placed(rgba(files, SHADOW[k]), h, 0 if full else ANGLE[k],
                                        sh.get("dx", 0), sh.get("dy", 0)))
    for k in order:
        h = hands.get(KIND.get(k, ""), {}) or {}
        if k >= 3 or not h.get("show") or FILE[k] not in files:
            continue
        img = rgba(files, FILE[k])
        full = dial_sized(img)   # a dial-sized "hand" is part of the face
        face = blend(face, placed(img, h, 0 if full else ANGLE[k]), h.get("blend", 0))
    if "clock_overlay.png" in files:
        face.alpha_composite(rgba(files, "clock_overlay.png"))
    a = np.asarray(face, dtype=float)
    a[radius_grid() >= R - 0.5, :3] = 0
    return Image.fromarray(a.astype(np.uint8), "RGBA").convert("RGB")


def add_thumbnail(files, order, meta):
    files["thumb.png"] = png_bytes(face_thumbnail(files))
    if "thumb.png" not in order:
        order.insert(order.index("theme.json") if "theme.json" in order else len(order), "thumb.png")
    assets = meta.setdefault("assets", [])
    if "thumb.png" not in assets:
        assets.append("thumb.png")
    meta.setdefault("fileHashes", {})["thumb.png"] = zlib.crc32(files["thumb.png"])


def thumbnail_only(path, outdir, slug, files, order, meta):
    """A look whose screens its designer drew: only the thumbnail is added."""
    add_thumbnail(files, order, meta)
    meta["assetsHash"] = zlib.crc32(json.dumps(meta["fileHashes"], sort_keys=True).encode())
    files["theme.json"] = json.dumps(meta, separators=(",", ":")).encode()
    os.makedirs(outdir, exist_ok=True)
    out = os.path.join(outdir, os.path.basename(path))
    write_orb(out, slug, files, order)
    return out


def bake_plaque(plate, files, p, mode, bezel_r):
    """The selection band, made part of the dial the way Aviator's brass bar is: a raised
    bar right across the dial from rim to rim, in the look's accent colour, carrying the
    grain of the dial under it, lit from above with a shadow beneath. A rectangle the
    firmware draws on top floats; this one is built in."""
    from scipy import ndimage
    try:
        ss = json.loads(files["settings_style.json"].decode())
    except Exception:
        ss = {}
    cy = N / 2 + ss.get("wheelCy", 0)
    h = max(36, int(ss.get("hlH", 50)))
    y0, y1 = int(round(cy - h / 2)), int(round(cy + h / 2))
    a = np.asarray(plate, dtype=float)
    yy, xx = np.mgrid[0:N, 0:N]
    r = np.hypot(xx - R + 0.5, yy - R + 0.5)
    inner = r < bezel_r - 1
    bar = (yy >= y0) & (yy < y1) & inner
    # Shadow under the bar: soft, a little below, on the dial only.
    sh = ndimage.gaussian_filter(((yy >= y0 + 4) & (yy < y1 + 4) & inner).astype(float), 4) * inner
    a[..., :3] *= (1 - 0.45 * sh)[..., None]
    # The bar: accent colour, modulated by the dial's own grain.
    lum = luma(a)
    grain = lum - ndimage.gaussian_filter(lum, 6)
    acc = np.asarray(p["accent"][:3], dtype=float)
    face = acc[None, None, :] * (1 + 1.4 * grain[..., None])
    # Lit from above: lighter at the top edge, darker at the bottom, a bright lip and a dark lip.
    t = np.clip((yy - y0) / max(1, h - 1), 0, 1)
    shade = 1.18 - 0.36 * t
    shade = np.where(yy - y0 < 2, 1.45, shade)
    shade = np.where(y1 - 1 - yy < 2, 0.62, shade)
    face = face * shade[..., None]
    if p.get("band_opa", 225) < 100:
        # A light dial with no colour of its own for the bar (Clock 1, Trench): the bar is a
        # strip of the dial itself, raised, so a shade LIGHTER where it catches the light,
        # and lit the same way; the dark ink reads on it even better than on the dial.
        face = (a[..., :3] * 0.7 + 255 * 0.3) * shade[..., None]
        k = 1.0
    else:
        k = 0.88
    sel = bar[..., None]
    a[..., :3] = np.where(sel, a[..., :3] * (1 - k) + face * k, a[..., :3])
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA")


def match(path, outdir, bezel_r, mode_arg, dim, force, fontcache="/tmp/orb-fonts"):
    slug, files, order = read_orb(path)
    meta = json.loads(files["theme.json"].decode())
    name = meta.get("name", slug)
    if name in DESIGNED and not force:
        out = thumbnail_only(path, outdir, slug, files, order, meta)
        print(f"  {name}: screens already drawn by its designer; thumbnail added -> {out}")
        return out
    if "clock_plate.png" not in files:
        print(f"  {name}: no clock face to match, left as it is")
        return None

    fix = LOOK_FIXES.get(name, {})
    bezel_r = fix.get("bezel", bezel_r)
    f = read_face(files, bezel_r)
    mode = mode_arg if mode_arg != "auto" else fix.get("mode") or (
        "light" if f["dial_l"] > 0.55 and f["busy"] < 0.22 else "dark")
    p = palette(f, mode)
    plate = make_plate(f["face"], bezel_r, mode, dim, f["dial_l"], fix.get("watermark", False))
    # Some looks' screen glass carries a dark tint across its whole middle (Bridge Watch,
    # Rebel Alliance, RLX DAY-DATE, Trench, Clock 1). Glass is drawn OVER the words, so on a
    # dark dial that tint greys the words out. The tint moves into the background instead,
    # where it darkens the same pixels but sits under the words; the glass keeps its
    # reflections.
    tint = 0.0
    for g in ("settings_overlay.png", "menu_overlay.png", "intel_overlay.png", "radar_overlay.png"):
        if g not in files:
            continue
        im = rgba(files, g)
        arr = np.asarray(im, dtype=float)
        c = arr[133:333, 133:333]
        base = float(np.percentile(c[..., 3], 20))
        if base > 20 and c[..., :3][c[..., 3] > 10].mean() < 40:
            # Smoked glass: a dark tint over the whole middle (Bridge Watch, Clock 1, Trench,
            # Silly Walks, Rebel Alliance, RLX DAY-DATE). Drawn over the words it greys them
            # out, and it cannot be split cleanly from its highlights (the tint is a grey,
            # not black, so the remainder turns to a milky haze). The tint moves into the
            # background instead, and the screens get the stock glass dome below.
            files[g] = b""
            if g == "settings_overlay.png":
                tint = base / 255.0
    if tint:
        pa = np.asarray(plate, dtype=float)
        # A light dial keeps more of its light: under smoked glass a white enamel reads grey,
        # and the ink on it needs the contrast.
        pa[..., :3] *= 1 - (tint * 0.5 if mode == "light" else tint)
        plate = Image.fromarray(pa.astype(np.uint8), "RGBA")
    if fix.get("glass_from") in files:
        files["settings_overlay.png"] = files[fix["glass_from"]]
    if fix.get("erase_glass"):
        x0, y0, x1, y1 = fix["erase_glass"]
        for g in ("menu_overlay.png", "settings_overlay.png", "intel_overlay.png", "radar_overlay.png"):
            if g in files:
                im = rgba(files, g)
                al = np.asarray(im.getchannel("A"), dtype=float)
                yy, xx = np.mgrid[0:N, 0:N]
                d = np.minimum.reduce([xx - x0, x1 - xx, yy - y0, y1 - yy]).astype(float)
                al *= 1 - np.clip(d / 6.0, 0, 1)
                im.putalpha(Image.fromarray(al.astype(np.uint8)))
                files[g] = png_bytes(im)
    # A glass dome over every screen, as the clock has: the look's own where it has one, and
    # Orb Studio's stock dome (tools/assets/glass_dome.png, the glass most looks were made
    # with) where the look's screens had none or only a tint. Kevin asked for the screens to
    # feel like they sit under a glass bubble.
    dome = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "assets", "glass_dome.png"), "rb").read()
    for g in ("settings_overlay.png", "menu_overlay.png", "intel_overlay.png", "radar_overlay.png"):
        cover = 0.0
        if files.get(g):
            cover = float((np.asarray(rgba(files, g).getchannel("A")) > 8).mean())
        if cover < 0.05:
            files[g] = dome
            if g not in order:
                order.insert(order.index("theme.json") if "theme.json" in order else len(order), g)
            if g not in meta.setdefault("assets", []):
                meta["assets"].append(g)
    pb = png_bytes(plate)
    # The bar goes only on the Settings family (Settings, Alarm, Timer, Weather, Phone): those
    # put their selected or main line on it. The menu, Flights and News keep the plain dial,
    # as Aviator's do.
    sb = png_bytes(bake_plaque(plate, files, p, mode, bezel_r))

    new = {"menu_plate.png": pb, "settings_plate.png": sb, "radar_plate.png": pb, "intel_plate.png": pb,
           }
    for k, v in new.items():
        files[k] = v
        if k not in order:
            order.insert(order.index("theme.json") if "theme.json" in order else len(order), k)
    restyle(files, p, mode)
    family, fonts = carry_look_typeface(files, name, fontcache)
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
    for k in list(new) + ["settings_overlay.png", "menu_overlay.png", "intel_overlay.png", "radar_overlay.png", "settings_style.json", "menu_style.json", "intel_style.json",
                          "radar_style.json", "splash_style.json"]:
        if k in files:
            fh[k] = zlib.crc32(files[k])
    add_thumbnail(files, order, meta)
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
