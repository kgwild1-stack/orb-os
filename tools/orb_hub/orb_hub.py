#!/usr/bin/env python3
"""Orb Hub: Kevin's one place to decide what every Orb carries, try it on the test Orb, and
send it to everyone. Runs on the Mac, in the browser, at http://127.0.0.1:8770.

Double-click "Orb Hub.command" in the orb folder. Nothing here runs on its own.

  Looks     the set every Orb carries (at most 32). Remove, swap, add .orb files you
            downloaded. Removed looks stay in the library (Orb Hub Data/library); nothing
            is ever deleted from the Mac.
  Software  which firmware the update site offers (what is there now, or a newer build
            made by "Make Update Release").
  Features  switches for later features. Shown, not working yet.
  Orbs      the Orbs made by Make Gift Orb, from their logs.

By cable (nothing leaves this Mac):
  "Load onto my Orb by cable": the set goes onto whichever Orb is plugged in by USB (it must
     already be on Wi-Fi: the looks travel by Wi-Fi, the cable is used to find the Orb and to
     compare each look's version). Its settings are kept. Looks the Hub knows that are not in
     the set are removed; looks added from the Orb's phone page stay. Once a set has been sent
     to everyone, that Orb also follows the sent set overnight, so a look removed only by
     cable comes back until the new set is sent.

Publishing (the only thing that changes anything outside this Mac):
  1. "Try on test Orb": the update site gets the new set with "only": [test Orb MAC], so
     every other Orb ignores it. The Hub asks the test Orb to install now, waits for it to
     come back, and checks that the Orb itself says it now matches.
  2. "Send to everyone": the same thing again without "only". Orbs pick it up overnight
     (2 to 5 a.m.), never near an alarm or a running timer.
  "Put it back": the last set sent to everyone goes back to the test Orb.
  Send to everyone needs the set tried on the test Orb over Wi-Fi, or, once one Wi-Fi try
  has ever passed ("wifi_proven"), loaded and checked by cable.

Every publish is signed with Kevin's key (Orb Update Key, never leaves this Mac), committed
to the main branch in "Orb Software - site", and pushed to origin (GitHub Pages serves it).
Never pushes to upstream; never runs Zion's publish tools. Part of this fork.
"""
import base64
import datetime
import hashlib
import http.server
import json
import os
import random
import re
import shutil
import socketserver
import struct
import subprocess
import sys
import threading
import time
import traceback
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.abspath(os.path.join(HERE, "..", ".."))          # Orb Software - update work
ORB = os.path.dirname(WORK)                                       # ~/orb
MAIN = os.path.join(ORB, "Orb Software")
SITE = os.path.join(ORB, "Orb Software - site")                   # worktree on main
KEY = os.path.join(ORB, "Orb Update Key", "orb-update-private.pem")
PUB = os.path.join(ORB, "Orb Update Key", "orb-update-public.pem")
DATA = os.path.join(ORB, "Orb Hub Data")
LIB = os.path.join(DATA, "library")
STATE = os.path.join(DATA, "hub.json")
LOG = os.path.join(DATA, "hub-log.txt")
ON_EVERY = os.path.join(DATA, "on every Orb")    # the set sent to everyone, as .orb files: Make Gift Orb loads this
SITE_URL = "https://kgwild1-stack.github.io/orb-os/updates/"
PORT = 8770
MAX_LOOKS = 32
CABLE_DIR = os.path.join(DATA, "cable load")  # scratch copy of the set for "Load onto my Orb by cable"
PY_GIFT = os.path.join(MAIN, ".venv-gift", "bin", "python")
GIFT_RELEASE = os.path.join(WORK, "releases", "gift-v7")   # what Make a gift Orb loads (same as Make Gift Orb.command)
GIFT_WIFI_NAME = os.path.join(MAIN, ".gift-wifi-name")       # the loading network last used (shared with the command)
TEST_MAC = "C4:9E:7E:0A:FD:E0"
MANUAL_PDF = os.path.join(WORK, "docs", "gift-insert", "the-orb-owners-manual.pdf")  # the box insert
sys.path.insert(0, os.path.join(WORK, "tools"))

# ---- small helpers --------------------------------------------------------------------------
def now():
    return datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")

def sha(b):
    return hashlib.sha256(b).hexdigest()

def log(line):
    os.makedirs(DATA, exist_ok=True)
    with open(LOG, "a") as f:
        f.write(f"{now()}  {line}\n")

def run(cmd, cwd=None, check=True):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if check and r.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd[:3])} failed: {(r.stderr or r.stdout).strip()[:400]}")
    return r

def git(*args, check=True):
    return run(["git", "-c", "user.name=Orb Hub", "-c", "user.email=kgwild1-stack@users.noreply.github.com",
                *args], cwd=SITE, check=check)

def curl(url, timeout=20):
    """HTTPS through the Mac's own curl (system certificates; Python's may be missing)."""
    r = subprocess.run(["curl", "-sfL", "--max-time", str(timeout), url], capture_output=True)
    if r.returncode != 0:
        raise RuntimeError(f"could not fetch {url} (curl {r.returncode})")
    return r.stdout

def orb_get(addr, path, timeout=10, data=None):
    req = urllib.request.Request(f"http://{addr}{path}", data=data, method="POST" if data is not None else "GET")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()

def orb_json(addr, path, timeout=10):
    return json.loads(orb_get(addr, path, timeout))

def orb_press(addr, path, timeout=20):
    """Press one of the Orb's /ota buttons (check, install). The Orb answers at once with a
    redirect to /ota and only then starts the work, ON the thread that serves its pages
    (orb_update.cpp tick), so following the redirect waits for the whole GitHub check. The
    first real Try on test Orb (2026-12-12 14:40) timed out exactly that way. So: no redirect."""
    import http.client
    host, _, port = addr.partition(":")
    c = http.client.HTTPConnection(host, int(port or 80), timeout=timeout)
    try:
        c.request("POST", path, body=b"", headers={"Content-Length": "0"})
        r = c.getresponse()
        r.read()
        if r.status not in (200, 302, 303):
            raise RuntimeError(f"the Orb answered {r.status} to {path}")
    finally:
        c.close()

def orb_status(addr, minutes=3):
    """/ota/status once the Orb's check has finished. Older firmware ran the check on the
    thread that serves its pages, so it simply did not answer until done; since 2026-12-17
    (gift8) the check runs on its own task, the Orb answers at once, and "checking" says
    whether the check is still going. Waits out either kind."""
    t0, last = time.time(), None
    while time.time() - t0 < minutes * 60:
        try:
            st = orb_json(addr, "/ota/status", 10)
            if not st.get("checking"):
                return st
            last = "still checking its update site"
        except Exception as e:
            last = e
        time.sleep(5)
    raise RuntimeError(f"the test Orb stopped answering ({last})")

