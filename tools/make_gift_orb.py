#!/usr/bin/env python3
"""Load one gift Orb, plugged in by USB, exactly like every other gift Orb.

    .venv-gift/bin/python tools/make_gift_orb.py --wifi "Network name" [--look Aviator]

What it does, in order (docs/gift-orb-release.md, step 4):

  1. FLASH the saved release (releases/gift-v1), after checking its SHA256SUMS. The whole
     chip is erased first: whatever the Orb carried before (another firmware's settings,
     a Wi-Fi network, an Orb Studio account link, an alarm) is gone.
  2. JOIN the loading Wi-Fi, over USB. Looks go over Wi-Fi because the cable moves about
     17 KB/s and the gift set is 61 MB. The password is asked for here (or read from
     ORB_WIFI_PASSWORD) and never printed or saved by this script.
  3. LOOKS: send the gift set (theme-backups/*.orb) the way tools/load_looks.py does, wear
     the starting look, then delete anything on the memory card that is not in the gift set
     (Default, and whatever else the card came with).
  4. STARTING STATE: the Orb's settings memory (nvs, 0x9000, 20 KB) is overwritten whole
     with a prepared image holding only the starting state: the starting look, the hourly
     chime on (the Bell tower is the first chime, so the default pick), every screen on.
     Overwriting all of it, rather than Settings > Reset, is deliberate: Reset leaves the
     Orb Studio link and the alarm, and keeps a backup copy of the Wi-Fi password and the
     home location, so a reset Orb would still carry the loading network's password and
     Kevin's town. Nothing of the loading survives this step. With no Wi-Fi saved, the Orb
     starts at the phone setup code, which is what the recipient should see first.
  5. CHECK, over USB, and write one line per check to releases/gift-v1/log/<MAC>.txt.

Needs the tools in .venv-gift (esptool, pyserial, esp-idf-nvs-partition-gen):
    python3 -m venv .venv-gift && .venv-gift/bin/pip install esptool pyserial esp-idf-nvs-partition-gen

Part of this fork, not Zion's tooling.
"""
import argparse
import base64
import datetime
import getpass
import glob
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import load_looks  # noqa: E402  (read_bundle, put_file, request)

try:
    import serial  # noqa: E402
except ImportError:
    sys.exit("pyserial missing: run this with .venv-gift/bin/python (see the top of this file)")

# Where each release file goes; the same four addresses PlatformIO writes.
LAYOUT = [("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"), ("0xe000", "boot_app0.bin"),
          ("0x10000", "firmware.bin")]
NVS_OFFSET, NVS_SIZE = "0x9000", "0x5000"           # partitions_16MB_themeart.csv
SCREENS = ["clock", "flight", "news", "weather", "alarm", "timer"]   # phone_page.cpp kind_of()
SCREEN_NAMES = {"Clock", "Flights", "News", "Weather", "Alarm", "Timer", "Settings"}
CAPS = 57                                           # Zion's published caps; see config.h


def say(msg): print(msg, flush=True)


# ---------------------------------------------------------------- the Orb over USB

class Orb:
    """`?orb <command>` over the USB serial line; answers come back as `!orb {json}`."""

    def __init__(self, port):
        self.port = port
        self.s = None

    def close(self):
        if self.s:
            try: self.s.close()
            except Exception: pass
        self.s = None

    def _open(self):
        if self.s: return
        self.s = serial.Serial(self.port, 115200, timeout=0.3)

    def cmd(self, line, wait=8.0):
        """Send one command and return its JSON answer, or None if none came in time."""
        try:
            self._open()
            self.s.reset_input_buffer()
            self.s.write(f"?orb {line}\n".encode())
            end, buf = time.time() + wait, b""
            while time.time() < end:
                buf += self.s.read(4096)
                for raw in buf.split(b"\n"):
                    t = raw.decode("utf-8", "replace").strip()
                    if t.startswith("!orb {") and t.endswith("}"):
                        try: return json.loads(t[5:])
                        except ValueError: pass
            return None
        except (serial.SerialException, OSError):
            self.close()       # the port vanishes while the Orb restarts; reopen next time
            return None

    def wait_up(self, what, timeout=240):
        """Until the Orb answers hello (it restarts after a flash, a look change, a reset)."""
        end = time.time() + timeout
        while time.time() < end:
            h = self.cmd("hello", wait=3)
            if h and h.get("ok"): return h
            time.sleep(2)
        raise SystemExit(f"The Orb did not come back {what} within {timeout} s.")


