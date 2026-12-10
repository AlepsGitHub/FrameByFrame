#!/usr/bin/env bash
# Makes the small test videos the feature tests use (needs ffmpeg) in /tmp/fbf-test.
set -euo pipefail
D=${1:-/tmp/fbf-test}
mkdir -p "$D"
q="-y -loglevel error"
# 2 s colour-bar clip
ffmpeg $q -f lavfi -i "testsrc2=size=640x360:rate=30:duration=2" -pix_fmt yuv420p "$D/bg.mp4"
# 14 s clip with sound
ffmpeg $q -f lavfi -i "testsrc2=size=1280x720:rate=30:duration=14" -f lavfi -i "sine=frequency=440:duration=14" -shortest -pix_fmt yuv420p -c:a aac "$D/sample.mp4"
# shaky camera over a still picture (known motion, for stabilization)
ffmpeg $q -f lavfi -i "testsrc2=size=1280x720:rate=1:duration=1" -frames:v 1 "$D/still.png"
ffmpeg $q -loop 1 -framerate 30 -i "$D/still.png" -t 4 -vf "crop=960:540:'160+14*sin(n*1.7)+9*sin(n*0.9)':'90+11*cos(n*1.3)+7*sin(n*2.3)'" -pix_fmt yuv420p "$D/shaky.mp4"
# a white square moving on a dark background (for motion tracking)
ffmpeg $q -f lavfi -i "color=c=0x202830:size=640x360:rate=30:duration=4" -f lavfi -i "color=c=white:size=40x40:rate=30:duration=4" \
  -filter_complex "[0][1]overlay=x='80+t*100':y='150+60*sin(t*2)'" -pix_fmt yuv420p "$D/track.mp4"
echo "test media ready in $D"