# ---- looks library ----------------------------------------------------------------------------
def read_orb(b):
    if b[:8] != b"ORBTHM01":
        raise ValueError("not an Orb look (.orb)")
    o = 8
    n = struct.unpack_from("<H", b, o)[0]; o += 2
    slug = b[o:o + n].decode(); o += n
    count = struct.unpack_from("<H", b, o)[0]; o += 2
    files = []
    for _ in range(count):
        n = struct.unpack_from("<H", b, o)[0]; o += 2
        name = b[o:o + n].decode(); o += n
        size = struct.unpack_from("<I", b, o)[0]; o += 4
        files.append((name, b[o:o + size])); o += size
    if not re.fullmatch(r"[a-z0-9-]{1,31}", slug):
        raise ValueError(f"odd look id {slug!r}")
    for name, _ in files:
        if not re.fullmatch(r"[A-Za-z0-9_.-]{1,47}", name) or ".." in name:
            raise ValueError(f"odd file name {name!r} in {slug}")
    tj = dict(files).get("theme.json")
    if tj is None:
        raise ValueError(f"{slug} has no theme.json")
    try:
        name = json.loads(tj.decode("utf-8")).get("name") or slug
    except Exception:
        name = slug
    return slug, name, [(n, d) for n, d in files if n != "_installed"]

# The picture shown for a look: its thumb.png, or, like the Orb's own phone page when a look
# has none (phone_page.cpp handle_thumb), the first of its face images.
FACES = ("thumb.png", "clock_plate.png", "splash.png", "menu_plate.png", "settings_plate.png")
def face_picture(files):
    return next((files[f] for f in FACES if files.get(f)), None)

_lib_cache = {}
def library():
    """{slug: {name, path, check, kb, files}} for every .orb in the library."""
    out = {}
    for fn in sorted(os.listdir(LIB)):
        if not fn.endswith(".orb"):
            continue
        p = os.path.join(LIB, fn)
        st = os.stat(p)
        key = (p, st.st_mtime, st.st_size)
        if key not in _lib_cache:
            try:
                slug, name, files = read_orb(open(p, "rb").read())
            except Exception as e:
                log(f"library: skipped {fn}: {e}")
                continue
            _lib_cache[key] = {"slug": slug, "name": name, "path": p, "check": sha(dict(files)["theme.json"]),
                               "kb": sum(len(d) for _, d in files) // 1024,
                               "thumb": face_picture(dict(files))}
        e = _lib_cache[key]
        out[e["slug"]] = e
    return out

# ---- state ------------------------------------------------------------------------------------
LOCK = threading.Lock()

def load_state():
    with open(STATE) as f:
        return json.load(f)

def save_state(s):
    tmp = STATE + ".new"
    with open(tmp, "w") as f:
        json.dump(s, f, indent=1)
    os.replace(tmp, STATE)

def first_run():
    """Library from the gift set (Orb Software/theme-backups); the set = all of them, which is
    exactly what Make Gift Orb put on every Orb."""
    os.makedirs(LIB, exist_ok=True)
    if os.path.exists(STATE):
        return
    src = os.path.join(MAIN, "theme-backups")
    slugs = []
    for fn in sorted(os.listdir(src)):
        if fn.endswith(".orb"):
            b = open(os.path.join(src, fn), "rb").read()
            slug, name, _ = read_orb(b)
            if slug in slugs:
                continue
            with open(os.path.join(LIB, slug + ".orb"), "wb") as f:
                f.write(b)
            slugs.append(slug)
    lib = library()
    slugs.sort(key=lambda s: lib[s]["name"].lower())
    save_state({"set": slugs, "replaces": {}, "ever": list(slugs),
                "everyone": None, "test": None,
                "test_orb": {"mac": TEST_MAC, "address": "theorb.local"},
                "use_new_firmware": False})
    log(f"first run: library of {len(slugs)} looks from theme-backups")

# ---- firmware sources ---------------------------------------------------------------------------
def site_manifest_local():
    p = os.path.join(SITE, "updates", "manifest.json")
    return json.load(open(p)) if os.path.exists(p) else None

def work_build():
    """The newest signed build made by "Make Update Release" in the work folder, if any."""
    p = os.path.join(WORK, "updates", "manifest.json")
    if not os.path.exists(p):
        return None
    m = json.load(open(p))
    fw = m.get("firmware") or {}
    f = os.path.join(WORK, "updates", fw.get("url", ""))
    if not fw or not os.path.exists(f) or sha(open(f, "rb").read()) != fw.get("sha256"):
        return None
    return {"seq": m["seq"], "version": m["version"], "file": f, "url": fw["url"], "size": fw["size"], "sha256": fw["sha256"]}

def firmware_choice(s):
    site = site_manifest_local() or {}
    cur = {"seq": site.get("seq", 0), "version": site.get("version", "?"), **(site.get("firmware") or {})}
    new = work_build()
    if s.get("use_new_firmware") and new and new["seq"] > cur["seq"]:
        return new, True
    return cur, False

# ---- publishing -----------------------------------------------------------------------------------
def ensure_site(say):
    if not os.path.exists(os.path.join(SITE, ".git")):
        say("Setting up the site folder (one time)...")
        run(["git", "worktree", "add", SITE, "main"], cwd=MAIN)
    git("fetch", "origin", "main")
    r = git("merge", "--ff-only", "origin/main", check=False)
    if r.returncode != 0:
        raise RuntimeError("the site folder's main branch has changes GitHub does not; stopping so nothing is lost:\n"
                           + (r.stderr or r.stdout)[:300])

