#!/bin/bash
# Renders docs/wiring.svg to docs/wiring.png (2x for sharp text) with headless Chrome.
set -euo pipefail
DOCS="$(cd "$(dirname "$0")/.." && pwd)"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
"$CHROME" --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=2 \
  --window-size=1240,820 --screenshot="$DOCS/wiring.png" "file://$DOCS/wiring.svg" 2>/dev/null
echo "wrote $DOCS/wiring.png"
