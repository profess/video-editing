#!/usr/bin/env bash
# Fixtures (plan 07-0 §4) and intermediates (§2) in /work/fixtures. Records encode time and size.
set -euo pipefail
OUT=/work/fixtures; mkdir -p "$OUT"; cd "$OUT"
FONT=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
# 16-cell frame-index barcode (cell k = bit k of the source frame number N), 96 px cells.
BARCODE="nullsrc=s=1536x96:r=30:d=40,format=gray,geq=lum='255*mod(floor(N/pow(2\,floor(X/96)))\,2)'"
TONE_CLICK="0.251*sin(2*PI*1000*t)+if(lt(mod(t\,2)\,0.01)\,0.7*sin(2*PI*5000*t)\,0)"
TONE_C="0.251*sin(2*PI*1500*t)"

make_source() {  # name, background colour, flash (1/0), audio expression
  local name=$1 color=$2 flash=$3 expr=$4
  local flashbox="null"
  [ "$flash" = 1 ] && flashbox="drawbox=x=0:y=96:w=iw:h=ih-96:color=white:t=fill:enable='eq(mod(n\,60)\,0)'"
  ffmpeg -v error -y \
    -f lavfi -i "color=c=$color:s=1920x1080:r=30:d=40" \
    -f lavfi -i "$BARCODE" \
    -f lavfi -i "aevalsrc=exprs=$expr|$expr:s=48000:d=40" \
    -filter_complex "[0:v][1:v]overlay=0:0,$flashbox,drawtext=fontfile=$FONT:text='%{n}':fontsize=160:fontcolor=white@0.6:x=(w-tw)/2:y=(h-th)/2,format=yuv420p[v]" \
    -map "[v]" -map 2:a -c:v libx264 -crf 10 -g 30 -bf 0 -c:a aac -b:a 320k "$name.mp4"
}

echo "sources..."
make_source barcode_a 0x802020 1 "$TONE_CLICK"
make_source barcode_b 0x208020 1 "$TONE_CLICK"
make_source barcode_c 0x202080 0 "$TONE_C"

encoders=$(ffmpeg -hide_banner -encoders 2>/dev/null)
AV1=""
echo "$encoders" | grep -q libsvtav1 && AV1="-c:v libsvtav1 -crf 20 -preset 8 -g 30"
[ -z "$AV1" ] && echo "$encoders" | grep -q libaom-av1 && AV1="-c:v libaom-av1 -crf 20 -b:v 0 -cpu-used 8 -row-mt 1 -g 30"

echo '{' > intermediates.json
first=1
for name in barcode_a barcode_b barcode_c; do
  ffmpeg -v error -y -i "$name.mp4" -vn -c:a pcm_s16le -ar 48000 -ac 2 "$name.wav"
  for codec in h264 vp9 av1; do
    case $codec in
      h264) args="-c:v libx264 -crf 12 -g 30 -bf 0 -pix_fmt yuv420p" ;;
      vp9)  args="-c:v libvpx-vp9 -crf 15 -b:v 0 -g 30 -row-mt 1 -deadline good -cpu-used 4 -pix_fmt yuv420p" ;;
      av1)  [ -z "$AV1" ] && continue; args="$AV1 -pix_fmt yuv420p" ;;
    esac
    start=$(date +%s.%N)
    ffmpeg -v error -y -i "$name.mp4" -an $args -movflags +faststart "$name.$codec.mp4"
    secs=$(python3 -c "print(round($(date +%s.%N) - $start, 2))")
    size=$(stat -c %s "$name.$codec.mp4")
    [ $first = 0 ] && echo ',' >> intermediates.json; first=0
    printf '"%s.%s": {"encode_s": %s, "bytes": %s}' "$name" "$codec" "$secs" "$size" >> intermediates.json
    echo "  $name.$codec: ${secs}s, $((size / 1048576)) MiB"
  done
done
echo '}' >> intermediates.json
ls -la "$OUT"