def build_site(s, looks, only, say):
    """Write updates/ in the site folder: looks, card files, firmware, signed manifest.
    Returns the manifest bytes."""
    lib = library()
    up = os.path.join(SITE, "updates")
    os.makedirs(up, exist_ok=True)
    fw, is_new = firmware_choice(s)
    if is_new:
        shutil.copyfile(fw["file"], os.path.join(up, fw["url"]))
        say(f"Firmware: new build {fw['version']} (seq {fw['seq']})")
    elif not fw.get("url") or not os.path.exists(os.path.join(up, fw["url"])):
        raise RuntimeError("the site has no firmware file; make an update release first")
    # card files (chimes, coastline), the same ones every release carries
    card_src = os.path.join(WORK, "card-files")
    card_dst = os.path.join(up, "card")
    files = []
    for root, _, names in os.walk(card_src):
        for n in sorted(names):
            p = os.path.join(root, n)
            rel = os.path.relpath(p, card_src)
            d = os.path.join(card_dst, rel)
            os.makedirs(os.path.dirname(d), exist_ok=True)
            b = open(p, "rb").read()
            if not os.path.exists(d) or open(d, "rb").read() != b:
                with open(d, "wb") as f:
                    f.write(b)
            files.append({"path": "/" + rel, "url": "card/" + rel, "size": len(b), "sha256": sha(b)})
    # looks: one folder per look VERSION (slug-<hash>), so GitHub's cache can never mix versions
    ldir = os.path.join(up, "looks")
    os.makedirs(ldir, exist_ok=True)
    keep, entries = set(), []
    for slug in looks:
        e = lib[slug]
        folder = f"{slug}-{e['check'][:10]}"
        keep.add(folder)
        fdir = os.path.join(ldir, folder)
        _, _, lf = read_orb(open(e["path"], "rb").read())
        idx = [{"name": n, "size": len(d), "sha256": sha(d)} for n, d in lf]
        if not os.path.exists(os.path.join(fdir, "files.json")):
            os.makedirs(fdir, exist_ok=True)
            for n, d in lf:
                with open(os.path.join(fdir, n), "wb") as f:
                    f.write(d)
            with open(os.path.join(fdir, "files.json"), "w") as f:
                json.dump(idx, f, separators=(",", ":"))
        ib = open(os.path.join(fdir, "files.json"), "rb").read()
        entries.append({"slug": slug, "name": e["name"], "check": e["check"],
                        "index": f"looks/{folder}/files.json", "index_size": len(ib), "index_sha256": sha(ib)})
    for d in os.listdir(ldir):
        if d not in keep:
            shutil.rmtree(os.path.join(ldir, d))
    remove = sorted(set(s["ever"]) - set(looks))
    m = {"format": 1, "seq": fw["seq"], "version": fw["version"],
         "firmware": {"url": fw["url"], "size": fw["size"], "sha256": fw["sha256"]},
         "files": files, "looks": entries, "remove": remove,
         "replaces": {k: v for k, v in s["replaces"].items() if k in remove and v in looks},
         "published_by": "Orb Hub", "at": now()}
    if only:
        m["only"] = only
    raw = json.dumps(m, indent=1).encode()
    if len(raw) > 40 * 1024:
        raise RuntimeError(f"manifest is {len(raw)} bytes; the Orb reads at most 48 KB")
    with open(os.path.join(up, "manifest.json"), "wb") as f:
        f.write(raw)
    run(["openssl", "dgst", "-sha256", "-sign", KEY, "-out", os.path.join(up, "manifest.sig"),
         os.path.join(up, "manifest.json")])
    run(["openssl", "dgst", "-sha256", "-verify", PUB, "-signature", os.path.join(up, "manifest.sig"),
         os.path.join(up, "manifest.json")])
    say(f"Signed: {len(entries)} looks, {len(remove)} to remove" + (f", only for {', '.join(only)}" if only else ", for every Orb"))
    return raw, fw, is_new

def push(msg, say):
    git("add", "-A", "-f", "updates")
    if git("diff", "--cached", "--quiet", check=False).returncode == 0:
        say("Nothing changed on the site.")
        return
    git("commit", "-q", "-m", msg)
    say("Sending to GitHub...")
    git("push", "-q", "origin", "main")
    say("Sent.")

def wait_site(raw, say, minutes=15):
    want = sha(raw)
    t0 = time.time()
    say("Waiting for GitHub to put it on the update site (usually 1 to 3 minutes)...")
    while time.time() - t0 < minutes * 60:
        try:
            if sha(curl(SITE_URL + "manifest.json?hub=" + str(random.getrandbits(32)))) == want:
                say(f"On the update site after {time.time() - t0:.0f} s.")
                return
        except Exception:
            pass
        time.sleep(10)
    raise RuntimeError("GitHub did not show the new update site within 15 minutes "
                       "(check the Actions tab of kgwild1-stack/orb-os)")

def publish(s, looks, only, say, label):
    ensure_site(say)
    raw, fw, is_new = build_site(s, looks, only, say)
    push(f"Orb Hub: {label} ({len(looks)} looks{', firmware ' + fw['version'] if is_new else ''})", say)
    wait_site(raw, say)
    return fw, is_new

# ---- the test Orb ------------------------------------------------------------------------------------
def find_test_orb(s, say):
    t = s["test_orb"]
    for addr in [t.get("address"), t.get("ip"), "theorb.local"]:
        if not addr:
            continue
        try:
            st = orb_json(addr, "/ota/status", 8)
            if st.get("mac", "").upper() == t["mac"].upper():
                return addr, st
            say(f"{addr} answered, but it is a different Orb ({st.get('mac')})")
        except Exception:
            pass
    raise RuntimeError("The test Orb is not answering on Wi-Fi. Make sure it is on and on your Wi-Fi "
                       "(the Orbs tab can put it on Wi-Fi over the USB cable), then try again.")

def install_on_test(s, looks, say):
    """Ask the test Orb to install now, wait for it, and check it now matches."""
    addr, st = find_test_orb(s, say)
    say(f"Test Orb found at {addr} ({st.get('version')}).")
    before = st.get("last", "")
    # It must see the new manifest first (GitHub's cache can lag behind for a minute)
    t0 = time.time()
    while True:
        orb_press(addr, "/ota/check")
        time.sleep(12)
        st = orb_status(addr)
        if st.get("wants_looks") or st.get("wants_files") or st.get("wants_firmware"):
            break
        if "REJECT" in st.get("status", ""):
            raise RuntimeError(f"The Orb refused the update site: {st['status']}")
        if time.time() - t0 > 240:
            say(f"The test Orb says: {st.get('status')}")
            say("It already matches; nothing to install.")
            return addr
        time.sleep(10)
    say(f"The test Orb sees it: {st.get('status')}")
    orb_press(addr, "/ota/install")
    say("Installing: the Orb restarts, downloads, and restarts again. Its screen stays dark meanwhile.")
    t0 = time.time()
    time.sleep(20)
    while time.time() - t0 < 30 * 60:
        try:
            st = orb_json(addr, "/ota/status", 6)
            if st.get("last", "") != before:
                break
        except Exception:
            pass
        time.sleep(10)
    else:
        raise RuntimeError("The test Orb did not come back within 30 minutes")
    say(f"Back after {time.time() - t0:.0f} s. The Orb says: {st.get('last')}")
    # Verify: what is on its card, and does it itself say it now matches (theme.json hashes)?
    th = orb_json(addr, "/themes.json", 20)
    on = {t["slug"] for t in th.get("themes", [])}
    missing = [x for x in looks if x not in on]
    stale = [x for x in set(s["ever"]) - set(looks) if x in on]
    orb_press(addr, "/ota/check")
    time.sleep(15)
    st = orb_status(addr)
    ok = not missing and not stale and not st.get("wants_looks") and not st.get("wants_files")
    lib = library()
    say(f"Looks on the test Orb: {len(on)}" + (f"; MISSING {', '.join(lib[x]['name'] for x in missing)}" if missing else "")
        + (f"; STILL THERE {', '.join(lib.get(x, {'name': x})['name'] for x in stale)}" if stale else ""))
    say(f"Orb's own check: {st.get('status')}")
    if not ok:
        raise RuntimeError("The test Orb does not match yet (see above). Nothing was sent to the other Orbs.")
    say("The test Orb matches exactly.")
    return addr

