#!/usr/bin/env python3
"""Save a gift release: the four files every gift Orb is loaded from.

    .venv-gift/bin/python tools/save_gift_release.py gift-v2

Run on the Mac right after `pio run -e esp32-s3-amoled-175`. Copies the build's bootloader,
partition table and firmware, plus the Arduino core's boot_app0.bin, into releases/<name>/,
writes SHA256SUMS and a README with the version (which tools/make_gift_orb.py reads and
checks against the Orb), and refuses to overwrite a release that already exists: a saved
release is never rebuilt, so later code changes cannot creep into the gifts. Part of this
fork, not Zion's tooling (docs/gift-orb-release.md).
"""
import datetime
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
BUILD = os.path.join(ROOT, ".pio", "build", "esp32-s3-amoled-175")
SLOT = 6553600          # one firmware slot (partitions_16MB_ota.csv: app0 and app1 are both this size)


def main():
    name = sys.argv[1] if len(sys.argv) > 1 else "gift-v2"
    rel = os.path.join(ROOT, "releases", name)
    if os.path.exists(os.path.join(rel, "SHA256SUMS")):
        sys.exit(f"releases/{name} is already saved; a saved release is never replaced.")
    ver = re.search(r'#define FW_VERSION "([^"]+)"', open(os.path.join(ROOT, "src", "config.h")).read()).group(1)
    if "test" in ver:
        sys.exit(f"config.h says {ver}: a test build is not a gift release.")
    files = {n: os.path.join(BUILD, n) for n in ("bootloader.bin", "partitions.bin", "firmware.bin")}
    for n, p in files.items():
        if not os.path.exists(p):
            sys.exit(f"{p} is missing: build first (pio run -e esp32-s3-amoled-175).")
    # The build must be of this very source: firmware.bin newer than every file in src/.
    newest_src = max(os.path.getmtime(p) for p in glob.glob(os.path.join(ROOT, "src", "*")))
    if os.path.getmtime(files["firmware.bin"]) < newest_src:
        sys.exit("firmware.bin is older than the source: build again first.")
    boot = sorted(glob.glob(os.path.expanduser(
        "~/.platformio/packages/framework-arduinoespressif32*/tools/partitions/boot_app0.bin")))
    files["boot_app0.bin"] = boot[0] if boot else os.path.join(ROOT, "releases", "gift-v1", "boot_app0.bin")
    size = os.path.getsize(files["firmware.bin"])
    if size > SLOT:
        sys.exit(f"firmware.bin is {size} bytes, bigger than its {SLOT}-byte slot.")

    os.makedirs(rel)
    sums = []
    for n in ("bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin"):
        shutil.copyfile(files[n], os.path.join(rel, n))
        sums.append(f"{hashlib.sha256(open(os.path.join(rel, n), 'rb').read()).hexdigest()}  {n}")
    # gift-v3 on: the card files the firmware reads (chimes, coastline), loaded by make_gift_orb.py.
    card_src = os.path.join(ROOT, "card-files")
    for dirpath, _, names in os.walk(card_src):
        for n in sorted(names):
            src = os.path.join(dirpath, n)
            relp = os.path.relpath(src, card_src)
            dst = os.path.join(rel, "card", relp)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(src, dst)
            sums.append(f"{hashlib.sha256(open(dst, 'rb').read()).hexdigest()}  card/{relp}")
    open(os.path.join(rel, "SHA256SUMS"), "w").write("\n".join(sums) + "\n")
    # 2026-12-17: the program map (firmware.elf) of this exact build, so a crash report from any
    # Orb running it can be turned into source lines (Orb Hub, Crash reports). Kept outside git
    # (about 30 MB), in Orb Hub Data/firmware-maps, named by version.
    elf = os.path.join(BUILD, "firmware.elf")
    maps = os.path.join(os.path.dirname(ROOT), "Orb Hub Data", "firmware-maps")   # ~/orb/Orb Hub Data
    if os.path.exists(elf):
        os.makedirs(maps, exist_ok=True)
        shutil.copyfile(elf, os.path.join(maps, f"{ver}.elf"))
        print(f"Program map saved: Orb Hub Data/firmware-maps/{ver}.elf")
    else:
        print("WARNING: no firmware.elf beside the build; crash reports from this release cannot be decoded.")
    try:
        commit = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"],
                                capture_output=True, text=True).stdout.strip()
        branch = subprocess.run(["git", "-C", ROOT, "rev-parse", "--abbrev-ref", "HEAD"],
                                capture_output=True, text=True).stdout.strip()
    except Exception:
        commit, branch = "?", "?"
    open(os.path.join(rel, "README.md"), "w").write(f"""# Gift Orb release {name}: {ver}

Every gift Orb is loaded from these four files, never from a fresh build, so later code
changes cannot creep into the gifts (docs/gift-orb-release.md). Part of this fork.

| | |
|---|---|
| Version | `{ver}` |
| Source | branch `{branch}`, commit `{commit}` |
| Saved | {datetime.date.today():%Y-%m-%d}, by tools/save_gift_release.py |

## Where each file goes

| File | Address |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

A NEW gift Orb is loaded with `Make Gift Orb.command` (tools/make_gift_orb.py), which erases
the chip on purpose and writes the starting state itself. On an Orb someone already uses,
write only these four files, never `erase_flash` and never a merged image, so its settings
and looks stay.

## Room left

The firmware slot is {SLOT:,} bytes and this firmware is {size:,}, so {(SLOT - size) // 1024} KB to spare.
""")
    print(f"Saved releases/{name}: {ver}, firmware {size:,} bytes ({(SLOT - size) // 1024} KB to spare).")


if __name__ == "__main__":
    main()
