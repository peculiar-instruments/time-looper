#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
HOST="${1:?usage: install-vst3.sh <ssh host> [user]}"
USER_ON_HOST="${2:-synth}"
VERSION=$(tr -d '[:space:]' < VERSION)
BUILD="${BUILD:-build-linux}"
TAR="$BUILD/time-looper-${VERSION}-vst3-linux.tar.gz"
SO="Time Looper.vst3/Contents/x86_64-linux/Time Looper.so"
test -f "$TAR"
scp "$TAR" "$HOST:/tmp/"
ssh -t "$HOST" "sudo -u $USER_ON_HOST sh -c 'mkdir -p ~/.vst3 && rm -rf ~/.vst3/\"Time Looper.vst3\" && tar -C ~/.vst3 -xzf /tmp/$(basename "$TAR") && sha256sum ~/.vst3/\"$SO\"'"
sha256sum "$BUILD/Pamplejuce_artefacts/Release/VST3/$SO"
