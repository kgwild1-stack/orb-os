#!/bin/bash
# Puts the update-work TEST firmware (two update slots) on the Orb plugged in by USB.
# Writes the new chip layout + firmware; keeps Wi-Fi, settings, alarm and the looks on the card.
# The way back: Restore My Orb.command in the orb folder (your whole-chip backup from today).
# Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
clear
echo "=============================================="
echo "  Put the Wi-Fi update TEST build on my Orb"
echo "=============================================="
PY="../Orb Software/.venv-gift/bin/python"
B=".pio/build/esp32-s3-amoled-175"
BOOT0="releases/gift-v2/boot_app0.bin"
for f in "$PY" "$B/bootloader.bin" "$B/partitions.bin" "$B/firmware.bin" "$BOOT0"; do
  [ -e "$f" ] || { echo "Missing: $f  (ask Claude)"; read -r -p "Press Return to close."; exit 1; }
done
ls "../Orb Backups/"*.bin >/dev/null 2>&1 || { echo "No whole-chip backup found in Orb Backups. Make one first (Back Up My Orb)."; read -r -p "Press Return to close."; exit 1; }
PORTS=(/dev/cu.usbmodem*)
if [ ! -e "${PORTS[0]}" ] || [ ${#PORTS[@]} -ne 1 ]; then
  echo "Plug in exactly ONE Orb with a data cable. (Found: ${PORTS[*]})"; read -r -p "Press Return to close."; exit 1
fi
PORT="${PORTS[0]}"
echo "Firmware: $(grep -m1 '#define FW_VERSION' src/config.h | cut -d\" -f2), $(stat -f%z "$B/firmware.bin") bytes"
OK=yes   # this copy: no question (made for Claude to run while Kevin was out, 2026-12-12)
[ "$OK" = "yes" ] || { echo "Stopped. Nothing was changed."; read -r -p "Press Return to close."; exit 0; }
echo
echo "1 of 2  Clearing the old look cache area (it is rebuilt by itself)..."
"$PY" -m esptool --chip esp32s3 --port "$PORT" --baud 921600 --after no-reset erase-region 0xc90000 0x360000 || { echo "Failed. Nothing else was changed."; read -r -p "Press Return to close."; exit 1; }
echo
echo "2 of 2  Writing the new layout and firmware..."
if "$PY" -m esptool --chip esp32s3 --port "$PORT" --baud 921600 write-flash \
     0x0 "$B/bootloader.bin" 0x8000 "$B/partitions.bin" 0xe000 "$BOOT0" 0x10000 "$B/firmware.bin"; then
  echo "INSTALLED $(date)" > install-status.txt
  echo; echo "INSTALLED. The Orb restarts by itself; the first start redraws the look cache, so give it a minute."
else
  echo "INSTALL FAILED $(date)" > install-status.txt
  echo; echo "Something went wrong. Use Restore My Orb in the orb folder to go back."
fi
echo "(window can be closed)"
