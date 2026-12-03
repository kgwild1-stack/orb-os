#!/usr/bin/env python3
"""Put a folder of .orb looks onto an Orb over Wi-Fi.

    python3 tools/load_looks.py <orb address> <folder of .orb files> [--remove SLUG ...] [--dry-run]
    .venv-gift/bin/python tools/load_looks.py usb <folder of .orb files> [--dry-run]

Does exactly what the Orb's own /install page does for one file, for a whole folder: unpacks
each bundle here on the Mac and sends its files one at a time to /sdput, with _installed last
so a look that stops halfway never shows up in the picker. Then /installed, once.

A look the Orb already has (same slug) is only skipped when it is the SAME VERSION. Changing
a look in Orb Studio (turning ticking on, say) keeps its slug, so a check by slug alone left
the old version on the Orb, silently, and on every gift Orb loaded since (2026-12-02). The
version is the look's theme.json, which lists a hash of every file in it; the Orb can read
it back over the USB cable but not over Wi-Fi. So:

  - "usb" in place of an address: the Orb plugged in by cable is asked for its Wi-Fi
    address, every look already on it is compared, and changed ones are replaced (the old
    copy deleted first; the worn look overwritten and the Orb restarted so it re-bakes).
  - an address: looks already on the Orb cannot be compared, and are left as they are,
    with a warning naming them.

The folder is checked first (read_folder): two files that are the same look by slug are
refused, as is a set larger than the gift firmware can show (MAX_LOOKS). Where two files
are the same look by NAME ("Steam Punk.orb" and "Steam Punk (1).orb"), the one without the
copy suffix wins. --remove deletes looks by slug afterwards (/themedel); the Orb refuses to
delete the look it is wearing.

The cable moves about 17 KB/s; Wi-Fi is many times that, which is why looks travel by Wi-Fi
even when the cable is there. Part of this fork, not Zion's tooling.
"""
import argparse
import json
import os
import re
import struct
import sys
import time
import urllib.parse
import urllib.request
import uuid


def read_bundle(path):
    b = open(path, "rb").read()
    if b[:8] != b"ORBTHM01":
        raise ValueError(f"{path}: not an Orb look")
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
    if "/" in slug or ".." in slug or not slug:
        raise ValueError(f"{path}: odd slug {slug!r}")
    files.sort(key=lambda f: f[0] == "_installed")      # _installed LAST, always
    if not files or files[-1][0] != "_installed":
        files.append(("_installed", b""))
    name = slug
    for fn, data in files:
        if fn == "theme.json":
            try: name = json.loads(data.decode("utf-8")).get("name") or slug
            except Exception: pass
    return slug, name, files


def request(url, data=None, headers=None, timeout=60):
    req = urllib.request.Request(url, data=data, headers=headers or {}, method="POST" if data is not None else "GET")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.status, r.read()


def put_file(base, slug, name, data):
    boundary = uuid.uuid4().hex
    body = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"f\"; filename=\"{name}\"\r\n"
            f"Content-Type: application/octet-stream\r\n\r\n").encode() + data + f"\r\n--{boundary}--\r\n".encode()
    path = urllib.parse.quote(f"/themes/{slug}/{name}")
    for attempt in range(3):
        try:
            st, out = request(f"{base}/sdput?path={path}", body,
                              {"Content-Type": f"multipart/form-data; boundary={boundary}"}, timeout=120)
            if st == 200: return
            raise RuntimeError(f"{name}: {st} {out[:80]!r}")
        except Exception as e:
            if attempt == 2: raise
            print(f"    retrying {name} ({e})"); time.sleep(2)


# The most looks gift-v1 shows (MAX_THEMES in src/theme_select.h). One more and the last one
# by slug order is silently missing from the picker, so the folder is refused instead.
MAX_LOOKS = 32


def theme_json(files):
    """The look's version: its theme.json bytes, which carry a hash of every file."""
    for f, data in files:
        if f == "theme.json": return data
    return b""


def read_folder(folder, say=print):
    """{slug: (file, name, files)} for the looks in a folder, in file-name order.

    Two files with the same look NAME: the one without a " (1)" style copy suffix wins,
    whatever the sort order says ("Steam Punk (1).orb" sorts first and is the copy). Two files
    with the same SLUG and the same contents are one file downloaded twice: the copy is left
    out. Same slug, different contents, is one look in two versions (an old download beside an
    edited one, which a Mac saves as "Name (1).orb"): refused, because nothing here can know
    which one is wanted, and the copy rule above would pick the OLD one."""
    copy = re.compile(r" \(\d+\)\.orb$")
    picked, names = {}, {}
    for fn in sorted(os.listdir(folder), key=lambda f: (bool(copy.search(f)), f)):
        if not fn.endswith(".orb"): continue
        slug, name, files = read_bundle(os.path.join(folder, fn))
        if slug in picked and theme_json(picked[slug][2]) == theme_json(files):
            say(f"  {fn}: the same file as {picked[slug][0]}, left out")
            continue
        if slug in picked:
            sys.exit(f'"{picked[slug][0]}" and "{fn}" are the same look in two versions. '
                     f"Keep only the newer one in {folder}, then run this again.")
        key = name.strip().lower()
        if key in names:
            say(f"  {fn}: same look as {names[key]}, left out")
            continue
        names[key] = fn
        picked[slug] = (fn, name, files)
    picked = dict(sorted(picked.items(), key=lambda kv: kv[1][0]))
    if len(picked) > MAX_LOOKS:
        sys.exit(f"{len(picked)} looks in {folder}, but the gift software shows at most {MAX_LOOKS}. "
                 f"Take some out, then run this again.")
    return picked


