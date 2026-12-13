#!/usr/bin/env bash
# Every suite, once, before a commit: Release with the tuning knobs, Release without, Debug.
# Each has its own build folder, so none rebuilds another. A first run takes a while (each
# folder builds everything once); after that only what changed compiles.
#
#   scripts/full-test.sh
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/run-in-container.sh bash -c '
    failed=""
    for run in "build-linux Release ON" "build-linux-notuning Release OFF" "build-linux-debug Debug ON"; do
        set -- $run
        echo "=== $2, tuning $3 ($1)"
        if scripts/container/cmake-build.sh "$1" "$2" "$3" Tests && "./$1/Tests"; then
            echo "=== $2, tuning $3: passed"
        else
            echo "=== $2, tuning $3: FAILED"
            failed="$failed $1"
        fi
    done
    [ -z "$failed" ] || { echo "failed:$failed"; exit 1; }
    echo "all three suites passed"
'
