#!/bin/bash
# Saves the gift-v5 release (the files every gift Orb is loaded from) from the last build.
# Refuses to overwrite a release that already exists. Writes savegift-status.txt.
# Part of this fork (tools/save_gift_release.py), not Zion's tooling.
cd "$(dirname "$0")" || exit 1
"../Orb Software/.venv-gift/bin/python" tools/save_gift_release.py gift-v5 2>&1 | tee savegift-status.txt
echo "EXIT ${PIPESTATUS[0]} $(date)" >> savegift-status.txt