# ---- jobs (one at a time, shown live in the page) ------------------------------------------------------
JOB = {"running": False, "title": "", "lines": [], "result": None, "done_at": None}

def start_job(title, fn):
    with LOCK:
        if JOB["running"]:
            return False
        JOB.update(running=True, title=title, lines=[], result=None, done_at=None)
    def say(line):
        JOB["lines"].append(f"{time.strftime('%H:%M:%S')}  {line}")
        log(f"[{title}] {line}")
    def body():
        try:
            fn(say)
            JOB["result"] = "ok"
        except Exception as e:
            say(f"STOPPED: {e}")
            log(traceback.format_exc())
            JOB["result"] = "failed"
        finally:
            JOB["running"] = False
            JOB["done_at"] = now()
    threading.Thread(target=body, daemon=True).start()
    return True

def job_try_test(say):
    s = load_state()
    looks = list(s["set"])
    fw, is_new = publish(s, looks, [s["test_orb"]["mac"]], say, "try on the test Orb")
    s = load_state()
    s["test"] = {"looks": looks, "at": now(), "fw_seq": fw["seq"], "verified": False}
    s["ever"] = sorted(set(s["ever"]) | set(looks))
    save_state(s)
    install_on_test(s, looks, say)
    s = load_state()
    s["test"]["verified"] = True
    if not s.get("wifi_proven"):
        s["wifi_proven"] = now()
        say("First Wi-Fi look update passed: from now on a set checked by cable can be sent to everyone.")
    save_state(s)
    say("Done. Look at the test Orb; if you like it, press Send to everyone.")

def mirror_on_every(looks, say):
    """Keep "Orb Hub Data/on every Orb" = exactly the set every Orb has, so a gift Orb made
    with Make Gift Orb starts with the same looks the update site gives everyone else."""
    lib = library()
    os.makedirs(ON_EVERY, exist_ok=True)
    want = {f"{x}.orb": lib[x]["path"] for x in looks}
    for fn in os.listdir(ON_EVERY):
        if fn.endswith(".orb") and fn not in want:
            os.remove(os.path.join(ON_EVERY, fn))
    for fn, src in want.items():
        d = os.path.join(ON_EVERY, fn)
        if not os.path.exists(d) or open(d, "rb").read() != open(src, "rb").read():
            shutil.copyfile(src, d)
    say(f'"on every Orb" folder updated ({len(want)} looks) for Make Gift Orb.')

def job_send_everyone(say):
    s = load_state()
    if not ready_to_send(s):
        raise RuntimeError("Load this set onto your Orb by cable (or try it on the test Orb) first; "
                           "it has changed since. Before the very first send, one Wi-Fi try on the test Orb is needed.")
    looks = list(s["set"])
    fw, is_new = publish(s, looks, None, say, "send to everyone")
    s = load_state()
    s["everyone"] = {"looks": looks, "at": now(), "fw_seq": fw["seq"]}
    s["ever"] = sorted(set(s["ever"]) | set(looks))
    save_state(s)
    mirror_on_every(looks, say)
    say("Done. Every Orb picks this up tonight between 2 and 5 a.m.")

def job_put_back(say):
    s = load_state()
    if s.get("everyone"):
        looks = s["everyone"]["looks"]
    else:
        looks = s.get("gift_set") or s["ever"]
    s["set"] = list(looks)
    save_state(s)
    say(f"Putting the test Orb back to the set every Orb has ({len(looks)} looks).")
    publish(s, looks, [s["test_orb"]["mac"]], say, "put the test Orb back")
    install_on_test(s, looks, say)
    s = load_state()
    s["test"] = None
    save_state(s)
    say("Done. The test Orb is back where it was.")

def ready_to_send(s):
    t, c = s.get("test"), s.get("cable")
    if t and t.get("verified") and t["looks"] == s["set"]:
        return True
    return bool(s.get("wifi_proven") and c and c.get("verified") and c["looks"] == s["set"])

def free_cable_port():
    """The Orb's USB port, refusing while another program has it (2026-12-12: a Wi-Fi step
    mid-way broke a Make Gift Orb run; opening the port restarted the Orb until orb_usb's
    open_quietly, 2026-12-17, and two programs on one port still confuse each other)."""
    import orb_usb
    try:
        port = orb_usb.find_port(None)
    except SystemExit as e:
        raise RuntimeError(str(e) or "No Orb found on the USB cable.")
    busy = subprocess.run(["lsof", "-t", port], capture_output=True, text=True).stdout.split()
    if busy:
        raise RuntimeError("Another program is using the Orb's USB cable right now (Make Gift Orb?). "
                           "Wait for it to finish, then try again. Nothing was done.")
    return port

