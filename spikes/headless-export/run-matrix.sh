#!/usr/bin/env bash
# Runs the §2 combinations and the §5 checks; one JSON line per run in /work/out/matrix.jsonl.
set -uo pipefail
OUT=/work/out; : > $OUT/matrix.jsonl
run() {  # codec encode audio [suffix]
  local name="$1-$2-$3${4:-}"
  local stats; stats=$(node driver.mjs --codec "$1" --encode "$2" --audio "$3" --name "$name" 2>&1 | grep '^{"name"')
  local verdict; verdict=$(python3 check.py "$OUT/$name.mp4" | python3 -c "
import sys,json; t=sys.stdin.read(); r=json.loads(t[:t.rfind('}')+1])
print(json.dumps({k: v['pass'] for k,v in r.items()} | {'C1_mismatches': r['C1']['main_mismatches']+r['C1']['overlay_mismatches'], 'C2_max_ms': r['C2']['max_offset_ms'], 'C5_video': r['C5']['video']}))")
  echo "{\"run\": $stats, \"checks\": $verdict}" | tee -a $OUT/matrix.jsonl
}
for codec in h264 vp9 av1; do run $codec e1t a1; done
run h264 e2 a1
run h264 e1t a2
run h264 e1t a1 -repeat
python3 check.py --compare $OUT/h264-e1t-a1.mp4 $OUT/h264-e1t-a1-repeat.mp4 | tail -8 | tee $OUT/c6.txt
