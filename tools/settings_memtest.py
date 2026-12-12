#!/usr/bin/env python3
"""Settings memory test (2026-12-12): drives the Orb over the USB cable, no knob needed, and
records its whole serial log. Visits Settings many times (entering, turning through the top
menu, staying while the weather and aircraft feeds run) and every other screen, reading the
internal heap with `mem` throughout. NEVER presses (the Settings menu has Reset), so no
setting can change. Writes settings-memtest-log.txt and a summary to settings-memtest-status.txt.
Part of this fork, not Zion's tooling."""
import glob, json, re, sys, time
import serial

LOG = open("settings-memtest-log.txt", "w", buffering=1)
def log(s): LOG.write(f"{time.strftime('%H:%M:%S')} {s}\n")

port = (glob.glob("/dev/cu.usbmodem*") or [None])[0]
if not port: print("No Orb on USB."); sys.exit(1)
s = None
def opened():
    global s
    while s is None:
        try: s = serial.Serial(port, 115200, timeout=0.2); log("== port open")
        except Exception: time.sleep(0.5)
    return s

events = {"aborts": 0, "restarts": 0}
mems = []          # (where, free, largest)
where = "boot"
def pump(seconds, want_reply=False, key=None):
    """Read and log serial for `seconds`; return the first !orb reply if asked."""
    global s
    end, reply, buf = time.time() + seconds, None, b""
    while time.time() < end:
        try:
            buf += opened().read(4096)
        except Exception:
            log("== port gone (Orb restarting)"); s = None; time.sleep(0.5); continue
        *lines, buf = buf.split(b"\n")
        for raw in lines:
            t = raw.decode("utf-8", "replace").rstrip()
            if not t: continue
            log(t)
            if "abort() was called" in t or "Guru Meditation" in t: events["aborts"] += 1
            if "rst:0xc" in t or "rst:0x" in t and "USB_UART" not in t: events["restarts"] += 1
            if t.startswith("!orb {") and reply is None:
                try: got = json.loads(t[5:])
                except ValueError: got = None
                # Only the answer to THIS command: a late reply to an earlier one is skipped
                # (a stale "turned" reply read as `mem`'s answer stopped the 16:27 run).
                if got is not None and (key is None or key in got):
                    reply = got
                    if want_reply: return reply
    return reply

def cmd(line, wait=6, key=None):
    try:
        opened().write(f"?orb {line}\n".encode())
    except Exception:
        return None
    log(f">> {line}")
    return pump(wait, want_reply=True, key=key)

def mem():
    r = cmd("mem", 4, key="free")
    if r and r.get("ok") and "free" in r:
        mems.append((where, r["free"], r["largest"])); log(f"## MEM in {where}: free {r['free']} largest {r['largest']}")

print("Opening the cable (this restarts the Orb)...")
opened(); pump(3)
t0 = time.time()
while time.time() - t0 < 120:
    r = cmd("hello", 3, key="ok")
    if r and r.get("ok"): break
print("Orb is up. Letting Wi-Fi and the feeds start (40 s)...")
pump(40)
apps = (cmd("apps", key="apps") or {}).get("apps", [])
names = [a["name"] for a in apps if not a.get("hidden")]
log(f"## apps: {names}")
settings = next((a["i"] for a in apps if a["name"].lower().startswith("settings")), None)
others = [a["i"] for a in apps if not a.get("hidden") and a["i"] != settings]
where = "start"; mem()
ROUNDS = 10
for r in range(ROUNDS):
    print(f"Round {r + 1} of {ROUNDS}: Settings...")
    where = "Settings"
    cmd(f"app {settings}", 4); mem()
    for d in [1] * 6 + [-1] * 6:              # through the top menu and back: redraws only
        cmd(f"turn {d}", 1)
    mem(); pump(8); mem(); pump(8); mem()      # stay while the feeds run
    o = others[r % len(others)]
    where = f"app {o} ({next(a['name'] for a in apps if a['i'] == o)})"
    cmd(f"app {o}", 4); pump(5); mem()
summary = {"aborts": events["aborts"], "restarts": events["restarts"],
           "settings_min_free": min((f for w, f, l in mems if w == "Settings"), default=None),
           "settings_min_largest": min((l for w, f, l in mems if w == "Settings"), default=None),
           "other_min_free": min((f for w, f, l in mems if w != "Settings"), default=None),
           "readings": len(mems)}
line = ("PASS" if summary["aborts"] == 0 and summary["restarts"] == 0 else "FAIL") + " " + json.dumps(summary)
open("settings-memtest-status.txt", "w").write(f"{time.strftime('%c')} {line}\n")
log("## " + line); print(line)
