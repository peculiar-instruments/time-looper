#!/usr/bin/env bash
#
# Build the plugin on this Mac, install the AU and VST3, and validate the AU.
#
# Usage:
#   scripts/build-local.sh              build what is checked out now
#   scripts/build-local.sh 21           build the head of PR #21
#   scripts/build-local.sh my-branch    build the head of a branch on origin
#
# With a PR number or branch it fetches and checks out that commit (detached),
# so it never moves or pushes any branch. It stops if tracked files have
# uncommitted changes. Release build, this Mac's architecture only.
#
# Works on Apple Silicon and Intel Macs.
# Needs: Xcode or its command line tools, plus cmake and ninja. Any cmake and
# ninja already installed are used (Homebrew, MacPorts or other). If one is
# missing it is installed with Homebrew when brew exists; on MacPorts run
# sudo port install cmake ninja

set -euo pipefail

say() { printf '==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

main() {
    [ "$(uname -s)" = "Darwin" ] || die "this script only runs on macOS"
    # Also look in the MacPorts and Homebrew folders; the existing PATH wins.
    PATH="$PATH:/opt/local/bin:/opt/homebrew/bin:/usr/local/bin"

    local tool missing=()
    for tool in cmake ninja; do
        command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
    done
    if [ "${#missing[@]}" -gt 0 ]; then
        command -v brew >/dev/null 2>&1 || die "missing: ${missing[*]}. With MacPorts: sudo port install ${missing[*]}"
        say "Installing with Homebrew: ${missing[*]}"
        brew install "${missing[@]}"
    fi

    local cmd
    for cmd in git cmake ninja clang auval codesign; do
        command -v "$cmd" >/dev/null 2>&1 || die "'$cmd' not found"
    done
    cd "$(dirname "$0")/.."

    local target="${1:-}"
    if [ -n "$target" ]; then
        git diff --quiet HEAD -- || die "uncommitted changes to tracked files; commit or stash them first"
        local ref="$target"
        if [[ "$target" =~ ^#?[0-9]+$ ]]; then ref="pull/${target#\#}/head"; fi
        say "Fetching $ref"
        git fetch origin "$ref"
        git checkout --detach FETCH_HEAD
    fi
    git submodule update --init --recursive
    say "Building $(git log -1 --format='%h %s')"

    local build=Builds/local
    # Listening builds include the Tuning and Reverb panels (on by default since v1).
    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTIMELOOPER_TUNING=ON
    # The build also copies both plugins into ~/Library/Audio/Plug-Ins.
    cmake --build "$build" --target Pamplejuce_AU Pamplejuce_VST3

    local au="$HOME/Library/Audio/Plug-Ins/Components/Time Looper.component"
    local vst3="$HOME/Library/Audio/Plug-Ins/VST3/Time Looper.vst3"
    local bundle
    for bundle in "$au" "$vst3"; do
        [ -d "$bundle" ] || die "not installed: $bundle"
        xattr -dr com.apple.quarantine "$bundle" 2>/dev/null || true
        codesign --verify "$bundle" 2>/dev/null || codesign --force --deep --sign - "$bundle"
        say "Installed $bundle"
    done

    local plist="$au/Contents/Info.plist" type subtype manu
    type=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:type" "$plist")
    subtype=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:subtype" "$plist")
    manu=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:manufacturer" "$plist")

    killall -9 AudioComponentRegistrar 2>/dev/null || true
    local log="$build/auval.log" i
    for i in 1 2 3 4 5; do
        say "Running auval $type $subtype $manu (try $i)"
        if auval -strict -v "$type" "$subtype" "$manu" >"$log" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$log"; then
            say "PASS. Quit and reopen your DAW to load the new build."
            return 0
        fi
        sleep 3
    done
    tail -n 40 "$log"
    die "auval FAILED. Full log: $log"
}

# Parsed in full before running, so checking out another commit is safe.
main "$@"
