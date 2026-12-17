#!/bin/sh
# make_streams.sh SOURCE: the streams of the bench in data/, 12 s of SOURCE at 44.1 kHz stereo.
# Needs ffmpeg, lame and libfdk-aac.
set -e
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p data
gcc -std=c11 -O2 fdk_encode.c -lfdk-aac -o "$work/fdk_encode"
ffmpeg -v error -y -i "$1" -t 12 -f s16le -ac 2 -ar 44100 "$work/source.pcm"
ffmpeg -v error -y -f s16le -ac 2 -ar 44100 -i "$work/source.pcm" "$work/source.wav"
lame --quiet -b 128 "$work/source.wav" data/mp3_128.mp3
lame --quiet -b 320 "$work/source.wav" data/mp3_320.mp3
"$work/fdk_encode" 2 128000 "$work/source.pcm" data/aac_lc.aac
"$work/fdk_encode" 5 48000 "$work/source.pcm" data/he_aac.aac
"$work/fdk_encode" 29 32000 "$work/source.pcm" data/he_aac_v2.aac