def compare(on_orb, looks, orb=None):
    """Sort the folder's looks against the Orb: (new, changed, same, unchecked), each a list
    of (slug, (file, name, files)). Without a USB connection nothing already on the Orb can
    be compared, so those are 'unchecked'. A theme.json that cannot be read counts as changed:
    sending a look again is always safe, keeping a wrong one is not."""
    have = {t["slug"] for t in on_orb["themes"]}
    new, changed, same, unchecked = [], [], [], []
    for slug, v in looks.items():
        if slug not in have: new.append((slug, v))
        elif orb is None: unchecked.append((slug, v))
        elif orb.read_file(slug, "theme.json") == theme_json(v[2]): same.append((slug, v))
        else: changed.append((slug, v))
    return new, changed, same, unchecked


def send(base, new, changed, active, orb=None, say=print):
    """Send new looks, and replace changed ones. A changed look is deleted first so no file
    of the old version is left behind, except the one being worn, which the Orb will not
    delete: that one is overwritten, and True is returned so the caller restarts the Orb,
    whose boot re-bakes any look whose files changed (assetsHash, theme_style.cpp).
    Returns (restart needed, looks that failed)."""
    restart = False
    for slug, (fn, name, files) in changed:
        if slug == active:
            restart = True
            continue
        if orb is not None:
            r = orb.cmd(f"delete {slug}", wait=20) or {}
            ok = r.get("ok")
        else:
            try: ok = request(base + "/themedel?slug=" + urllib.parse.quote(slug), b"", timeout=30)[0] == 200
            except Exception: ok = False
        if not ok: say(f"  could not remove the old {name}; sending the new one over it")
    todo = new + changed
    total = sum(len(d) for _, (_, _, files) in todo for _, d in files)
    t0, sent, failed = time.time(), 0, []
    for slug, (fn, name, files) in todo:
        try:
            for f, data in files:
                put_file(base, slug, f, data); sent += len(data)
            say(f"    {name}: {sent / 1e6:.1f} of {total / 1e6:.1f} MB, {sent / 1e3 / max(time.time() - t0, 0.1):.0f} KB/s")
        except Exception as e:
            failed.append(name)
            say(f"    {name} FAILED: {e}. It stays hidden (no _installed); run again to retry.")
    if todo:
        try: request(base + "/installed", b"", timeout=20)
        except Exception: pass
    return restart, failed



def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orb", help='the Orb\'s Wi-Fi address, or "usb" for the one plugged in by cable')
    ap.add_argument("folder")
    ap.add_argument("--port", help="with usb: the serial port, if more than one is plugged in")
    ap.add_argument("--remove", nargs="*", default=[])
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    orb = None
    if a.orb.lower() == "usb":
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from orb_usb import Orb, find_port
        orb = Orb(find_port(a.port))
        orb.wait_up("on the cable", timeout=20)
        w = orb.cmd("wifi") or {}
        if not (w.get("up") and w.get("ip") and w["ip"] != "0.0.0.0"):
            sys.exit("The Orb is on the cable but not on Wi-Fi, and the looks travel by Wi-Fi. "
                     "Set up its Wi-Fi first (or use tools/make_gift_orb.py for a gift Orb).")
        base = "http://" + w["ip"]
        print(f"Orb on the cable, on Wi-Fi at {w['ip']}")
    else:
        base = a.orb if a.orb.startswith("http") else "http://" + a.orb

    _, raw = request(base + "/themes.json", timeout=20)
    on_orb = json.loads(raw)
    print(f"The Orb has {len(on_orb['themes'])} look(s), wearing {on_orb['active']!r}")

    looks = read_folder(a.folder)
    if orb is not None: print("Comparing each look on the Orb with the folder (over the cable)...")
    new, changed, same, unchecked = compare(on_orb, looks, orb)
    for _, (fn, name, _) in same: print(f"  same: {name}")
    for _, (fn, name, _) in changed: print(f"  CHANGED, will replace: {name}")
    for _, (fn, name, _) in new: print(f"  new: {name}")
    if unchecked:
        print(f"  {len(unchecked)} look(s) already on the Orb were NOT checked for newer versions, "
              f"because that needs the cable. To replace changed looks, plug the Orb in and use "
              f'"usb" in place of the address.')
    print(f"Sending {len(new)} new and {len(changed)} changed look(s)")

    failed, restart = [], False
    if not a.dry_run:
        restart, failed = send(base, new, changed, on_orb["active"], orb)
    for slug in a.remove:
        if a.dry_run: print(f"  would remove {slug}"); continue
        try:
            request(base + "/themedel?slug=" + urllib.parse.quote(slug), b"", timeout=30)
            print(f"  removed {slug}")
        except Exception as e:
            print(f"  could not remove {slug}: {e}")

    if restart:
        print("The look being worn was replaced: restarting the Orb so it uses the new version...")
        try: request(base + "/reboot", timeout=10)
        except Exception: pass
        time.sleep(5)
        if orb is not None: orb.wait_up("after restarting")
        else: time.sleep(25)
    if not a.dry_run:
        _, raw = request(base + "/themes.json", timeout=20)
        after = json.loads(raw)
        print(f"Now on the Orb: {len(after['themes'])} look(s)")
        for t in after["themes"]: print(f"  {t['name']}  ({t['slug']})")
    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
