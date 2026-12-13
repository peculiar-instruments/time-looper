# Linux: build and run in Bitwig

## Needs on the machine that runs it
- x86_64 Linux with glibc 2.38 or newer (Ubuntu 24.04, Mint 22, Fedora 40+)
- WebKitGTK 4.1 runtime for the panel: `webkit2gtk4.1` (Fedora) or `libwebkit2gtk-4.1-0` (Ubuntu, Mint). Without it the plugin runs but the panel is blank
- GTK 3

## Building and testing: the scripts, and only the scripts

Everything runs in the `time-looper-build` container (packaging/linux/Containerfile) through these scripts. Never call `podman` on the repo directly, and never start a second container on it by hand: `scripts/run-in-container.sh` mounts the repo with a shared SELinux label (`:z`; `:Z` let two containers relabel it under each other on 2026-12-12), keeps the compiler cache in `~/.cache/ccache-time-looper`, and makes a second run wait on `build-linux/.lock`.

| Script | What it does | When |
|---|---|---|
| `scripts/quick-vst3.sh [tag]` | Incremental Release VST3 and Tests in `build-linux`, without link-time optimisation, then only the tests for the tag (default `[midi]`); `--no-tests` builds the VST3 only. 30-40 s for a one-file change | Every change while iterating |
| `scripts/install.sh` | Installs the VST3 from `build-linux` (the dev build) on the synth box and checks its sha256 matches, then says to restart Bitwig with `rs synth 'systemctl --user -M synth@ restart synth-host.service'`; `BUILD=build-linux-release scripts/install.sh` installs the release build | After quick-vst3.sh |
| `scripts/full-test.sh` | Every suite: Release tuning on (`build-linux`), Release tuning off (`build-linux-notuning`), Debug (`build-linux-debug`) | Only when asked: full suites run on GitHub CI after a push, never as a local wait (CLAUDE.md) |
| `scripts/release.sh` | The .deb (Standalone and VST3) and the VST3 tarball, with link-time optimisation, in `build-linux-release` (or `build-linux-release-notuning` with `TIMELOOPER_TUNING=OFF`) | For a package |
| `scripts/run-in-container.sh <command>` | Anything else in the container, e.g. `scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"` | |

While iterating use quick-vst3.sh only; never the full Debug suite. The first run of full-test.sh, or of release.sh, builds each new folder from scratch and takes a while; after that only what changed compiles.

Releases come from `build-linux-release/` (or `build-linux-release-notuning/`), never from `build-linux/`, which is the dev build without link-time optimisation. Outputs there:
- `deb/time-looper_<version>_amd64.deb`: Standalone and VST3 for Ubuntu and Mint
- `time-looper-<version>-vst3-linux.tar.gz`: the VST3 bundle on its own

The editor test opens the real window and WebView and floods it with MIDI CCs, so it needs a display and is left out of normal runs:

    scripts/run-in-container.sh xvfb-run -a ./build-linux/Tests "[.editor]"

`packaging/linux/install-vst3.sh <ssh host> [user]` installs on another machine (install.sh calls it for the synth box).

## Bitwig
1. Settings > Locations > Plug-in Locations: `~/.vst3` listed and ticked, then rescan
2. Settings > Plug-ins: hosting mode by Vendor (the default) is fine
3. Browser: search Time Looper, drop it on an audio track or after an instrument

## VST3 thread probe

`tools/vst3-thread-probe` is a small VST3 host. It checks that the built plug-in reports MIDI-driven parameter changes to the host only from threads the host owns. It loads the VST3 with no editor open and sends a sweep of CC14 (Time) on channel 16 into `process()` from an audio thread. Then it counts which thread each change reached the host on. A VST3 plug-in may call the host's edit methods only from the host's UI thread; changes made while processing go back through `process()`. A call from any other thread is what hung Bitwig on 2026-12-12. The `[midi][thread]` tests check the same rule inside the test binary; the probe checks the real VST3 wrapper.

Build it (off by default; the option stays set in `build-linux` once on):

```bash
scripts/run-in-container.sh cmake -B build-linux -DTIMELOOPER_VST3_PROBE=ON .
scripts/run-in-container.sh scripts/container/cmake-build.sh build-linux Release ON Vst3ThreadProbe
```

Run it on the built VST3 (optional second argument: seconds, default 4). It needs no display:

```bash
scripts/run-in-container.sh ./build-linux/Vst3ThreadProbe_artefacts/Release/Vst3ThreadProbe "build-linux/Pamplejuce_artefacts/Release/VST3/Time Looper.vst3"
```

Exit codes: 0, every change reached the host on the audio thread (through `process()`) or the host's UI thread; 1, some arrived on another thread; 2, it could not load the plug-in or find its Time parameter.

## Why the build script edits JUCE
JUCE opens WebKit and GTK by their development file names (`libwebkit2gtk-4.1.so`), which only exist when the `-dev` packages are installed. `scripts/container/cmake-build.sh` switches those to the runtime names (`.so.0`) for the build and puts the JUCE file back afterwards, so the submodule stays clean.
