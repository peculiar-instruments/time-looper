#!/usr/bin/env bash
#
# Download the listening WAVs (a standard phrase rendered through each mode) from
# the newest finished CI build of a PR or branch, and open the folder.
#
# Usage:
#   scripts/get-listening-renders.sh 21          newest build of PR #21
#   scripts/get-listening-renders.sh my-branch   newest build of a branch
#   scripts/get-listening-renders.sh             newest build of main
#
# Safe to re-run. Needs the GitHub CLI (gh) signed in. Set TL_REPO=owner/name for another copy.

set -euo pipefail

REPO="${TL_REPO:-thegdyne/time-looper}"
target="${1:-main}"

if [[ "$target" =~ ^#?[0-9]+$ ]]; then
    pr="${target#\#}"
    branch=$(gh api "repos/$REPO/pulls/$pr" --jq '.head.ref')
else
    branch="$target"
fi

# Newest run on the branch that has a listening-renders artifact.
run_id=""
for id in $(gh api -X GET "repos/$REPO/actions/workflows/build_and_test.yml/runs" -f branch="$branch" -f per_page=20 --jq '.workflow_runs[].id'); do
    count=$(gh api "repos/$REPO/actions/runs/$id/artifacts" --jq '[.artifacts[] | select(.name == "listening-renders" and .expired == false)] | length')
    if [ "$count" -gt 0 ]; then run_id="$id"; break; fi
done
[ -n "$run_id" ] || { echo "error: no build with listening renders on '$branch'" >&2; exit 1; }

dest="${TMPDIR:-/tmp}/time-looper-renders-$run_id"
rm -rf "$dest"
gh run download "$run_id" --repo "$REPO" --name listening-renders --dir "$dest"
echo "Downloaded run $run_id ($branch) to $dest"
ls "$dest"
if command -v open >/dev/null 2>&1; then open "$dest"; fi
