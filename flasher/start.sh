#!/bin/bash
# Startet den BMS Collector Flasher-Server
set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"
nohup node serve.js > /tmp/bms-collector-flasher.log 2>&1 &
echo $! > /tmp/bms-collector-flasher.pid
echo "Flasher-Server gestartet (PID: $(cat /tmp/bms-collector-flasher.pid))"
echo "  HTTP:  http://<server-ip>:${HTTP_PORT:-8090}"
echo "  HTTPS: https://<server-ip>:${HTTPS_PORT:-8443} (Fallback 8444)"
