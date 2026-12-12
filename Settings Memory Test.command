#!/bin/bash
# Drives the Orb over USB (no knob) through Settings 10 times and every other screen, never
# pressing anything, and records its log: settings-memtest-log.txt / -status.txt.
# Restarts the Orb once when it opens the cable. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
echo "RUNNING $(date)" > settings-memtest-status.txt
"../Orb Software/.venv-gift/bin/python" -u tools/settings_memtest.py
echo; echo "Done. You can close this window."
