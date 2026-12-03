#!/bin/bash
# Double-click this to bring the Orb plugged into this Mac up to date with the looks in
# theme-backups: any look that changed is replaced, any new one is added, nothing else is
# touched (settings, Wi-Fi, alarm). It runs tools/load_looks.py with "usb", so nobody has to
# type in Terminal. Part of this fork, not Zion's tooling.
#
# Extra words after the name are passed on, so `bash "Refresh My Orb.command" --dry-run`
# shows what it would do without doing it.

cd "$(dirname "$0")" || exit 1
clear
echo "=============================================="
echo "  Refreshing your Orb's looks"
echo "=============================================="
echo
echo "The Orb must be plugged into this Mac by USB, and on the same Wi-Fi."
echo "This takes a minute or two. Please leave the Orb plugged in."
echo

if [ ! -x .venv-gift/bin/python ]; then
  echo "The loading tools are missing from this folder (.venv-gift)."
  echo "Ask Claude to set them up again."
  status=1
else
  .venv-gift/bin/python tools/load_looks.py usb theme-backups "$@"
  status=$?
fi

echo
if [ $status -eq 0 ] && [[ " $* " == *" --dry-run "* ]]; then
  echo "=============================================="
  echo "  Practice run only: nothing was changed."
  echo "=============================================="
elif [ $status -eq 0 ]; then
  echo "=============================================="
  echo "  DONE. Your Orb has the latest looks."
  echo "=============================================="
else
  echo "=============================================="
  echo "  Something went wrong. The message above says what."
  echo "  Nothing on the Orb was harmed; you can try again."
  echo "=============================================="
fi
echo
read -n 1 -s -r -p "Press any key to close this window."
echo
