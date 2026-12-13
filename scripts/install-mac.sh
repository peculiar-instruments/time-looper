#!/usr/bin/env bash
# Installs a Time Looper release on this Mac: downloads the macOS zip from GitHub Releases,
# copies the AU and the VST3 into ~/Library/Audio/Plug-Ins, and checks the AU with auval.
#
#   scripts/install-mac.sh [version]      (default 1.0.0)
#
# The build is unsigned. curl does not mark its downloads as quarantined, so macOS lets the
# plug-ins load; the quarantine flag is cleared anyway, in case the files came another way.
set -euo pipefail
VERSION="${1:-1.0.0}"
URL="https://github.com/peculiar-instruments/time-looper/releases/download/v${VERSION}/Time.Looper-${VERSION}-macOS.zip"
DEST="$HOME/Library/Audio/Plug-Ins"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

echo "Downloading $URL"
curl -fL --progress-bar -o "$TMP/release.zip" "$URL"
unzip -q "$TMP/release.zip" -d "$TMP/release"

AU=$(find "$TMP/release" -type d -name "Time Looper.component" -print -quit)
VST3=$(find "$TMP/release" -type d -name "Time Looper.vst3" -print -quit)
[[ -n "$AU" && -n "$VST3" ]] || { echo "The zip has no Time Looper.component or Time Looper.vst3" >&2; exit 1; }

mkdir -p "$DEST/Components" "$DEST/VST3"
rm -rf "$DEST/Components/Time Looper.component" "$DEST/VST3/Time Looper.vst3"
ditto "$AU" "$DEST/Components/Time Looper.component"
ditto "$VST3" "$DEST/VST3/Time Looper.vst3"
xattr -dr com.apple.quarantine "$DEST/Components/Time Looper.component" "$DEST/VST3/Time Looper.vst3" 2>/dev/null || true
echo "Installed in $DEST/Components and $DEST/VST3"

# Make macOS rescan Audio Units, then validate: a MIDI-controlled effect (aumf).
killall -9 AudioComponentRegistrar 2>/dev/null || true
auval -v aumf TmLp Pcul
