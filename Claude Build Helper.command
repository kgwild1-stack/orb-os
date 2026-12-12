#!/bin/bash
# Lets Claude run this folder's build tools while it works on the Orb software, without
# clicking around in Finder. It only knows four jobs, by name: build, release, publish (the double-click
# scripts beside it) and savegift4 (saves the gift-v4 release). Leave this window open while Claude works;
# close it to stop. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
echo "Claude's build helper is running. Leave this window open; close it to stop."
echo "STARTED $(date)" > helper-status.txt
while true; do
  if [ -f helper-request.txt ]; then
    REQ="$(tr -d '[:space:]' < helper-request.txt)"; rm -f helper-request.txt
    echo "RUNNING $REQ $(date)" >> helper-status.txt
    case "$REQ" in
      build)   ./"Build Update Test.command" ;;
      release) ./"Make Update Release.command" ;;
      publish) ./"Publish Updates To GitHub.command" ;;
      savegift4) "../Orb Software/.venv-gift/bin/python" tools/save_gift_release.py gift-v4 > savegift-status.txt 2>&1 ;;
      *)       echo "UNKNOWN $REQ" >> helper-status.txt ;;
    esac
    echo "DONE $REQ $(date)" >> helper-status.txt
  fi
  sleep 2
done
