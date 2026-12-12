#!/bin/bash
# Records 10 minutes of the Orb's serial log into orb-log.txt here, following the Orb across
# its restarts (update mode restarts it twice). Read-only; opens the port without resetting.
# Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
PY="../Orb Software/.venv-gift/bin/python"
echo "Recording the Orb's log for 10 minutes into orb-log.txt..."
"$PY" -u - <<'PYEOF' 2>&1 | tee orb-log.txt
import glob, time, serial
end = time.time() + 600
s = None
print("== start", time.strftime("%H:%M:%S"))
while time.time() < end:
    if s is None:
        ports = glob.glob("/dev/cu.usbmodem*")
        if not ports: time.sleep(0.3); continue
        try:
            s = serial.Serial(); s.port = ports[0]; s.baudrate = 115200; s.timeout = 0.5
            s.dtr = False; s.rts = False; s.open()
            print(time.strftime("%H:%M:%S"), "== port open", ports[0])
        except Exception as e:
            s = None; time.sleep(0.3); continue
    try:
        line = s.readline().decode("utf-8", "replace")
        if line: print(time.strftime("%H:%M:%S"), line.rstrip())
    except Exception:
        print(time.strftime("%H:%M:%S"), "== port gone (Orb restarting)")
        try: s.close()
        except Exception: pass
        s = None; time.sleep(0.3)
print("== end", time.strftime("%H:%M:%S"))
PYEOF
