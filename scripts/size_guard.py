# This fork (ota-v1): refuse to produce a firmware that leaves too little room in an update
# slot. Two slots are fixed for the life of every gift Orb (changing them needs a USB visit),
# so the firmware must always fit with room to spare. Runs after firmware.bin is made.
Import("env")  # noqa: F821  (PlatformIO SCons)
import csv, os, sys

LIMIT = 0.90          # of one app slot

def slot_size():
    table = os.path.join(env.subst("$PROJECT_DIR"), env.GetProjectOption("board_build.partitions"))
    with open(table) as f:
        for row in csv.reader(l for l in f if l.strip() and not l.lstrip().startswith("#")):
            row = [c.strip() for c in row]
            if len(row) >= 5 and row[1] == "app":
                return int(row[4], 0)
    sys.exit("size_guard: no app slot in " + table)

def check(source, target, env):
    fw = str(target[0])
    size, slot = os.path.getsize(fw), slot_size()
    pct = 100.0 * size / slot
    print(f"size_guard: firmware {size:,} bytes = {pct:.1f}% of a {slot:,}-byte slot (limit {LIMIT*100:.0f}%)")
    if size > slot * LIMIT:
        os.remove(fw)
        sys.exit(f"size_guard: TOO BIG for Wi-Fi updates. Move data to the card or trim features.")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check)  # noqa: F821
