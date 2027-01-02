#!/bin/bash
# Makes the clips for the playback test (plan 13 §4.1): make_playback_clips.sh <folder> [seconds]
#
# Needs the ffmpeg tool with libx264, for example Homebrew's. It is only used to make test clips;
# the app never runs it. The top strip of each picture is 16 blocks: white, black, then the frame's
# number in 14 bits, lowest first. Every full second starts with a white flash of 0.1 s in the
# middle of the picture and a click.
set -euo pipefail
out=${1:?usage: make_playback_clips.sh <folder> [seconds]}
seconds=${2:-30}
mkdir -p "$out"

marks="drawbox=x=0:y=0:w=iw:h=ih/12:color=black:t=fill"
marks+=",drawbox=x=0:y=0:w=iw/16:h=ih/12:color=white:t=fill"
for bit in {0..13}; do
  marks+=",drawbox=x=iw*$((bit + 2))/16:y=0:w=iw/16:h=ih/12:color=white:t=fill"
  marks+=":enable='gt(bitand(n,$((1 << bit))),0)'"
done
marks+=",drawbox=x=iw/4:y=ih/4:w=iw/2:h=ih/2:color=white:t=fill:enable='lt(mod(t+0.0001,1),0.1)'"

# The hardware encoder can drop pictures when the Mac is busy, and then the numbers are wrong.
check() {
  local name=$1 expected=$2 found
  found=$(ffprobe -v error -select_streams v -count_packets -show_entries stream=nb_read_packets \
    -of csv=p=0 "$out/$name.mp4")
  [ "$found" = "$expected" ] && return
  echo "$name has $found pictures instead of $expected: make it again" >&2
  return 1
}

# make <name> <size> <rate> <filters> <encoder options...>
make() {
  local name=$1 size=$2 rate=$3 filters=$4
  shift 4
  ffmpeg -v error -y -f lavfi -i "testsrc2=s=$size:r=$rate,noise=alls=10:allf=t" \
    -f lavfi -i "aevalsrc='0.8*sin(2*PI*1000*t)*lt(mod(t,1),0.02)':s=48000" \
    -vf "$filters" -t "$seconds" -c:a aac -b:a 192k "$@" "$out/$name.part.mp4"
  mv "$out/$name.part.mp4" "$out/$name.mp4"
}

hevc=(-c:v hevc_videotoolbox -tag:v hvc1 -b:v 50M)
every_second=(-force_key_frames 'expr:gte(t,n_forced)')
bt709="setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709"
hlg="setparams=range=tv:colorspace=bt2020nc:color_primaries=bt2020:color_trc=arib-std-b67"
# One second at 30 and one at 24 frames per second, by turns.
turns="settb=1/120,setpts='(2*floor(N/54)+if(lt(mod(N,54),30),mod(N,54)/30,1+(mod(N,54)-30)/24))/TB'"

(
  make phone 3840x2160 60 "$marks,format=nv12,$bt709" "${hevc[@]}" -g 60
  make hlg 3840x2160 30 "$marks,format=p010le,$hlg" "${hevc[@]}" -g 30 -profile:v main10
) &
first=$!
(
  make long_gop 3840x2160 30 "$marks,format=yuv420p,$bt709" -c:v libx264 -preset veryfast -b:v 50M \
    -g 150 -keyint_min 150 -sc_threshold 0
  make vfr 1920x1080 30 "$turns,$marks,format=yuv420p,$bt709" -c:v libx264 -preset veryfast -b:v 15M \
    "${every_second[@]}" -fps_mode vfr -enc_time_base 1/120
  # For playing backwards, where the distance of the key frames counts.
  for keys in 60 250; do
    make "keys_$keys" 1920x1080 60 "$marks,format=yuv420p,$bt709" -c:v libx264 -preset veryfast \
      -b:v 20M -g "$keys" -keyint_min "$keys" -sc_threshold 0
  done
  make upright 1080x1920 30 "$marks,transpose=cclock,format=yuv420p,$bt709" -c:v libx264 \
    -preset veryfast -b:v 15M "${every_second[@]}"
  ffmpeg -v error -y -display_rotation -90 -i "$out/upright.mp4" -c copy "$out/rotated.part.mp4"
  mv "$out/rotated.part.mp4" "$out/rotated.mp4"
  rm "$out/upright.mp4"
) &
second=$!
wait $first
wait $second

check phone $((60 * seconds))
check hlg $((30 * seconds))
check long_gop $((30 * seconds))
check vfr $((27 * seconds))
check keys_60 $((60 * seconds))
check keys_250 $((60 * seconds))
check rotated $((30 * seconds))
