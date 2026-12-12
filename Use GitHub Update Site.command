#!/bin/bash
# Points the Orb at theorb.local back to its normal update site (GitHub), stops the test
# server on this Mac, and asks the Orb to check. Result in site-status.txt.
cd "$(dirname "$0")" || exit 1
pkill -f "http.server 8000" 2>/dev/null
{ echo "== $(date)"
  curl -s -m 10 -X POST --data-urlencode "url=" http://theorb.local/ota/site; echo
  curl -s -m 10 -o /dev/null -w "check: %{http_code}\n" -X POST http://theorb.local/ota/check
  sleep 12
  curl -s -m 10 http://theorb.local/ota/status; echo; } 2>&1 | tee site-status.txt
