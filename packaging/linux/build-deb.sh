#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
BUILD=build-linux
VERSION=$(tr -d '[:space:]' < VERSION)
ART="$BUILD/Pamplejuce_artefacts/Release"
PKG="$BUILD/deb/time-looper_${VERSION}_amd64"
CC=clang CXX=clang++ cmake -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release .
cmake --build "$BUILD" --target Pamplejuce_Standalone Pamplejuce_VST3
rm -rf "$PKG"
mkdir -p "$PKG/DEBIAN" "$PKG/opt/peculiar-instruments/time-looper" "$PKG/usr/bin" "$PKG/usr/lib/vst3" "$PKG/usr/share/applications" "$PKG/usr/share/icons/hicolor/512x512/apps"
cp "$ART/Standalone/Time Looper" "$PKG/opt/peculiar-instruments/time-looper/time-looper"
ln -s /opt/peculiar-instruments/time-looper/time-looper "$PKG/usr/bin/time-looper"
cp -r "$ART/VST3/Time Looper.vst3" "$PKG/usr/lib/vst3/"
cp packaging/icon.png "$PKG/usr/share/icons/hicolor/512x512/apps/time-looper.png"
cat > "$PKG/usr/share/applications/time-looper.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Time Looper
Comment=Peculiar Instruments PI-001
Exec=time-looper
Icon=time-looper
Categories=AudioVideo;Audio;
DESKTOP
cat > "$PKG/DEBIAN/control" <<CONTROL
Package: time-looper
Version: ${VERSION}
Architecture: amd64
Maintainer: Peculiar Instruments
Depends: libc6 (>= 2.38), libasound2t64 | libasound2, libfreetype6, libgtk-3-0t64 | libgtk-3-0, libwebkit2gtk-4.1-0
Recommends: pipewire-jack | libjack-jackd2-0
Description: Time Looper standalone app and VST3
CONTROL
dpkg-deb --build --root-owner-group "$PKG"
ls -l "$BUILD/deb/"*.deb