def job_cable_load(say):
    """The Hub's set onto the Orb plugged in by USB, settings kept. Same order as the Orbs'
    own overnight update (orb_update.cpp install_looks): the worn look handed over first if it
    is being dropped, then dropped looks removed, then new and changed looks sent. Removing
    first matters: the Orb lists at most 32 looks (theme_select MAX_THEMES), so with a 33rd on
    the card one is hidden and a check could miss it. Sending and the version check are
    load_looks.py's (tested on every gift Orb), used here as a module over one cable session."""
    import orb_usb
    import load_looks as ll
    s = load_state()
    looks = list(s["set"])
    lib = library()
    known = set(lib) | set(s["ever"]) | set(s.get("gift_set") or [])
    port = free_cable_port()
    os.makedirs(CABLE_DIR, exist_ok=True)               # the set as a folder of .orb files
    for fn in os.listdir(CABLE_DIR):
        if fn.endswith(".orb"):
            os.remove(os.path.join(CABLE_DIR, fn))
    for x in looks:
        shutil.copyfile(lib[x]["path"], os.path.join(CABLE_DIR, x + ".orb"))
    say(f"Opening the USB cable on {port} (settings are kept)...")
    orb = orb_usb.Orb(port)
    try:
        try:
            orb.wait_up("on the cable", 120)
            w = orb.cmd("wifi") or {}
            if not (w.get("up") and w.get("ip") and w["ip"] != "0.0.0.0"):
                raise RuntimeError("The Orb isn't on Wi-Fi yet. Put it on Wi-Fi first (Orbs tab), then load again.")
            ip = w["ip"]
            base = "http://" + ip
            say(f"Orb on the cable, on Wi-Fi at {ip}.")
            mac = None
            try:
                mac = (orb_json(ip, "/ota/status", 10).get("mac") or "").upper() or None
            except Exception:
                pass
            # 1. hand over the worn look if it is being dropped
            th = orb_json(ip, "/themes.json", 20)
            on = [t["slug"] for t in th.get("themes", [])]
            drop = [x for x in on if x in known and x not in looks]
            active = th.get("active")
            if active in drop:
                nxt = s["replaces"].get(active)
                if nxt not in looks or nxt not in on:
                    nxt = next((x for x in looks if x in on), None)
                if not nxt:
                    raise RuntimeError("None of the set's looks is on the Orb yet; not removing the one it is wearing.")
                say(f"It is wearing {lib.get(active, {'name': active})['name']}, which is being removed: switching to {lib[nxt]['name']} first.")
                orb_get(ip, "/theme?slug=" + urllib.parse.quote(nxt), 15)
                time.sleep(5)
                orb.wait_up("after switching looks", 180)
                if orb_json(ip, "/themes.json", 20).get("active") != nxt:
                    raise RuntimeError("The Orb did not switch looks; nothing was removed.")
            # 2. remove dropped looks (before adding, so the Orb never holds more than 32)
            for x in drop:
                r = orb.cmd(f"delete {x}", wait=20) or {}
                say(f"  removed {lib.get(x, {'name': x})['name']}" if r.get("ok") else
                    f"  could not remove {lib.get(x, {'name': x})['name']}: {r.get('error', 'no answer')}")
            # 3. send new looks, replace changed ones (each look's version compared over the cable)
            on_orb = json.loads(ll.request(base + "/themes.json", timeout=20)[1])
            folder = ll.read_folder(CABLE_DIR, say=lambda m: say("  " + m))
            say("Comparing each look on the Orb with the set (over the cable)...")
            new, changed, same, _ = ll.compare(on_orb, folder, orb)
            say(f"  {len(same)} already current" + (f"; new: {', '.join(v[1] for _, v in new)}" if new else "")
                + (f"; CHANGED, replacing: {', '.join(v[1] for _, v in changed)}" if changed else ""))
            restart, failed = ll.send(base, new, changed, on_orb["active"], orb, say=say)
            if restart:
                say("The look being worn was replaced: restarting the Orb so it uses the new version...")
                try:
                    ll.request(base + "/reboot", timeout=10)
                except Exception:
                    pass
                time.sleep(5)
                orb.wait_up("after restarting", 180)
        except SystemExit as e:                          # orb_usb / load_looks stop this way
            raise RuntimeError(str(e) or "the cable step stopped")
    finally:
        orb.close()
    # 4. check: every look of the set there, nothing the Hub dropped left
    th = orb_json(ip, "/themes.json", 20)
    on = {t["slug"] for t in th.get("themes", [])}
    missing = [x for x in looks if x not in on]
    stale = sorted(x for x in on if x in known and x not in looks)
    theirs = sorted(x for x in on if x not in known)
    say(f"On the Orb now: {len(on)} looks, wearing {lib.get(th.get('active'), {'name': th.get('active')})['name']}")
    if len(on) >= MAX_LOOKS and theirs:
        say("Note: the Orb lists at most 32 looks; with looks added from its phone page some may be hidden.")
    if missing:
        say("MISSING: " + ", ".join(lib[x]["name"] for x in missing))
    if stale:
        say("STILL THERE: " + ", ".join(lib.get(x, {"name": x})["name"] for x in stale))
    if failed:
        say("Did not load: " + ", ".join(failed))
    if theirs:
        say("Also on it, added from its phone page (kept): " + ", ".join(theirs))
    ok = not failed and not missing and not stale
    s = load_state()
    s["cable"] = {"looks": looks, "at": now(), "ip": ip, "mac": mac, "verified": ok}
    if mac and mac == s["test_orb"]["mac"].upper():
        s["test_orb"]["ip"] = ip
        s["test_orb"]["address"] = ip
    save_state(s)
    if not ok:
        raise RuntimeError("The Orb does not match the set yet (see above). Load again to retry.")
    say("The Orb matches the set exactly." + ("" if s.get("wifi_proven") else
        " Before the first Send to everyone, try it once on the test Orb over Wi-Fi."))

def gift_release_info():
    rd = os.path.join(GIFT_RELEASE, "README.md")
    ver = "?"
    if os.path.exists(rd):
        m = re.search(r"`(2\.[^`]+)`", open(rd).read())
        if m: ver = m.group(1)
    wifi = open(GIFT_WIFI_NAME).read().strip() if os.path.exists(GIFT_WIFI_NAME) else ""
    return {"release": os.path.basename(GIFT_RELEASE), "version": ver,
            "ready": os.path.exists(os.path.join(GIFT_RELEASE, "SHA256SUMS")), "wifi": wifi}

# ---- who has which Orb ----------------------------------------------------------------------------------
def made_orbs():
    """Every Orb Make Gift Orb has made, from releases/*/log/<MAC>.txt, one entry per MAC:
    first and latest load, the latest release and whether it passed."""
    out = {}
    rels = os.path.join(WORK, "releases")
    for rel in sorted(os.listdir(rels)):
        ld = os.path.join(rels, rel, "log")
        if not os.path.isdir(ld):
            continue
        for fn in sorted(os.listdir(ld)):
            if not fn.endswith(".txt"):
                continue
            first = open(os.path.join(ld, fn)).readline().strip()
            m = re.match(r"Gift Orb ([0-9a-fA-F:]{17}), loaded (\d{4}-\d\d-\d\d \d\d:\d\d).*?(PASSED|FAILED)?$", first)
            if not m:
                continue
            mac, when, result = m.group(1).lower(), m.group(2), m.group(3) or "?"
            e = out.setdefault(mac, {"mac": mac, "first": when, "last": when, "release": rel, "result": result})
            e["first"] = min(e["first"], when)
            if when >= e["last"]:
                e.update(last=when, release=rel, result=result)
    return out

def registry(s):
    """Who has which Orb. Each Orb gets a number the first time the Hub sees it (in the order
    they were made); numbers never change or get reused. Names are Kevin's, kept in hub.json
    under "owners" by MAC (the Orb's own built-in ID, which later features can use to find it).
    Adds numbers for new Orbs to s; returns True if it did, so the caller saves."""
    owners = s.setdefault("owners", {})
    made = made_orbs()
    changed = False
    nxt = max([o.get("no", 0) for o in owners.values()] + [0]) + 1
    for mac in sorted(made, key=lambda m: made[m]["first"]):
        if mac not in owners:
            owners[mac] = {"no": nxt, "name": "Kevin (test Orb)" if mac == TEST_MAC.lower() else ""}
            nxt += 1
            changed = True
    return changed

