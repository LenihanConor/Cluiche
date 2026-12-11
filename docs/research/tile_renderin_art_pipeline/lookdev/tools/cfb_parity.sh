#!/usr/bin/env bash
# AC 14 capture. Run the CoW test first (it writes Cluiche/out/cfb-parity/continental_small_seed1.js):
#   dia run googletest --layer cow --filter="CellFieldBakeParityCapture*"
# then this script writes Cluiche/out/cfb-parity/{primary,margin,secondary}.png (headless Edge, C++ | prototype | diff).
set -e
EDGE="/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$(cd "$HERE/../../../../../Cluiche/out/cfb-parity" && pwd)"
M="$(cygpath -m "$HERE")"; O="$(cygpath -m "$OUT")"
for row in primary margin secondary; do
  timeout 120 "$EDGE" --headless=new --allow-file-access-from-files --window-size=4260,1130 --virtual-time-budget=20000 \
    --user-data-dir="$TEMP/cfbparity-edge-$$" --screenshot="$O/$row.png" "file:///$M/cfb_parity.html#row=$row" >/dev/null 2>&1 || true
  rm -rf "$TEMP/cfbparity-edge-$$"
  echo "$OUT/$row.png"
done
