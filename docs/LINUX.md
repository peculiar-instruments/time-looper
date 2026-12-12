# Linux: build and run in Bitwig

## Needs on the machine that runs it
- x86_64 Linux with glibc 2.38 or newer (Ubuntu 24.04, Mint 22, Fedora 40+)
- WebKitGTK 4.1 runtime for the panel: `webkit2gtk4.1` (Fedora) or `libwebkit2gtk-4.1-0` (Ubuntu, Mint). Without it the plugin runs but the panel is blank
- GTK 3

## Build (any Linux box with podman)

    podman build -t time-looper-build -f packaging/linux/Containerfile packaging/linux
    podman run --rm --userns=keep-id -e HOME=/tmp -v "$PWD":/src:Z time-looper-build ./packaging/linux/build-deb.sh

Outputs in `build-linux/`:
- `deb/time-looper_<version>_amd64.deb`: Standalone and VST3 for Ubuntu and Mint
- `time-looper-<version>-vst3-linux.tar.gz`: the VST3 bundle on its own

## Install the VST3 on another machine

    packaging/linux/install-vst3.sh <ssh host> [user]

Copies the bundle to `~<user>/.vst3` on that host (default user `synth`) and prints its sha256 next to the local build's, so you can check they match.

## Bitwig
1. Settings > Locations > Plug-in Locations: `~/.vst3` listed and ticked, then rescan
2. Settings > Plug-ins: hosting mode by Vendor (the default) is fine
3. Browser: search Time Looper, drop it on an audio track or after an instrument

## Why the build script edits JUCE
JUCE opens WebKit and GTK by their development file names (`libwebkit2gtk-4.1.so`), which only exist when the `-dev` packages are installed. `build-deb.sh` switches those to the runtime names (`.so.0`) for the build and puts the JUCE file back afterwards, so the submodule stays clean.
