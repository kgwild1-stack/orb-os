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

THE STRIKE IS MADE FOR THE ORB'S SPEAKER, not taken from the recording (--strike-sound).
An hour bell is deep: in Kevin's recording most of the strike is below 300 Hz, which a
speaker this small barely plays, so on the Orb the tune rang and the strikes could not be
heard at all (2026-12-02: above 600 Hz the strike measured 17 dB under the tune). Kevin
said the strike need not be his recording, so by default it is synthesised:

  made      (default) the same bell, built from its partials. The recording's strike is an
            E bell (hum 82 Hz, prime 165, tierce, quint, nominal 330, measured 2026-12-02),
            so it stays in tune with the tune. The ear names a bell's note from its upper
            partials, so they carry it here; the partials below 300 Hz are left out or kept
            faint, because the speaker cannot play them and, driven, they make it buzz.
  voiced    the recording, its low band driven into soft clipping to grow overtones.
  recorded  the recording as it is (inaudible on the Orb; kept for comparison).

A made or voiced strike is set so its hit is exactly as loud as the tune's loudest hit
(the tune is bells too), by gain alone. Never by limiting or clipping: the first made
strike was squeezed to match the tune's average loudness and Kevin heard it on the Orb as
rough, "like the speaker's about to explode" (2026-12-02). A bell's hit is meant to stand
far above its ring.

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


def ffmpeg_filter(x, graph):
    """Run samples (int16 scale floats) through an ffmpeg filter graph, at SR, mono."""
    data = array.array("f", [v / 32768 for v in x]).tobytes()
    out = subprocess.run(["ffmpeg", "-v", "error", "-f", "f32le", "-ar", str(SR), "-ac", "1", "-i", "-",
                          "-filter_complex", graph, "-f", "f32le", "-ar", str(SR), "-ac", "1", "-"],
                         input=data, capture_output=True, check=True).stdout
    a = array.array("f"); a.frombytes(out)
    return [v * 32768 for v in a]


# See "voiced for the Orb's speaker" above. The overtones come from the band below 320 Hz,
# driven 18 dB into a tanh clip and kept only above 300 Hz; the original keeps everything
# above 200 Hz. Equal parts, measured: the strike's level above 600 Hz goes from -41.5 dB to
# -25.6 dB, level with the tune's -24.3 dB.
VOICING = ("asplit[a][b];"
           "[a]lowpass=f=320,volume=18dB,asoftclip=type=tanh,highpass=f=300,highpass=f=300[h];"
           "[b]highpass=f=200,highpass=f=200[d];"
           "[d][h]amix=inputs=2:weights=1 1:normalize=0")


# The made strike: (frequency as a ratio of the nominal, level, seconds to fall 60 dB). The
# ratios are a tuned church bell's (hum, prime, tierce, quint, nominal, then the upper
# partials). Each sounds as a close pair 0.7 Hz apart, the slow beat a real bell has.
BELL = [(0.5, 0.04, 9.0), (0.6, 0.06, 8.0), (0.75, 0.05, 6.0), (1.0, 1.00, 8.0),
        (1.5, 0.55, 5.0), (2.0, 0.60, 4.0), (2.5, 0.30, 2.5), (2.667, 0.28, 2.2), (3.0, 0.22, 1.8),
        (4.0, 0.14, 1.2)]
NOMINAL_HZ = 329.9   # E4, measured from the recording's strike


def made_strike(n):
    import random
    rnd = random.Random(7)   # fixed, so the same header comes out every time
    x = array.array("f", bytes(4 * n))
    for r, amp, t60 in BELL:
        k = math.log(1000) / t60 / SR
        ph = rnd.random() * 2 * math.pi
        for d in (-0.35, 0.35):
            w = 2 * math.pi * (NOMINAL_HZ * r + d * r) / SR
            for i in range(n):
                x[i] += 0.5 * amp * math.exp(-k * i) * math.sin(w * i + ph)
    return x


def loudness_above(x, hz):
    """RMS (dB) of x above hz, the band the Orb's speaker plays."""
    y = ffmpeg_filter(x, f"highpass=f={hz},highpass=f={hz}")
    return 10 * math.log10(sum(v * v for v in y) / len(y) + 1e-9)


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
    ap.add_argument("--strike-sound", choices=["made", "voiced", "recorded"], default="made",
                    help="see the notes at the top; made is the default")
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
    if a.strike_sound == "made":
        strike = fade(made_strike(len(strike)), SR // 400, SR // 5)
    elif a.strike_sound == "voiced":
        strike = fade(ffmpeg_filter(strike, VOICING)[:len(strike)], SR // 400, SR // 5)
    if a.strike_sound != "recorded":
        # Its hit as loud as the tune's loudest, by gain alone (see the notes at the top).
        k = max(abs(v) for v in tune) / max(abs(v) for v in strike)
        strike = array.array("f", [v * k for v in strike])
        print(f"strike {a.strike_sound}: hit set to the tune's peak; above 300 Hz it averages "
              f"{loudness_above(strike, 300) - loudness_above(tune, 300):+.1f} dB against the tune")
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
