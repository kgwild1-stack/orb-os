#!/bin/bash
# Pushes main (the install page and updates/, the signed Wi-Fi update site) and ota-v1 (the
# update-work code, as a backup) to GitHub.
# GitHub then republishes https://kgwild1-stack.github.io/orb-os/ within a minute or two.
# Writes the result to push-status.txt. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")/../Orb Software" || exit 1
echo "PUSHING $(date)" > "../Orb Software - update work/push-status.txt"
if git push origin main ota-v1 2>&1 | tee -a "../Orb Software - update work/push-status.txt"; then
  echo "PUSH OK $(date) $(git rev-parse --short main)" | tee -a "../Orb Software - update work/push-status.txt"
else
  echo "PUSH FAILED $(date)" | tee -a "../Orb Software - update work/push-status.txt"
fi
