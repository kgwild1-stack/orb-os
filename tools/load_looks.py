#!/usr/bin/env python3
"""Put a folder of .orb looks onto an Orb over Wi-Fi.

    python3 tools/load_looks.py <orb address> <folder of .orb files> [--remove SLUG ...] [--dry-run]

Does exactly what the Orb's own /install page does for one file, for a whole folder: unpacks
each bundle here on the Mac and sends its files one at a time to /sdput, with _installed last
so a look that stops halfway never shows up in the picker. Then /installed, once.

Skips a look the Orb already has (same slug), and a bundle whose look NAME matches one already
sent from this folder (e.g. "Steam Punk.orb" and "Steam Punk (1).orb"): the first one, sorted
by file name, wins. --remove deletes looks by slug afterwards (/themedel); the Orb refuses to
delete the look it is wearing.

The cable moves about 17 KB/s; Wi-Fi is many times that, which is why this exists.
Part of this fork, not Zion's tooling.
"""
import argparse
import json
import os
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orb"); ap.add_argument("folder")
    ap.add_argument("--remove", nargs="*", default=[])
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    base = a.orb if a.orb.startswith("http") else "http://" + a.orb

    _, raw = request(base + "/themes.json", timeout=20)
    on_orb = json.loads(raw)
    have = {t["slug"] for t in on_orb["themes"]}
    print(f"The Orb has {len(have)} look(s), wearing {on_orb['active']!r}")

    bundles, seen_names = [], {}
    for fn in sorted(os.listdir(a.folder)):
        if not fn.endswith(".orb"): continue
        slug, name, files = read_bundle(os.path.join(a.folder, fn))
        key = name.strip().lower()
        if key in seen_names:
            print(f"  skip {fn}: same look as {seen_names[key]}"); continue
        seen_names[key] = fn
        if slug in have:
            print(f"  skip {fn}: already on the Orb ({slug})"); continue
        bundles.append((fn, slug, name, files))

    total = sum(len(d) for b in bundles for _, d in b[3])
    print(f"Sending {len(bundles)} look(s), {total / 1e6:.1f} MB")
    t0, sent, ok = time.time(), 0, 0
    for fn, slug, name, files in bundles:
        print(f"  {name} ({slug}), {len(files)} files")
        if a.dry_run: continue
        try:
            for f, data in files:
                put_file(base, slug, f, data); sent += len(data)
            ok += 1
            el = time.time() - t0
            print(f"    done; {sent / 1e6:.1f} of {total / 1e6:.1f} MB, {sent / 1e3 / max(el, 0.1):.0f} KB/s")
        except Exception as e:
            print(f"    FAILED: {e}. Its folder stays hidden (no _installed); run again to retry.")
    if bundles and not a.dry_run:
        try: request(base + "/installed", b"", timeout=20)
        except Exception: pass

    for slug in a.remove:
        if a.dry_run: print(f"  would remove {slug}"); continue
        try:
            request(base + "/themedel?slug=" + urllib.parse.quote(slug), b"", timeout=30)
            print(f"  removed {slug}")
        except Exception as e:
            print(f"  could not remove {slug}: {e}")

    if not a.dry_run:
        _, raw = request(base + "/themes.json", timeout=20)
        after = json.loads(raw)
        print(f"Now on the Orb: {len(after['themes'])} look(s)")
        for t in after["themes"]: print(f"  {t['name']}  ({t['slug']})")
    return 0 if ok == len(bundles) or a.dry_run else 1


if __name__ == "__main__":
    sys.exit(main())
