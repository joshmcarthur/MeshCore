#!/bin/sh
# Host tests for the track beacon: simulates hikes on a PC
set -e
cd "$(dirname "$0")/../.."
OUT=${TMPDIR:-/tmp}/test_track_beacon
${CXX:-g++} -std=c++17 -O1 -g -Wall -fsanitize=address,undefined -Isrc \
  test/test_track_beacon/test_track_beacon.cpp src/helpers/track/*.cpp -o "$OUT"
"$OUT"