def find_port(given):
    if given: return given
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if len(ports) != 1:
        sys.exit(f"Found {len(ports)} USB ports {ports}: plug in exactly one Orb, or pass --port.")
    return ports[0]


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
    """{slug: (file, name, files)} for the gift looks. Where two files are the same look by
    name, the one without a " (1)" style copy suffix wins, whatever the sort order says:
    "Steam Punk (1).orb" sorts before "Steam Punk.orb" and is the copy."""
    picked = {}
    copy = re.compile(r" \(\d+\)\.orb$")
    for fn in sorted(os.listdir(folder), key=lambda f: (bool(copy.search(f)), f)):
        if not fn.endswith(".orb"): continue
        slug, name, files = load_looks.read_bundle(os.path.join(folder, fn))
        if name.strip().lower() in {n.strip().lower() for _, n, _ in picked.values()}:
            say(f"  {fn}: same look as one already in the set, left out")
            continue
        picked[slug] = (fn, name, files)
    return picked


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


def load(base, gifts):
    _, raw = load_looks.request(base + "/themes.json", timeout=20)
    have = {t["slug"] for t in json.loads(raw)["themes"]}
    todo = [(s, v) for s, v in gifts.items() if s not in have]
    total = sum(len(d) for _, (_, _, files) in todo for _, d in files)
    say(f"  {len(gifts) - len(todo)} already on the card; sending {len(todo)}, {total / 1e6:.1f} MB")
    t0, sent = time.time(), 0
    for slug, (fn, name, files) in todo:
        for f, data in files:
            load_looks.put_file(base, slug, f, data); sent += len(data)
        say(f"    {name}: {sent / 1e6:.1f} of {total / 1e6:.1f} MB, {sent / 1e3 / max(time.time() - t0, 0.1):.0f} KB/s")
    if todo:
        try: load_looks.request(base + "/installed", b"", timeout=20)
        except Exception: pass


# ---------------------------------------------------------------- the run

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--wifi", help="the loading network's name (asked for if left out)")
    ap.add_argument("--look", default="Aviator", help="the starting look, by name (default Aviator)")
    ap.add_argument("--release", default=os.path.join(ROOT, "releases", "gift-v1"))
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
    load(f"http://{ip}", gifts)
    if (orb.cmd("themes") or {}).get("active") != start:
        orb.cmd(f"theme {start}")
        time.sleep(3)
        orb.wait_up("after wearing the starting look")
    for t in (orb.cmd("themes") or {}).get("themes", []):
        if t["slug"] not in gifts:
            r = orb.cmd(f"delete {t['slug']}", wait=20) or {}
            say(f"  removed {t['name']} ({t['slug']})" if r.get("ok") else f"  could not remove {t['slug']}: {r}")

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
    th = orb.cmd("themes") or {}
    on_card = {t["slug"] for t in th.get("themes", [])}
    check(f"exactly the {len(gifts)} gift looks", on_card == set(gifts),
          f"{len(on_card)} on the card" + (f"; extra {sorted(on_card - set(gifts))}" if on_card - set(gifts) else "")
          + (f"; missing {sorted(set(gifts) - on_card)}" if set(gifts) - on_card else ""))
    ws = orb.cmd("wifisaved") or {}
    check("no Wi-Fi saved", ws.get("ok") and not ws.get("saved"), ws.get("saved") or "none")
    ap_ = orb.cmd("apps") or {}
    shown = {x["name"] for x in ap_.get("apps", []) if not x.get("hidden")}
    check("screens", shown == SCREEN_NAMES, ", ".join(x["name"] for x in ap_.get("apps", []) if not x.get("hidden")))
    m = orb.cmd("mem") or {}
    check("internal memory", m.get("largest", 0) >= 16000, f"free {m.get('free')}, largest block {m.get('largest')}")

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
