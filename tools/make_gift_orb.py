#!/usr/bin/env python3
"""Load one gift Orb, plugged in by USB, exactly like every other gift Orb.

    .venv-gift/bin/python tools/make_gift_orb.py --wifi "Network name" [--look Aviator]

What it does, in order (docs/gift-orb-release.md, step 4):

  1. FLASH the saved release (releases/gift-v2, made once by tools/save_gift_release.py),
     after checking its SHA256SUMS. The whole
     chip is erased first: whatever the Orb carried before (another firmware's settings,
     a Wi-Fi network, an Orb Studio account link, an alarm) is gone.
  2. JOIN the loading Wi-Fi, over USB. Looks go over Wi-Fi because the cable moves about
     17 KB/s and the gift set is 61 MB. The password is asked for here (or read from
     ORB_WIFI_PASSWORD) and never printed or saved by this script.
  3. LOOKS: send the gift set (theme-backups/*.orb) the way tools/load_looks.py does, wear
     the starting look, then delete anything on the memory card that is not in the gift set
     (Default, and whatever else the card came with). The card survives the erase, so a
     look already on it is compared with the folder over the cable (its theme.json) and
     replaced if it changed: a look edited in Orb Studio keeps its slug, and a slug check
     alone left the old version in place.
  4. STARTING STATE: the Orb's settings memory (nvs, 0x9000, 20 KB) is overwritten whole
     with a prepared image holding only the starting state: the starting look, the hourly
     chime on (the Bell tower is the first chime, so the default pick), every screen on.
     Overwriting all of it, rather than Settings > Reset, is deliberate: Reset leaves the
     Orb Studio link and the alarm, and keeps a backup copy of the Wi-Fi password and the
     home location, so a reset Orb would still carry the loading network's password and
     Kevin's town. Nothing of the loading survives this step. With no Wi-Fi saved, the Orb
     starts at the phone setup code, which is what the recipient should see first.
  5. CHECK, over USB, and write one line per check to releases/<release>/log/<MAC>.txt.

  gift-v3 on (Wi-Fi updates): step 3 also puts the release's card files (chimes, coastline)
  on the memory card, and asks the Orb to check its update site, which proves it can reach
  GitHub, verify Kevin's signature, and finds every card file in place.

Double-click "Make Gift Orb.command" in the Orb Workshop folder rather than typing this: it
saves the release the first time, asks for the loading Wi-Fi once, and loads Orb after Orb.

Needs the tools in .venv-gift (esptool, pyserial, esp-idf-nvs-partition-gen):
    python3 -m venv .venv-gift && .venv-gift/bin/pip install esptool pyserial esp-idf-nvs-partition-gen

Part of this fork, not Zion's tooling.
"""
import argparse
import base64
import datetime
import getpass
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import urllib.parse
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import load_looks  # noqa: E402  (read_folder, compare, send, request)
from orb_usb import Orb, find_port  # noqa: E402  (the cable; needs pyserial from .venv-gift)

# Where each release file goes; the same four addresses PlatformIO writes.
LAYOUT = [("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"), ("0xe000", "boot_app0.bin"),
          ("0x10000", "firmware.bin")]
NVS_OFFSET, NVS_SIZE = "0x9000", "0x5000"           # partitions_16MB_themeart.csv
SCREENS = ["clock", "flight", "news", "weather", "alarm", "timer"]   # phone_page.cpp kind_of()
SCREEN_NAMES = {"Clock", "Flights", "News", "Weather", "Alarm", "Timer", "Settings"}
CAPS = 57                                           # Zion's published caps; see config.h


def say(msg): print(msg, flush=True)


# ---------------------------------------------------------------- the Orb over USB
# (the Orb class and find_port are in tools/orb_usb.py, shared with tools/load_looks.py)

