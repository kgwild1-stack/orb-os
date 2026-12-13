#!/bin/bash
# Backs up the Orb code to GitHub: pushes the ota-v1 branch (gift5 code, the Hub, releases) and,
# if it has commits GitHub doesn't, the main branch from "Orb Software - site". Publishes
# nothing new: the update site only changes when the Hub sends. Writes backup-status.txt.
# Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
{
  echo "== $(date)"
  git push origin ota-v1 2>&1 && echo "ota-v1: pushed ($(git rev-parse --short ota-v1))" || echo "ota-v1: PUSH FAILED"
  cd "../Orb Software - site" || exit 1
  git fetch -q origin main
  if [ -n "$(git log --oneline origin/main..main)" ]; then
    git push origin main 2>&1 && echo "main: pushed ($(git rev-parse --short main))" || echo "main: PUSH FAILED"
  else
    echo "main: already on GitHub"
  fi
} 2>&1 | tee "$(dirname "$0")/backup-status.txt"
echo; echo "Done. You can close this window."
