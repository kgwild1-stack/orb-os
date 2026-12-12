#!/bin/bash
# FOR TESTING: serves the updates/ folder from this Mac (in the background, so closing this
# window does not stop it) and points the Orb (theorb.local) at it.
# Stop it with "Stop Serving Updates.command". Part of this fork, not Zion's tooling.
cd "$(dirname "$0")/updates" || { echo "No updates folder yet (Make Update Release first)."; exit 1; }
PY="../../Orb Software/.venv-gift/bin/python"
pkill -f "http.server 8000" 2>/dev/null; sleep 1
IP=$(ipconfig getifaddr en0 || ipconfig getifaddr en1)
URL="http://$IP:8000/"
nohup "$PY" -u -m http.server 8000 >> ../serve-log.txt 2>&1 &
disown
sleep 2
if pgrep -f "http.server 8000" >/dev/null; then echo "Serving updates at $URL (running in the background)" | tee ../serve-status.txt
else echo "SERVER FAILED TO START" | tee ../serve-status.txt; fi
curl -s -m 10 -X POST --data-urlencode "url=$URL" http://theorb.local/ota/site | tee -a ../serve-status.txt; echo
