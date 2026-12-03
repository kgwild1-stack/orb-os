"""Talking to an Orb over its USB cable, shared by tools/make_gift_orb.py and
tools/load_looks.py. Part of this fork, not Zion's tooling.

The Orb answers `?orb <command>` lines with `!orb {json}` (src/orb_link.h). Needs pyserial,
which lives in .venv-gift (see the top of tools/make_gift_orb.py).
"""
import base64
import glob
import json
import sys
import time

try:
    import serial
except ImportError:
    sys.exit("pyserial missing: run this with .venv-gift/bin/python (see the top of tools/make_gift_orb.py)")


def find_port(given=None):
    if given: return given
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if len(ports) != 1:
        sys.exit(f"Found {len(ports)} USB ports {ports}: plug in exactly one Orb, or pass --port.")
    return ports[0]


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

    def read_file(self, slug, name):
        """One file of a look on the memory card, as bytes; None if it is not there.
        The protocol's get-begin / get-data (orb_link.cpp), 1536 bytes a reply."""
        r = self.cmd(f"get-begin {slug} {name}")
        if not r or not r.get("ok"): return None
        out = b""
        for _ in range(10000):
            r = self.cmd("get-data")
            if not r or not r.get("ok"): return None
            if r.get("done"): return out
            out += base64.b64decode(r.get("b64", ""))
        return None
