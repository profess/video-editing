#!/bin/bash
# Runs the playback test (plan 13 §4.1): measure_playback.sh <folder with clips> <results folder>
#
# Takes about a minute per clip. Leave the Mac alone meanwhile: the window must stay visible, and
# other programs change the numbers. Needs mains power and Low Power Mode off.
# For a project with many clips: editor --measure-cuts <n> [--while-indexing] [--export] <video>
set -euo pipefail
clips=${1:?usage: measure_playback.sh <folder with clips> <results folder>}
results=${2:?usage: measure_playback.sh <folder with clips> <results folder>}
editor="$(dirname "$0")/../build/app-release/editor.app/Contents/MacOS/editor"

if pmset -g | grep -q "lowpowermode *1"; then
  echo "Low Power Mode is on, which slows the Mac down. Turn it off first." >&2
  exit 1
fi
if ! pmset -g batt | grep -q "AC Power"; then
  echo "The Mac runs on battery. Plug it in first." >&2
  exit 1
fi
mkdir -p "$results"
for clip in "$clips"/*.mp4; do
  name=$(basename "$clip" .mp4)
  echo "== $name"
  caffeinate -d "$editor" --measure "$clip" > "$results/$name.json"
  cat "$results/$name.json"
done
