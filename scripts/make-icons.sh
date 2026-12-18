#!/usr/bin/env bash
# Builds the macOS app icon from the 1024 px brand PNG. Idempotent.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:-"$ROOT/assets/brand/stageasy-icon-1024.png"}
OUT=${2:-"$ROOT/app/resources/StagEasy.icns"}

[[ -f $SRC ]] || { echo "missing $SRC" >&2; exit 1; }
WORK=$(mktemp -d "${TMPDIR:-/tmp}/stageasy-icon.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
ICONSET="$WORK/StagEasy.iconset"
mkdir -p "$ICONSET" "$(dirname "$OUT")"

for size in 16 32 128 256 512; do
  sips -z "$size" "$size" "$SRC" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null
  double=$((size * 2))
  sips -z "$double" "$double" "$SRC" --out "$ICONSET/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$OUT"
printf 'icon: %s\n' "$OUT"
