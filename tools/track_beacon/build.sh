#!/usr/bin/env bash
# Tests and builds the firmware into out/. Used by CI, works locally too
set -euo pipefail
cd "$(dirname "$0")/../.."

sh test/test_track_beacon/run.sh

# MeshCore's own version is the default in the source, e.g. v1.19.0
version=$(sed -n 's/^#define FIRMWARE_VERSION "\(v[0-9.]*\)".*/\1/p' examples/companion_radio/MyMesh.h)
[ -n "$version" ] || { echo "Can't find MeshCore's version in MyMesh.h"; exit 1; }

FIRMWARE_VERSION="$version-track" bash build.sh build-firmware MeshTracker_X1_track_beacon_ble
ls out/*.uf2     # build.sh ignores a missing file
