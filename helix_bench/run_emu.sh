#!/bin/sh
# Builds the bench and runs it on the emulator until it finishes.
set -e
cd "$(dirname "$0")"
cmake -B build -DBOARD=siemens-cx75 >/dev/null
cmake --build build -j8 2>&1 | grep -E "error|undefined" || true
python3 emurun.py siemens-cx75 "$PWD/build/app.bin" 600 2>&1 | sed -u 's/\x1b\[[0-9;]*m//g' \
	| grep --line-buffered -E ", (arm|dsp):|timeout|failed|heap|done|TIMEOUT" | sed -u '/bench done/q'
