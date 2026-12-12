#!/bin/bash
# FOR TESTING: serves the updates/ folder from this Mac and points the Orb (theorb.local) at it.
# Leave this window open while testing; close it to stop. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")/updates" || { echo "No updates folder yet (Make Update Release first)."; read -r -p "Press Return to close."; exit 1; }
IP=$(ipconfig getifaddr en0 || ipconfig getifaddr en1)
URL="http://$IP:8000/"
echo "Serving updates at $URL" | tee ../serve-status.txt
curl -s -m 10 -X POST --data-urlencode "url=$URL" http://theorb.local/ota/site | tee -a ../serve-status.txt; echo
"../../Orb Software/.venv-gift/bin/python" -m http.server 8000 2>&1 | tee -a ../serve-log.txt
