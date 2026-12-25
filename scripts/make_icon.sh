#!/bin/bash
# Makes packaging/app.icns from packaging/icon.svg. Needs the rsvg-convert tool (librsvg).
set -euo pipefail
cd "$(dirname "$0")/../packaging"
folder=$(mktemp -d)/app.iconset
mkdir "$folder"
for size in 16 32 128 256 512; do
  rsvg-convert -w $size -h $size icon.svg -o "$folder/icon_${size}x$size.png"
  rsvg-convert -w $((2 * size)) -h $((2 * size)) icon.svg -o "$folder/icon_${size}x$size@2x.png"
done
iconutil -c icns "$folder" -o app.icns
