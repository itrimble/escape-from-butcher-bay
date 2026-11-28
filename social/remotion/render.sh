#!/bin/sh
# Render every story in both X cuts, remux for instant playback, print specs.
set -eu
OUT="${1:-out}"
mkdir -p "$OUT"

IDS="S1Wide S1Square S2Wide S2Square S3Wide S3Square S4Wide S4Square S5Wide S5Square S6Wide S6Square"

for id in $IDS; do
  npx remotion render src/index.ts "$id" "$OUT/$id.mp4" \
    --codec=h264 --crf=18 --pixel-format=yuv420p
done

if command -v ffmpeg >/dev/null 2>&1; then
  for f in "$OUT"/*.mp4; do
    ffmpeg -y -loglevel error -i "$f" -c copy -movflags +faststart "$f.tmp.mp4"
    mv "$f.tmp.mp4" "$f"
  done
fi

for f in "$OUT"/*.mp4; do
  printf '%s  ' "$f"
  ffprobe -v error -select_streams v:0 \
    -show_entries stream=width,height,r_frame_rate,pix_fmt \
    -show_entries format=duration,size -of csv=p=0 "$f" | paste -sd ' ' -
done
