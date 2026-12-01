#!/usr/bin/env bash
# The test document rendered by FFmpeg: the checker must pass on this before it is trusted (§9 step 1).
set -euo pipefail
F=/work/fixtures; mkdir -p /work/out
FONT=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
ffmpeg -v error -y \
  -ss 5 -t 30 -i $F/barcode_a.mp4 -t 30 -i $F/barcode_b.mp4 -ss 10 -t 20 -i $F/barcode_c.mp4 \
  -filter_complex "
    [0:v]setpts=PTS-STARTPTS[a];[1:v]setpts=PTS-STARTPTS[b];[a][b]concat=n=2:v=1:a=0[base];
    [2:v]setpts=PTS-STARTPTS+15/TB,scale=768:432,format=yuva420p,colorchannelmixer=aa=0.8[c];
    [base][c]overlay=1152:324:enable='between(t,15,35)':eof_action=pass[v1];
    [v1]drawtext=fontfile=$FONT:text=SPIKE:fontsize=72:fontcolor=white:x=(w-tw)/2:y=h-120,format=yuv420p[v];
    [0:a]asetpts=PTS-STARTPTS[aa];[1:a]asetpts=PTS-STARTPTS[ab];[aa][ab]concat=n=2:v=0:a=1[amain];
    [2:a]asetpts=PTS-STARTPTS,volume=0.5,adelay=15000|15000[ac];
    [amain][ac]amix=inputs=2:normalize=0:duration=first[aout]" \
  -map "[v]" -map "[aout]" -c:v libx264 -crf 18 -profile:v high -pix_fmt yuv420p -r 30 \
  -c:a aac -b:a 192k -ar 48000 -ac 2 -movflags +faststart -t 60 /work/out/reference.mp4
echo "wrote /work/out/reference.mp4"
