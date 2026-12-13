#!/usr/bin/env bash
# Installs the VST3 from build-linux on the synth box (BUILD=build-linux-notuning for the
# other) and checks the installed copy matches the build.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=$(mktemp)
trap 'rm -f "$OUT"' EXIT
packaging/linux/install-vst3.sh synth synth | tee "$OUT"
mapfile -t SUMS < <(tr -d '\r' < "$OUT" | grep -oE '\b[0-9a-f]{64}\b')
if [[ ${#SUMS[@]} -ne 2 || "${SUMS[0]}" != "${SUMS[1]}" ]]; then
    echo "sha256 MISMATCH: the installed VST3 is not this build" >&2
    exit 1
fi
echo "sha256 match"
echo "Restart Bitwig: rs synth 'systemctl --user -M synth@ restart synth-host.service'"
