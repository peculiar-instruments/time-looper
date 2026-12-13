#!/usr/bin/env bash
# The .deb (Standalone and VST3) and the VST3 tarball, with link-time optimisation, in its
# own folder: build-linux-release (tuning knobs on, the default) or
# build-linux-release-notuning (TIMELOOPER_TUNING=OFF scripts/release.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
export TIMELOOPER_TUNING="${TIMELOOPER_TUNING:-ON}"
export TIMELOOPER_LTO=ON
if [[ "$TIMELOOPER_TUNING" == OFF ]]; then export BUILD=build-linux-release-notuning; else export BUILD=build-linux-release; fi
scripts/run-in-container.sh ./packaging/linux/build-deb.sh
