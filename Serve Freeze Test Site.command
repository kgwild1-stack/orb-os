#!/bin/bash
# FOR DEBUGGING gift4 (2026-12-12): serves updates-freeze-test (the exact signed update list
# with looks that froze the test Orb, from site commit e5e9123) from this Mac, in the
# background, and points the test Orb at it. Nothing goes to GitHub.
# Undo: "Use GitHub Update Site.command". Part of this fork, not Zion's tooling.
cd "$(dirname "$0")/updates-freeze-test" || exit 1
PY="../../Orb Software/.venv-gift/bin/python"
pkill -f "http.server 8000" 2>/dev/null; sleep 1
IP=$(ipconfig getifaddr en0 || ipconfig getifaddr en1)
URL="http://$IP:8000/"
nohup "$PY" -u -m http.server 8000 >> ../serve-log.txt 2>&1 &
disown
sleep 2
{ echo "== $(date)"
  pgrep -f "http.server 8000" >/dev/null && echo "Serving the freeze test site at $URL" || echo "SERVER FAILED TO START"
  for ORB in theorb.local 192.168.68.52; do
    if curl -s -m 10 -X POST --data-urlencode "url=$URL" "http://$ORB/ota/site"; then
      echo " (via $ORB)"
      # Press "check now" (curl does not follow the Orb's redirect, so this returns at once)
      curl -s -m 10 -o /dev/null -w "check pressed: %{http_code}\n" -X POST "http://$ORB/ota/check"
      break
    fi
  done; } 2>&1 | tee ../serve-status.txt
read -r -p "Press Return to close (the server keeps running)."
