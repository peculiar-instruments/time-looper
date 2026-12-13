#!/usr/bin/env bash
# The only way to run anything in the time-looper-build image (packaging/linux/Containerfile).
#
#   scripts/run-in-container.sh <command> [args...]      e.g. ./build-linux/Tests "[midi]"
#
# - The repo is mounted with :z (a shared SELinux label). Never :Z: that gives the folder a
#   label private to one container, and two containers relabelled it under each other.
# - One container at a time: a second run waits on build-linux/.lock instead of colliding.
# - ccache lives in ~/.cache/ccache-time-looper, so unchanged files never compile again.
# - BUILD, TIMELOOPER_TUNING and TIMELOOPER_LTO are passed in when set.
# Prints the elapsed time at the end.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $# -gt 0 ]] || { echo "usage: scripts/run-in-container.sh <command> [args...]" >&2; exit 2; }
IMAGE=time-looper-build
CACHE="$HOME/.cache/ccache-time-looper"
mkdir -p "$CACHE" build-linux
if ! podman image exists "$IMAGE"; then
    echo "building the $IMAGE image first (about 5 minutes)"
    podman build -t "$IMAGE" -f packaging/linux/Containerfile packaging/linux
fi
ENV=()
for name in BUILD TIMELOOPER_TUNING TIMELOOPER_LTO; do
    [[ -n "${!name:-}" ]] && ENV+=(-e "$name=${!name}")
done
START=$SECONDS
exec 9> build-linux/.lock
if ! flock -n 9; then
    echo "another container is using the repo; waiting for it to finish"
    flock 9
fi
status=0
podman run --rm --userns=keep-id -e HOME=/tmp -e CCACHE_DIR=/ccache "${ENV[@]}" \
    -v "$CACHE":/ccache:z -v "$PWD":/src:z -w /src "$IMAGE" "$@" || status=$?
ELAPSED=$((SECONDS - START))
printf 'elapsed: %dm %02ds\n' $((ELAPSED / 60)) $((ELAPSED % 60))
exit "$status"
