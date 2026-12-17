#!/bin/bash
# Builds the firmware and turns it into a SIGNED Wi-Fi update in the updates/ folder:
#   updates/fw-<seq>.bin, the card files, manifest.json and manifest.sig.
# The version and seq come from src/config.h (FW_VERSION, FW_UPDATE_SEQ): raise the seq first.
# Signs with "Orb Update Key/orb-update-private.pem" (never leaves this Mac).
# Writes the result to release-status.txt. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
KEY="../Orb Update Key/orb-update-private.pem"
PUB="../Orb Update Key/orb-update-public.pem"
PY="../Orb Software/.venv-gift/bin/python"
PIO="$(command -v pio || true)"; [ -z "$PIO" ] && PIO="$HOME/.platformio/penv/bin/pio"
fail() { echo "RELEASE FAILED: $*" | tee release-status.txt; exit 1; }
echo "RELEASING $(date)" > release-status.txt
[ -f "$KEY" ] || fail "signing key missing"
"$PIO" run -e esp32-s3-amoled-175 > release-log.txt 2>&1 || fail "build failed (release-log.txt)"
SEQ=$(grep -m1 '#define FW_UPDATE_SEQ' src/config.h | awk '{print $3}')
VER=$(grep -m1 '#define FW_VERSION' src/config.h | cut -d\" -f2)
mkdir -p updates
cp .pio/build/esp32-s3-amoled-175/firmware.bin "updates/fw-$SEQ.bin" || fail "copy"
# The program map of this exact build, for decoding crash reports (Orb Hub, Crash reports).
mkdir -p "../Orb Hub Data/firmware-maps"
cp .pio/build/esp32-s3-amoled-175/firmware.elf "../Orb Hub Data/firmware-maps/$VER-seq$SEQ.elf" || fail "saving the program map"
rsync -a card-files/ updates/card/ || fail "card files"
"$PY" - "$SEQ" "$VER" "${ONLY:-}" > updates/manifest.json <<'PYEOF' || fail "manifest"
import hashlib, json, os, sys
seq, ver, only = int(sys.argv[1]), sys.argv[2], sys.argv[3]
def h(p):
    d = open(p, "rb").read(); return len(d), hashlib.sha256(d).hexdigest()
size, sha = h(f"updates/fw-{seq}.bin")
files = []
for root, _, names in os.walk("updates/card"):
    for n in sorted(names):
        p = os.path.join(root, n); s, x = h(p)
        files.append({"path": "/" + os.path.relpath(p, "updates/card"), "url": os.path.relpath(p, "updates"), "size": s, "sha256": x})
m = {"format": 1, "seq": seq, "version": ver, "firmware": {"url": f"fw-{seq}.bin", "size": size, "sha256": sha}, "files": files}
if only: m["only"] = [x.strip() for x in only.split(",") if x.strip()]
print(json.dumps(m, indent=1))
PYEOF
openssl dgst -sha256 -sign "$KEY" -out updates/manifest.sig updates/manifest.json || fail "signing"
openssl dgst -sha256 -verify "$PUB" -signature updates/manifest.sig updates/manifest.json >/dev/null || fail "signature check"
echo "RELEASE OK $(date): $VER seq $SEQ, $(stat -f%z "updates/fw-$SEQ.bin") bytes, signed" | tee release-status.txt