def esptool(port, *args):
    cmd = [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", port, "--baud", "921600", *args]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("esptool failed:\n" + (r.stdout + r.stderr)[-1500:])
    return r.stdout


# ---------------------------------------------------------------- the pieces

def check_release(rel):
    sums = {}
    for line in open(os.path.join(rel, "SHA256SUMS")):
        h, name = line.split()
        sums[name] = h
    for _, name in LAYOUT:
        got = hashlib.sha256(open(os.path.join(rel, name), "rb").read()).hexdigest()
        if sums.get(name) != got:
            sys.exit(f"{name} does not match SHA256SUMS: refusing to flash a changed release.")
    m = re.search(r"Version \| `([^`]+)`", open(os.path.join(rel, "README.md")).read())
    if not m: sys.exit("No version found in the release README.")
    return m.group(1)


def gift_set(folder):
    """{slug: (file, name, files)} for the gift looks: load_looks.read_folder, which leaves
    out " (1)" copies and refuses two versions of one look or more than the Orb can show."""
    return load_looks.read_folder(folder, say)


def nvs_image(start_slug, path):
    """The starting state, as a whole nvs partition. Types are what Preferences writes:
    putString str, putBool u8, putChar i8."""
    rows = ["key,type,encoding,value",
            "capsuleradar,namespace,,",
            f"themeSlug,data,string,{start_slug}",
            "sndChime,data,u8,1",
            "orbphone,namespace,,"] + [f"on_{k},data,i8,1" for k in SCREENS]
    csv = path + ".csv"
    open(csv, "w").write("\n".join(rows) + "\n")
    r = subprocess.run([sys.executable, "-m", "esp_idf_nvs_partition_gen", "generate", csv, path, NVS_SIZE],
                       capture_output=True, text=True)
    if r.returncode != 0 or not os.path.exists(path):
        sys.exit("Could not make the settings image:\n" + r.stdout + r.stderr)


def join_wifi(orb, ssid, password):
    b = lambda s: base64.b64encode(s.encode()).decode()
    for attempt in range(3):
        r = orb.cmd(f"wifi-join {b(ssid)} {b(password)}")
        if r and r.get("ok"):
            end = time.time() + 60
            while time.time() < end:
                st = orb.cmd("wifi-join-status") or {}
                if st.get("state") == "joined": break
                if st.get("state") == "failed": sys.exit(f"The Orb could not join {ssid}: {st.get('why')}")
                time.sleep(2)
        end = time.time() + 30
        while time.time() < end:
            w = orb.cmd("wifi") or {}
            if w.get("up") and w.get("ip") and w["ip"] != "0.0.0.0": return w["ip"]
            time.sleep(2)
        time.sleep(3)
    sys.exit(f"The Orb did not get onto {ssid}.")


def put_card_file(base, sdpath, data):
    """One card file (e.g. /orb-sounds/westminster.pcm) to the Orb's /sdput."""
    boundary = uuid.uuid4().hex
    name = sdpath.rsplit("/", 1)[-1]
    body = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"f\"; filename=\"{name}\"\r\n"
            f"Content-Type: application/octet-stream\r\n\r\n").encode() + data + f"\r\n--{boundary}--\r\n".encode()
    # Patient: right after 32 new looks the Orb spends about a minute setting them up and does
    # not answer (2026-12-16: three quick tries over ~40 s gave up on coastline.bin while the
    # next file, a few seconds later, went through). Up to ~3 minutes before giving up.
    waits = [5, 10, 20, 30, 40, 60]
    for attempt in range(len(waits) + 1):
        try:
            st, out = load_looks.request(f"{base}/sdput?path={urllib.parse.quote(sdpath)}", body,
                                         {"Content-Type": f"multipart/form-data; boundary={boundary}"}, timeout=180)
            if st == 200: return True
            raise RuntimeError(f"{st} {out[:80]!r}")
        except Exception as e:
            if attempt == len(waits): say(f"  {sdpath} FAILED: {e}"); return False
            say(f"    Orb busy, retrying {sdpath} in {waits[attempt]} s ({e})"); time.sleep(waits[attempt])


def card_files(release):
    """[(sd path, bytes)] for the release's card/ folder (gift-v3 on; none before)."""
    root = os.path.join(release, "card")
    out = []
    for dirpath, _, names in os.walk(root):
        for n in sorted(names):
            p = os.path.join(dirpath, n)
            out.append(("/" + os.path.relpath(p, root).replace(os.sep, "/"), open(p, "rb").read()))
    return out


def update_status(base, check=False):
    """The Orb's /ota/status, after asking it to check its update site if check is set."""
    try:
        if check:
            load_looks.request(base + "/ota/check", b"", timeout=20)
            time.sleep(15)
        # gift8 on: the check runs on its own task and "checking" says it is still going
        # (older firmware just answered late). Wait up to 3 minutes for it to finish.
        for _ in range(36):
            _, raw = load_looks.request(base + "/ota/status", timeout=20)
            st = json.loads(raw)
            if not st.get("checking"):
                return st
            time.sleep(5)
        return st
    except Exception as e:
        return {"error": str(e)}


def wait_reachable(base, secs=240):
    """Wait until this Mac can reach the Orb over Wi-Fi. On Kevin's Deco mesh a device that has
    just joined reaches the internet at once, but other computers on the network cannot reach
    it for a minute or more (2026-12-12: the first gift-v3 run timed out here)."""
    t0 = time.time()
    last = 0
    while time.time() - t0 < secs:
        try:
            load_looks.request(base + "/themes.json", timeout=5)
            if time.time() - t0 > 5: say(f"  reachable after {time.time() - t0:.0f} s")
            return True
        except Exception:
            if time.time() - last > 30:
                say(f"  waiting for the Orb to answer on Wi-Fi ({time.time() - t0:.0f} s)...")
                last = time.time()
            time.sleep(3)
    return False