def plugged_orbs():
    """Orbs on a USB cable right now, WITHOUT opening the port (cheap, and never disturbs it).
    The Orb uses the chip's own USB (ARDUINO_USB_MODE=1), which tells the Mac its MAC as the
    USB serial number, so macOS lists it and we only read that list."""
    from serial.tools import list_ports
    out = []
    for p in list_ports.comports():
        if "usbmodem" not in p.device:
            continue
        sn = (p.serial_number or "").strip().lower()
        out.append({"port": p.device, "mac": sn if re.fullmatch(r"([0-9a-f]{2}:){5}[0-9a-f]{2}", sn) else None})
    return out

def registry_rows(s):
    made = made_orbs()
    rows = []
    for mac, o in s.get("owners", {}).items():
        m = made.get(mac, {})
        rows.append({"no": o["no"], "name": o.get("name", ""), "mac": mac, "test": mac == TEST_MAC.lower(),
                     "contact": o.get("contact", ""), "place": o.get("place", ""),
                     "given": o.get("given", ""), "notes": o.get("notes", ""),
                     "broken": bool(o.get("broken")),
                     # Removed from the list by Kevin; it shows again if he makes it a gift Orb after that
                     "removed": bool(o.get("removed")) and m.get("last", "") <= o.get("removed", ""),
                     "first": m.get("first", ""), "last": m.get("last", ""), "release": m.get("release", ""),
                     "result": m.get("result", "")})
    return sorted(rows, key=lambda r: r["no"])

