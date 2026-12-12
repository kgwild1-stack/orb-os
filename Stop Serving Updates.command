#!/bin/bash
# Stops the test update server started by "Serve Updates From This Mac.command".
pkill -f "http.server 8000" && echo "Stopped." || echo "It was not running."
cd "$(dirname "$0")" && echo "STOPPED $(date)" > serve-status.txt
