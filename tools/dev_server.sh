#!/bin/sh
# Serve the website locally:  tools/dev_server.sh [port]   then open
#   http://localhost:8000/?demo=1      (fake device, no broker needed)
#   http://localhost:8000/             (real: needs a device and internet)
# Same as:  python3 -m http.server -d docs 8000
cd "$(dirname "$0")/.." || exit 1
exec python3 -m http.server -d docs "${1:-8000}"
