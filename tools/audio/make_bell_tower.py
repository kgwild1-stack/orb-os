#!/usr/bin/env python3
"""Make the Orb's built-in "Bell tower" hour chime from a recording.

    python3 tools/audio/make_bell_tower.py <recording.mp3>
    python3 tools/audio/make_bell_tower.py --tune tune.mp3 --strike one-strike.mp3 [--gap 2.25]

The Orb plays the tune, then the hour strike once for each hour (one at 1 o'clock, twelve at
12), each strike starting --gap seconds after the last and ringing over the ones before it,
as a real tower's do. So it needs the tune and ONE strike, which come either:

  - from one recording of the tune followed by a few strikes (Kevin's
    Westminster_Three_OClock_Preview.mp3 is the tune and three). The strikes are found by
    their low notes; the tune is everything before the first, and the strike is the LAST one
    through to the end, so its whole ring-out is kept. The gap is the spacing measured
    between them. --tune-end, --strike-at and --gap override what was found.
  - or from two files: the tune, and a single strike with its full ring-out. Cleaner,
    because a strike cut from the combined recording still carries the fading tails of the
    strikes before it.

Writes src/chime_bell_tower.h: 16 kHz mono 16-bit, baked into flash so every Orb has it with
nothing on the card. Mono because audio.cpp mixes the strikes itself and doubles to stereo
on the way out, which halves the flash it takes. Levelled so that twelve o'clock, the
loudest moment, peaks at -1 dBFS: the old Westminster recording peaked at -27 dBFS, which is
most of why the hourly chime could hardly be heard.

Part of this fork. Needs ffmpeg.
"""
import argparse
import array
import math
import os
import subprocess
import sys

SR = 16000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "src", "chime_bell_tower.h")


def decode(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(SR), "-f", "s16le", "-"],
                         check=True, capture_output=True).stdout
    return array.array("h", raw)


def low_band(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(SR),
                          "-af", "bandpass=f=130:w=60,bandpass=f=130:w=60", "-f", "s16le", "-"],
                         check=True, capture_output=True).stdout
    return array.array("h", raw)


def find_strikes(path, total_s):
    """Onsets of the low strikes, in seconds, after the first third of the recording."""
    a = low_band(path)
    w = SR // 50
    db = []
    for i in range(0, len(a) - w, w):
        e = math.sqrt(sum(x * x for x in a[i:i + w:2]) / (w / 2) + 1) / 32768
        db.append(20 * math.log10(e))
    out, last = [], -10.0
    for i in range(max(3, int(len(db) / 3)), len(db)):
        t = i / 50
        if db[i] - db[i - 3] > 8 and t - last > 1.0:
            out.append(t - 0.06)          # the rise is seen a few frames in; back up to its start
            last = t
    # The strikes are the evenly spaced run at the END: the tune has low notes of its own.
    if len(out) < 2: return out
    run = [out[-1], out[-2]]
    step = out[-1] - out[-2]
    for t in reversed(out[:-2]):
        if abs((run[-1] - t) - step) > 0.15: break
        run.append(t)
    return sorted(run)


def fade(x, n_in, n_out):
    x = array.array("f", x)
    for i in range(min(n_in, len(x))): x[i] *= i / n_in
    for i in range(min(n_out, len(x))): x[len(x) - 1 - i] *= i / n_out
    return x


def trim_silence(x, floor=-60.0):
    lim = 32768 * 10 ** (floor / 20)
    end = len(x)
    while end > 0 and abs(x[end - 1]) < lim: end -= 1
    return x[:end]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("recording", nargs="?")
    ap.add_argument("--tune"); ap.add_argument("--strike")
    ap.add_argument("--tune-end", type=float); ap.add_argument("--strike-at", type=float)
    ap.add_argument("--gap", type=float)
    a = ap.parse_args()

    if a.tune and a.strike:
        tune, strike = decode(a.tune), decode(a.strike)
        gap = a.gap or 2.25
        src = f"{os.path.basename(a.tune)} + {os.path.basename(a.strike)}"
    elif a.recording:
        x = decode(a.recording)
        found = find_strikes(a.recording, len(x) / SR)
        print("strikes found at", ", ".join(f"{t:.2f}s" for t in found) or "nothing")
        tune_end = a.tune_end if a.tune_end is not None else (found[0] if found else None)
        strike_at = a.strike_at if a.strike_at is not None else (found[-1] if found else None)
        gap = a.gap or ((found[-1] - found[0]) / (len(found) - 1) if len(found) > 1 else 2.25)
        if tune_end is None or strike_at is None:
            sys.exit("No strikes found: pass --tune-end and --strike-at (seconds), or --tune and --strike.")
        tune = x[:int(tune_end * SR)]
        strike = x[int(strike_at * SR):]
        src = os.path.basename(a.recording)
        print(f"tune 0 to {tune_end:.2f}s, strike from {strike_at:.2f}s, {gap:.2f}s apart")
    else:
        ap.error("give a recording, or --tune and --strike")

    # Leading silence off the tune (the Orb should sound on the hour, not after it).
    lim = 32768 * 10 ** (-50 / 20)
    start = 0
    while start < len(tune) and abs(tune[start]) < lim: start += 1
    tune = fade(tune[max(0, start - SR // 100):], SR // 200, SR // 25)
    strike = fade(trim_silence(strike), SR // 400, SR // 5)
    gap_n = int(round(gap * SR))

    # Twelve o'clock is the loudest moment: the tune and the most strikes ringing at once.
    n = len(tune) + 11 * gap_n + len(strike)
    mix = array.array("f", bytes(4 * n))
    for i, v in enumerate(tune): mix[i] += v
    for j in range(12):
        o = len(tune) + j * gap_n
        for i, v in enumerate(strike): mix[o + i] += v
    peak = max(abs(v) for v in mix)
    gain = 32768 * 10 ** (-1 / 20) / peak
    print(f"twelve o'clock peaks at {20 * math.log10(peak / 32768):+.1f} dBFS before levelling; gain {gain:.2f}x")

    def pcm(x): return [max(-32768, min(32767, int(round(v * gain)))) for v in x]
    t, s = pcm(tune), pcm(strike)

    with open(OUT, "w") as f:
        f.write(f"// Auto-generated by tools/audio/make_bell_tower.py from {src} -- DO NOT EDIT.\n")
        f.write("// The Bell tower hour chime: the tune, then one strike per hour (audio.cpp mixes them).\n")
        f.write("// 16 kHz, 16-bit signed, MONO. Levelled so twelve o'clock peaks at -1 dBFS.\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        f.write(f"#define CHIME_TOWER_TUNE_SAMPLES   {len(t)}\n")
        f.write(f"#define CHIME_TOWER_STRIKE_SAMPLES {len(s)}\n")
        f.write(f"#define CHIME_TOWER_GAP_SAMPLES    {gap_n}   // one strike to the next, {gap:.2f} s\n\n")
        for name, data in (("CHIME_TOWER_TUNE", t), ("CHIME_TOWER_STRIKE", s)):
            f.write(f"static const int16_t {name}[{len(data)}] = {{\n")
            for i in range(0, len(data), 24):
                f.write("  " + ",".join(str(v) for v in data[i:i + 24]) + ",\n")
            f.write("};\n\n")
    kb = (len(t) + len(s)) * 2 / 1024
    print(f"wrote {os.path.relpath(OUT)}: tune {len(t) / SR:.1f}s, strike {len(s) / SR:.1f}s, {kb:.0f} KB of flash")


if __name__ == "__main__":
    main()