def job_make_gift(ssid, password, recipient=""):
    """Make Gift Orb, from the Hub: the same tools/make_gift_orb.py the command file runs, with
    the same release and the same looks ("on every Orb"). Erases the Orb on the cable. The
    password goes to the loader in its environment, as the command file does; never saved.
    recipient (optional) goes into the who-has-which-Orb list under this Orb's MAC."""
    def fn(say):
        if not os.path.exists(os.path.join(GIFT_RELEASE, "SHA256SUMS")):
            raise RuntimeError(f"The gift release is missing ({GIFT_RELEASE}).")
        port = free_cable_port()
        looks = ON_EVERY if os.path.isdir(ON_EVERY) else os.path.join(MAIN, "theme-backups")
        with open(GIFT_WIFI_NAME, "w") as f:
            f.write(ssid)
        info = gift_release_info()
        say(f"Making a gift Orb: {info['version']} from {info['release']}, looks from \"{os.path.basename(looks)}\" "
            f"({len([x for x in os.listdir(looks) if x.endswith('.orb')])}), loading over {ssid}.")
        env = dict(os.environ, ORB_WIFI_PASSWORD=password)
        p = subprocess.Popen([PY_GIFT, "-u", os.path.join(WORK, "tools", "make_gift_orb.py"), "--wifi", ssid,
                              "--release", GIFT_RELEASE, "--looks", looks, "--port", port],
                             cwd=WORK, env=env, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        ready, mac = False, None
        for line in p.stdout:
            line = line.rstrip()
            if line:
                say(line)
                if line.startswith("READY TO BOX"): ready = True
                m = re.search(r"\bMAC ([0-9a-fA-F:]{17})\b", line)
                if m: mac = m.group(1).lower()
        p.wait()
        if not ready:
            raise RuntimeError("NOT READY: see the FAIL lines above. Fix what they say, then make it again.")
        no = None
        if mac:
            with LOCK:
                s = load_state()
                registry(s)
                o = s["owners"].get(mac)
                if o:
                    if recipient:
                        o["name"] = recipient
                    no = o["no"]
                save_state(s)
        if no:
            who = f" for {o['name']}" if o.get("name") else " (no name yet: add one in Who has which Orb)"
            say(f"Done: this is Orb number {no}{who}. Write {no} on a small sticker under it, then box it. "
                "Plug in the next one and press the button again.")
        else:
            say("Done: this Orb is ready to box. (Couldn't read its ID, so it isn't numbered yet: it will be "
                "the next time the Hub opens.) Plug in the next one and press the button again.")
    return fn

def job_usb_wifi(ssid, password):
    def fn(say):
        import orb_usb
        import make_gift_orb
        port = free_cable_port()
        say("Opening the USB cable...")
        orb = orb_usb.Orb(port)
        try:
            orb.wait_up("the Orb", 120)
            try:
                ip = make_gift_orb.join_wifi(orb, ssid, password)
            except SystemExit as e:
                raise RuntimeError(str(e))
        finally:
            orb.close()
        s = load_state()
        s["test_orb"]["ip"] = ip
        s["test_orb"]["address"] = ip
        save_state(s)
        say(f"On {ssid} at {ip}. Your Mac may not reach it for a minute or so (the mesh is slow to learn new devices).")
        t0 = time.time()
        while time.time() - t0 < 240:
            try:
                orb_json(ip, "/ota/status", 5)
                say(f"Reachable after {time.time() - t0:.0f} s.")
                return
            except Exception:
                time.sleep(5)
        say("Not reachable from this Mac yet; give it another minute.")
    return fn

# ---- page data ------------------------------------------------------------------------------------------
def page_state():
    s = load_state()
    lib = library()
    fw, is_new = firmware_choice(s)
    new = work_build()
    published = (s.get("everyone") or {}).get("looks")
    base = published if published is not None else (s.get("gift_set") or s["ever"])
    changes = []
    for x in s["set"]:
        if x not in base:
            changes.append(f"add {lib[x]['name']}")
    for x in base:
        if x not in s["set"]:
            r = s["replaces"].get(x)
            nm = lib.get(x, {"name": x})["name"]
            changes.append(f"remove {nm}" + (f" (replaced by {lib[r]['name']})" if r in lib and r in s["set"] else ""))
    if is_new:
        changes.append(f"firmware {fw['version']}")
    test = s.get("test")
    if registry(s):          # a newly made Orb gets its number
        with LOCK:
            s2 = load_state(); registry(s2); save_state(s2)
    return {
        "looks": [{"slug": k, "name": v["name"], "kb": v["kb"], "v": v["check"][:10]} for k, v in sorted(lib.items(), key=lambda kv: kv[1]["name"].lower())],
        "set": s["set"], "replaces": s["replaces"], "max": MAX_LOOKS,
        "changes": changes,
        "test": test, "test_matches_set": bool(test and test.get("verified") and test["looks"] == s["set"]),
        "cable": s.get("cable"), "cable_matches_set": bool(s.get("cable") and s["cable"].get("verified") and s["cable"]["looks"] == s["set"]),
        "wifi_proven": s.get("wifi_proven"), "ready_to_send": ready_to_send(s),
        "everyone": s.get("everyone"),
        "test_orb": s["test_orb"],
        "firmware": {"site_seq": (site_manifest_local() or {}).get("seq"), "site_version": (site_manifest_local() or {}).get("version"),
                     "new": {k: new[k] for k in ("seq", "version")} if new else None,
                     "use_new": s.get("use_new_firmware", False)},
        "orbs": registry_rows(s),
        "gift": gift_release_info(),
        "job": {k: JOB[k] for k in ("running", "title", "lines", "result", "done_at")},
    }

# ---- crash reports (2026-12-17) ------------------------------------------------------------------
# An Orb keeps its last crash (src/crash_report.h): the task, the program address and the chain
# of calls that led there, as numbers. Only the exact build that crashed can turn those numbers
# into function names and source lines: its firmware.elf, kept for every release in
# "Orb Hub Data/firmware-maps" (save_gift_release.py, Make Update Release.command). Every build
# carries the start of its own firmware.elf's SHA-256 inside itself, and the crash names it,
# so the right file is found by that.
MAPS = os.path.join(DATA, "firmware-maps")
WORK_ELF = os.path.join(WORK, ".pio", "build", "esp32-s3-amoled-175", "firmware.elf")
MAP_SHAS = {}   # path -> (mtime, sha256)

def find_map(elf_prefix):
    """The firmware.elf whose SHA-256 starts with elf_prefix, or None."""
    p = (elf_prefix or "").lower()
    if len(p) < 6:
        return None
    cands = [os.path.join(MAPS, f) for f in sorted(os.listdir(MAPS))] if os.path.isdir(MAPS) else []
    cands.append(WORK_ELF)       # the latest build (a test build on the test Orb)
    for path in cands:
        if not (path.endswith(".elf") and os.path.isfile(path)):
            continue
        mt = os.path.getmtime(path)
        if MAP_SHAS.get(path, (None,))[0] != mt:
            h = hashlib.sha256()
            with open(path, "rb") as f:
                for chunk in iter(lambda: f.read(1 << 20), b""):
                    h.update(chunk)
            MAP_SHAS[path] = (mt, h.hexdigest())
        if MAP_SHAS[path][1].startswith(p):
            return path
    return None

def addr2line_tool():
    import glob
    for pat in ("~/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-addr2line",
                "~/.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-addr2line",
                "~/.platformio/packages/toolchain-xtensa*/bin/xtensa-esp32s3-elf-addr2line"):
        hits = sorted(glob.glob(os.path.expanduser(pat)))
        if hits:
            return hits[0]
    return None

def decode_crash(c):
    """A crash report (the Orb's /crash JSON) in words, with source lines where the build is known."""
    if not c.get("supported", True):
        return {"text": "This Orb's software cannot keep crash reports."}
    if not c.get("saved"):
        return {"text": f"No crash saved on this Orb (it runs {c.get('running_version', '?')})."}
    if c.get("damaged"):
        return {"text": f"A crash was saved, but it can't be read ({c['damaged']}): it may have been too big for its space."}
    lines = []
    what = c.get("cause_text") or (f"exception {c['cause']}" if "cause" in c else "")
    if "abort()" in (c.get("reason") or ""):   # abort() stops the chip with a deliberate bad write
        what = "the software stopped itself (abort), see the lines below for where"
    lines.append(f"Crashed in the {c.get('task', '?')!r} task" + (f": {what}" if what else "") + ".")
    if c.get("reason"):
        lines.append(f"Reason the chip gave: {c['reason']}")
    addrs = [c.get("pc")] + [a for a in c.get("backtrace", []) if a != c.get("pc")]
    addrs = [a for a in addrs if a and a != "0x00000000"]
    elf = find_map(c.get("elf"))
    tool = addr2line_tool()
    if not elf:
        lines.append(f"The program map for this build ({c.get('elf')}) is not in Orb Hub Data/firmware-maps, "
                     "so only the raw addresses can be shown: " + " ".join(addrs))
    elif not tool:
        lines.append("PlatformIO's addr2line tool was not found on this Mac. Raw addresses: " + " ".join(addrs))
    else:
        r = run([tool, "-pfiaC", "-e", elf, *addrs], check=False)
        lines.append(f"Where (program map {os.path.basename(elf)}), most recent call first:")
        for ln in (r.stdout or "").splitlines():
            ln = ln.replace(WORK + os.sep, "")
            lines.append("  " + ln)
    if c.get("backtrace_damaged"):
        lines.append("(The chain of calls was damaged, so the end of the list may be wrong.)")
    return {"text": "\n".join(lines), "crash": c, "map": os.path.basename(elf) if elf else None}

# ---- web server -------------------------------------------------------------------------------------------
class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code, body, ctype="application/json", cache=False):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        # Thumbnails are addressed by look version (?v=), so the browser may keep them; everything
        # else is live. (no-store on thumbnails made all 32 reload on every refresh: the page blinked.)
        self.send_header("Cache-Control", "max-age=31536000, immutable" if cache else "no-store")
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        if u.path == "/":
            return self.send(200, open(os.path.join(HERE, "hub.html"), "rb").read(), "text/html; charset=utf-8")
        if u.path == "/api/state":
            return self.send(200, page_state())
        if u.path == "/api/plugged":
            return self.send(200, plugged_orbs())
        if u.path.startswith("/thumb/"):
            e = library().get(u.path[7:])
            if e and e["thumb"]:
                return self.send(200, e["thumb"], "image/png", cache=True)
            return self.send(404, "no thumbnail", "text/plain")
        if u.path == "/owners-manual.pdf":
            # The printed sheet that goes in each gift Orb's box (docs/gift-insert)
            if os.path.isfile(MANUAL_PDF):
                return self.send(200, open(MANUAL_PDF, "rb").read(), "application/pdf")
            return self.send(404, "the owner's manual PDF is missing", "text/plain")
        self.send(404, "not found", "text/plain")

    def do_POST(self):
        # Only this Mac's own browser: refuse anything from another site
        origin = self.headers.get("Origin", "")
        if origin and origin not in (f"http://127.0.0.1:{PORT}", f"http://localhost:{PORT}"):
            return self.send(403, {"error": "not from the Hub page"})
        u = urllib.parse.urlparse(self.path)
        try:
            if u.path == "/api/add":
                b = self.body()
                slug, name, _ = read_orb(b)
                with LOCK:
                    s = load_state()
                    existed = os.path.exists(os.path.join(LIB, slug + ".orb"))
                    with open(os.path.join(LIB, slug + ".orb"), "wb") as f:
                        f.write(b)
                    added = False
                    if slug not in s["set"] and len(s["set"]) < MAX_LOOKS:
                        s["set"].append(slug); added = True
                    save_state(s)
                log(f"added {name} ({slug}){' (new version)' if existed else ''}")
                return self.send(200, {"slug": slug, "name": name, "updated": existed, "in_set": slug in s["set"], "added": added})
            j = json.loads(self.body() or b"{}")
            if u.path == "/api/set":
                lib = library()
                st = [x for x in j["set"] if x in lib]
                if len(st) != len(set(st)) or len(st) > MAX_LOOKS or not st:
                    return self.send(400, {"error": "a set needs 1 to 32 different looks"})
                names = [lib[x]["name"].strip().lower() for x in st]
                dup = sorted({lib[x]["name"] for x, n in zip(st, names) if names.count(n) > 1})
                if dup:   # Make Gift Orb (load_looks.read_folder) keeps only one look per name
                    return self.send(400, {"error": f"two looks are both called {dup[0]!r}; swap one for the other instead"})
                with LOCK:
                    s = load_state()
                    s["set"] = st
                    s["replaces"].update({k: v for k, v in (j.get("replaces") or {}).items() if v in lib})
                    save_state(s)
                return self.send(200, {"ok": True})
            if u.path == "/api/firmware":
                with LOCK:
                    s = load_state(); s["use_new_firmware"] = bool(j.get("use_new")); save_state(s)
                return self.send(200, {"ok": True})
            if u.path == "/api/owner":
                mac = (j.get("mac") or "").lower()
                with LOCK:
                    s = load_state()
                    if mac not in s.get("owners", {}):
                        return self.send(400, {"error": "no Orb with that ID in the list"})
                    o = s["owners"][mac]
                    for k, n in (("name", 80), ("contact", 120), ("place", 120), ("given", 20), ("notes", 2000)):
                        if k in j:      # Kevin's own notes, kept only on this Mac (hub.json)
                            o[k] = (j.get(k) or "").strip()[:n]
                    if "broken" in j:          # kept in the list, never renumbered or reused
                        o["broken"] = bool(j["broken"])
                    if "removed" in j:         # hidden, not deleted: the number stays taken
                        if j["removed"]:
                            o["removed"] = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
                        else:
                            o.pop("removed", None)
                    save_state(s)
                log(f"Orb {o['no']} ({mac}) is now {o['name']!r}{' (broken)' if o.get('broken') else ''}{' (removed from the list)' if o.get('removed') else ''}")
                return self.send(200, {"ok": True})
            if u.path == "/api/crash":
                # {"address": "..."} reads the crash from an Orb on this Wi-Fi (default: the test
                # Orb); {"report": "..."} decodes one pasted from an owner's theorb.local/crash.
                if j.get("report"):
                    c = json.loads(j["report"])
                else:
                    addr = (j.get("address") or "").strip()
                    if not addr:
                        addr, _ = find_test_orb(load_state(), lambda m: None)
                    c = orb_json(addr, "/crash", 15)
                out = decode_crash(c)
                if c.get("saved"):
                    log(f"crash report read: task {c.get('task')}, pc {c.get('pc')}, build {c.get('elf')}")
                return self.send(200, out)
            if u.path == "/api/crash-clear":
                addr = (j.get("address") or "").strip()
                if not addr:
                    addr, _ = find_test_orb(load_state(), lambda m: None)
                orb_get(addr, "/crash/clear", 10, data=b"")
                return self.send(200, {"ok": True})
            if u.path == "/api/test-orb":
                with LOCK:
                    s = load_state(); s["test_orb"]["address"] = j["address"].strip(); save_state(s)
                return self.send(200, {"ok": True})
            if u.path == "/api/wear":
                s = load_state()
                addr, _ = find_test_orb(s, lambda m: None)
                orb_get(addr, "/theme?slug=" + urllib.parse.quote(j["slug"]), 10)
                return self.send(200, {"ok": True})
            if u.path == "/api/quit":
                # The Orb Hub app runs the Hub in the background (no Terminal window), so this
                # is how it stops: the page's Quit button, or the app restarting it for new code.
                # Never in the middle of a job (Make a gift Orb, a send, a cable load).
                if JOB["running"]:
                    return self.send(409, {"error": f"Busy: {JOB['title']}. Wait for it to finish, then quit."})
                log("quit (from the page or the Orb Hub app)")
                self.send(200, {"ok": True})
                threading.Thread(target=SERVER.shutdown, daemon=True).start()
                return
            jobs = {"/api/try-test": ("Try on the test Orb", job_try_test),
                    "/api/send-everyone": ("Send to everyone", job_send_everyone),
                    "/api/put-back": ("Put the test Orb back", job_put_back),
                    "/api/cable-load": ("Load onto my Orb by cable", job_cable_load)}
            if u.path in jobs:
                t, fn = jobs[u.path]
                return self.send(200 if start_job(t, fn) else 409, {"ok": True})
            if u.path == "/api/make-gift":
                ssid = (j.get("ssid") or "").strip()
                if not ssid:
                    return self.send(400, {"error": "network name?"})
                if not j.get("password"):
                    return self.send(400, {"error": f"Type the password for {ssid} in the Password box first."})
                return self.send(200 if start_job("Make a gift Orb", job_make_gift(ssid, j.get("password") or "", (j.get("recipient") or "").strip()[:80])) else 409, {"ok": True})
            if u.path == "/api/usb-wifi":
                return self.send(200 if start_job("Put the test Orb on Wi-Fi", job_usb_wifi(j["ssid"], j["password"])) else 409, {"ok": True})
        except Exception as e:
            return self.send(400, {"error": str(e)})
        self.send(404, {"error": "not found"})

SERVER = None   # set in main(); /api/quit shuts it down

class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

def main():
    first_run()
    s = load_state()
    if "gift_set" not in s:
        s["gift_set"] = list(s["ever"]); save_state(s)
    if not os.path.isdir(ON_EVERY):
        mirror_on_every((s.get("everyone") or {}).get("looks") or s["gift_set"], print)
    global SERVER
    SERVER = srv = Server(("127.0.0.1", PORT), Handler)
    url = f"http://127.0.0.1:{PORT}/"
    print(f"Orb Hub is running: {url}\nQuit it with the Quit button on the page (or close this window, if it has one).", flush=True)
    if "--no-open" not in sys.argv:
        subprocess.Popen(["open", url])
    srv.serve_forever()
    print("Orb Hub stopped.", flush=True)

if __name__ == "__main__":
    main()