def load(base, gifts, orb):
    """Send what is missing and replace what changed. Returns the looks that failed."""
    _, raw = load_looks.request(base + "/themes.json", timeout=20)
    on_card = json.loads(raw)
    new, changed, same, _ = load_looks.compare(on_card, gifts, orb)
    for _, (_, name, _) in changed: say(f"  changed since this card was loaded, replacing: {name}")
    total = sum(len(d) for _, (_, _, files) in new + changed for _, d in files)
    say(f"  {len(same)} already on the card and current; sending {len(new)} new and "
        f"{len(changed)} changed, {total / 1e6:.1f} MB")
    _, failed = load_looks.send(base, new, changed, on_card["active"], orb, say)
    return failed


# ---------------------------------------------------------------- the run

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--wifi", help="the loading network's name (asked for if left out)")
    ap.add_argument("--look", default="Aviator", help="the starting look, by name (default Aviator)")
    ap.add_argument("--release", default=os.path.join(ROOT, "releases", "gift-v3"))
    ap.add_argument("--looks", default=os.path.join(ROOT, "theme-backups"), help="folder of the gift set's .orb files")
    ap.add_argument("--port")
    a = ap.parse_args()

    say("Checking what goes on")
    version = check_release(a.release)
    gifts = gift_set(a.looks)
    start = [s for s, (_, n, _) in gifts.items() if n.lower() == a.look.lower()]
    if not start: sys.exit(f"No look named {a.look!r} in {a.looks}.")
    start = start[0]
    say(f"  firmware {version}, {len(gifts)} looks, starting look {a.look} ({start})")
    port = find_port(a.port)
    ssid = a.wifi or input("Loading Wi-Fi network name: ").strip()
    if not os.environ.get("ORB_WIFI_PASSWORD") and not sys.stdin.isatty():
        sys.exit(f"No password for {ssid} was given, so nothing was done. Type it in the Password box and press the button again.")
    password = os.environ.get("ORB_WIFI_PASSWORD") or getpass.getpass(f"Password for {ssid} (not shown, not saved): ")
    tmp = tempfile.mkdtemp(prefix="gift-orb-")
    nvs = os.path.join(tmp, "nvs.bin")
    nvs_image(start, nvs)
    t_begin = time.time()

    orb = Orb(port)
    say("1. Flashing (whole chip erased first)")
    esptool(port, "erase-flash")
    esptool(port, "write-flash", *[x for off, name in LAYOUT for x in (off, os.path.join(a.release, name))])
    h = orb.wait_up("after flashing")
    mac = h.get("mac", "unknown")
    say(f"  up: {h.get('fw')}, MAC {mac}")

    say(f"2. Joining {ssid} for loading")
    ip = join_wifi(orb, ssid, password)
    say(f"  on Wi-Fi at {ip}")

    say("3. Looks")
    if not wait_reachable(f"http://{ip}"):
        sys.exit(f"This Mac could not reach the Orb at {ip} over Wi-Fi for 4 minutes. Is this Mac on {ssid}? "
                 "Plug the Orb in again and press Return to retry.")
    # Remove looks that are not in the gift set BEFORE adding: the Orb lists at most 32 looks
    # (theme_select MAX_THEMES), so adding first can push the card past 32 and hide looks from
    # both this clean-up and the check (2026-12-12: Ferrari stayed, MUSEUM Watch was hidden).
    # The worn look is the starting look (set in the NVS image), which is in the set.
    def remove_extras():
        n = 0
        for t in (orb.cmd("themes") or {}).get("themes", []):
            if t["slug"] not in gifts:
                r = orb.cmd(f"delete {t['slug']}", wait=20) or {}
                say(f"  removed {t['name']} ({t['slug']})" if r.get("ok") else f"  could not remove {t['slug']}: {r}")
                n += 1 if r.get("ok") else 0
        return n
    remove_extras()
    load(f"http://{ip}", gifts, orb)
    if (orb.cmd("themes") or {}).get("active") != start:
        orb.cmd(f"theme {start}")
        time.sleep(3)
        orb.wait_up("after wearing the starting look")
    for _ in range(5):            # again, until a pass finds nothing (a look hidden past 32 shows up once others go)
        if not remove_extras(): break

    cards = card_files(a.release)
    upd = {}
    if cards:
        say(f"3b. Card files ({len(cards)}: chimes and coastline)")
        wait_reachable(f"http://{ip}")
        sent = sum(put_card_file(f"http://{ip}", p, d) for p, d in cards)
        try: load_looks.request(f"http://{ip}/installed", b"", timeout=20)
        except Exception: pass
        say(f"  sent {sent} of {len(cards)}")
        say("3c. Asking the Orb to check its update site (GitHub)")
        upd = update_status(f"http://{ip}", check=True)
        say(f"  {upd.get('status', upd.get('error', 'no answer'))}")

    say("4. Starting state (settings memory overwritten whole)")
    orb.close()
    esptool(port, "write-flash", NVS_OFFSET, nvs)
    time.sleep(3)
    orb.wait_up("after the starting state")
    time.sleep(8)     # let the boot settle before measuring memory

    say("5. Checking")
    checks = []
    def check(name, ok, detail=""):
        checks.append((name, ok, detail))
        say(f"  {'PASS' if ok else 'FAIL'}  {name}{'  ' + detail if detail else ''}")

    h = orb.cmd("hello") or {}
    check("firmware version", h.get("fw") == version, h.get("fw", "no answer"))
    check("look-settings level (caps)", h.get("caps") == CAPS, str(h.get("caps")))
    check("starting look worn", h.get("slug") == start, h.get("slug", ""))
    check("no Orb Studio account linked", not h.get("owner"), h.get("owner") or "none")
    # A board new to this card rebuilds its look artwork on the first start and can answer
    # "no looks" for a while (2026-12-16: 0 listed, then every look read back fine). Ask again.
    for _ in range(12):
        th = orb.cmd("themes") or {}
        on_card = {t["slug"] for t in th.get("themes", [])}
        if on_card == set(gifts): break
        time.sleep(5)
    check(f"exactly the {len(gifts)} gift looks", on_card == set(gifts),
          f"{len(on_card)} on the card" + (f"; extra {sorted(on_card - set(gifts))}" if on_card - set(gifts) else "")
          + (f"; missing {sorted(set(gifts) - on_card)}" if set(gifts) - on_card else ""))
    stale = [n for slug, (_, n, files) in gifts.items()
             if orb.read_file(slug, "theme.json") != load_looks.theme_json(files)]
    check("every look is the current version", not stale, "; ".join(stale) or "all match the folder")
    ws = orb.cmd("wifisaved") or {}
    check("no Wi-Fi saved", ws.get("ok") and not ws.get("saved"), ws.get("saved") or "none")
    ap_ = orb.cmd("apps") or {}
    shown = {x["name"] for x in ap_.get("apps", []) if not x.get("hidden")}
    check("screens", shown == SCREEN_NAMES, ", ".join(x["name"] for x in ap_.get("apps", []) if not x.get("hidden")))
    m = orb.cmd("mem") or {}
    check("internal memory", m.get("largest", 0) >= 16000, f"free {m.get('free')}, largest block {m.get('largest')}")
    if cards:   # gift-v3 on: Wi-Fi updates (measured in step 3c, while the loading Wi-Fi was up)
        st = upd.get("status", "")
        check("update site reached, signature verified", upd.get("site_seq", 0) > 0 and "REJECT" not in st,
              f"{st} ({upd.get('site', '?')})")
        check("card files in place (chimes, coastline)", upd.get("wants_files") is False,
              "all present" if upd.get("wants_files") is False else str(upd.get("wants_files", "unknown")))
        check("started in update slot app0, not proving", upd.get("slot") == "app0" and not upd.get("proving"),
              f"{upd.get('slot')}, proving {upd.get('proving')}")

    passed = all(ok for _, ok, _ in checks)
    logdir = os.path.join(a.release, "log")
    os.makedirs(logdir, exist_ok=True)
    log = os.path.join(logdir, mac.replace(":", "") + ".txt")
    with open(log, "w") as f:
        f.write(f"Gift Orb {mac}, loaded {datetime.datetime.now():%Y-%m-%d %H:%M}, "
                f"{time.time() - t_begin:.0f} s, {'PASSED' if passed else 'FAILED'}\n")
        f.write(f"firmware {version} from {os.path.relpath(a.release, ROOT)}, starting look {a.look}\n")
        for name, ok, detail in checks:
            f.write(f"{'PASS' if ok else 'FAIL'}  {name}{'  ' + detail if detail else ''}\n")
    say(f"\n{'READY TO BOX' if passed else 'NOT READY: see the FAIL lines'}  ({os.path.relpath(log, ROOT)})")
    say("The Orb should be showing the phone setup code." if passed else "")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
