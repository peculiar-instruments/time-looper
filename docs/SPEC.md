# SPEC: plugin-lab, first plugin: dual-channel time effect and micro-looper

2026-12-07, rev 6 (Bitwig on Linux added as milestone 1b, see issue #3). Built with coding agents on macOS and Linux. Tested in Ableton Live (VST3, macOS) and Bitwig Studio (CLAP and VST3, Fedora Linux); AU is built and validated for Logic Pro.

## What it is

A free audio plugin for Ableton Live on macOS and Bitwig Studio on Linux that recreates the behaviour of the Chase Bliss MOOD MkII: a wet channel (delay, reverb, slip) and a micro-looper, clocked together and routable into each other. Main uses: processing a modular synth coming into Ableton through an audio interface, and live performance in Bitwig on a Fedora Linux rig.

Written mostly by Claude Code, judged by ear. Claude Code checks it is correct and stable; the author decides whether it sounds and feels right.

One plugin, one repo. If a second plugin follows, shared code gets pulled into a template then, not now.

## Targets

| Item | Choice |
|---|---|
| OS | macOS, universal binary (arm64 + x86_64). Linux x86_64, tested on Fedora 45 (including image-based Fedora, e.g. bootc/Atomic) with Bitwig 6.x |
| Hosts | Primary: Ableton Live on macOS (VST3) and Bitwig Studio on Linux (CLAP, with VST3 as fallback). Secondary: Logic Pro (AU), built and validated in CI but not hand-tested every milestone. Do not mix formats of the plugin in one Live Set or Bitwig project |
| Formats | macOS: VST3, AU, CLAP. Linux: VST3, CLAP. All from one JUCE project; CLAP via `clap-juce-extensions`. CLAP and Linux arrive in milestone 1b |
| Bus layouts | mono to stereo, stereo to stereo |
| Price | Free |
| Not in v1 | Windows, Linux ARM, LV2, AAX, MIDI learn, custom preset browser (host presets only), signing and notarisation |

## Getting started on a Mac

Assumes a Mac with nothing installed for development. Git, terminal and GitHub are familiar.

### 1. Base tools

1. **Homebrew:** install from brew.sh. This also installs Apple's command line tools (including git).
2. **Xcode:** install full Xcode from the App Store (the command line tools alone are not enough for AU builds). Open it once to accept the licence and let it install components, then run `sudo xcode-select -s /Applications/Xcode.app`.
3. **Build tools:** `brew install git gh cmake ninja llvm`. Homebrew's `llvm` is only for the RealtimeSanitizer build; normal builds use Xcode's clang.
4. **pluginval:** download the macOS build from github.com/Tracktion/pluginval releases, unzip, and move the binary somewhere on your PATH (e.g. `/usr/local/bin`).

### 2. GitHub access

Claude Code uses the same `git` and `gh` as your terminal, so once these are authenticated, Claude Code can clone, commit, push and open pull requests.

1. `git config --global user.name "Your Name"` and `git config --global user.email "<your GitHub email>"`.
2. `gh auth login`: choose GitHub.com, HTTPS, and log in with the browser.
3. `gh auth setup-git` so plain `git push` uses the same login.
4. Check: `gh auth status` shows you logged in.

### 3. Claude Code

1. Needs a paid Claude plan (Pro or Max) or an Anthropic Console account.
2. Install: follow docs.claude.com (Claude Code > Setup) for the current Mac installer.
3. Run `claude` in a terminal once and sign in through the browser.
4. Claude Code works inside whatever folder you start it from. Always start it from the repo root.

### 4. Repo and first build

1. Clone the repo (already created from the Pamplejuce template): `gh repo clone <owner>/<plugin-name>`.
2. `cd <plugin-name>` then `git submodule update --init --recursive` (JUCE is a submodule).
3. Build before changing anything: `cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Release` then `cmake --build Builds`. The built plugins are copied to `~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`.
4. **Load in Live:** Settings > Plug-Ins, turn on "Use VST3 Plug-In System Folders", rescan, and drop the Pamplejuce example plugin on a track.
5. Push once and check the GitHub Actions run goes green.

If any step fails, fix it before writing plugin code. Claude Code can help diagnose: start `claude` in the repo and paste the error.

### 5. Hand over to Claude Code

1. Put this spec in the repo as `docs/SPEC.md`.
2. Copy the Rules section below into `CLAUDE.md` at the repo root, plus the build and test commands from step 4.
3. Start `claude` in the repo and ask it to begin milestone 1, reading `docs/SPEC.md` first.

### Getting builds to Logic users

GitHub Actions uploads the VST3 and AU bundles as build artifacts. Download the AU, copy it to `~/Library/Audio/Plug-Ins/Components`, and clear the download quarantine with `xattr -dr com.apple.quarantine <bundle>`, because the builds are unsigned. If Logic does not see it, `killall -9 AudioComponentRegistrar` and rescan in Logic's Plug-in Manager.

## Getting started on Linux (Fedora)

For the Bitwig rig. Assumes Fedora 45, x86_64. On an image-based Fedora (bootc, Silverblue/Atomic) the host's packages can't be changed with `dnf`: build inside a Fedora 45 toolbox or distrobox container, and put runtime libraries (step 2) into the host image instead. Package names are a first pass and need checking on a real Fedora 45 install.

1. **Build tools and JUCE dependencies:**
   `sudo dnf install git gh cmake ninja-build gcc-c++ clang alsa-lib-devel pipewire-jack-audio-connection-kit-devel freetype-devel fontconfig-devel libcurl-devel libX11-devel libXcomposite-devel libXcursor-devel libXext-devel libXinerama-devel libXrandr-devel libXrender-devel libXi-devel mesa-libGLU-devel mesa-libEGL-devel webkit2gtk4.1-devel gtk3-devel`
2. **Why the `-devel` packages matter at runtime too:** JUCE's Linux WebView loads WebKitGTK with `dlopen("libwebkit2gtk-4.1.so")` (also `libgtk-3.so`, `libsoup-3.0.so`, `libjavascriptcoregtk-4.1.so`), the unversioned names. On Fedora those symlinks ship in the `-devel` packages, so a machine with only the runtime packages may show no GUI. To confirm on Fedora 45; see rule 16. These libraries are needed wherever Bitwig runs (the host image), not only where the plugin is built.
3. **pluginval and clap-validator:** download the Linux builds from github.com/Tracktion/pluginval and github.com/free-audio/clap-validator releases and put them on your PATH.
4. **Repo and first build:** same as step 4 of the Mac guide. Plugins are copied to `~/.vst3` and `~/.clap`.
5. **Load in Bitwig:** Settings > Locations > Plug-ins, make sure `~/.clap` and `~/.vst3` are scanned, rescan, and add the plugin to a track. Prefer the CLAP version.
6. **Display:** JUCE on Linux is X11 only, as is Bitwig, so on a Wayland compositor (GNOME, KDE, labwc and other wlroots compositors) both run through XWayland. The WebView embeds a GTK window into the plugin's X11 window, so GTK must also use X11 (`GDK_BACKEND=x11` if it doesn't by default). Headless rigs viewed over VNC may also need WebKit's GPU compositing turned off (`WEBKIT_DISABLE_COMPOSITING_MODE=1` is the usual switch). Both are guesses until tried; rule 16 is the safety net.
7. **Bitwig install:** the `.deb` install (or the binary run outside the sandbox) sees `~/.clap` and `~/.vst3` and the system WebKitGTK. The Flatpak build runs in a sandbox that may hide both: plugin paths need Flatpak filesystem overrides, and the Flatpak runtime does not include WebKitGTK, so the WebView GUI will likely not load there (rule 16 covers this).
8. **RealtimeSanitizer:** Fedora's clang supports `-fsanitize=realtime` directly, so the RealtimeSanitizer build is easier here than on an Intel Mac.

### Getting builds to the Bitwig rig

GitHub Actions uploads Linux VST3 and CLAP bundles (once the Linux CI job exists, see below). Copy the `.clap` file to `~/.clap` and the `.vst3` folder to `~/.vst3`, then rescan in Bitwig. These are user folders, so this works on image-based systems without rebuilding the OS image. Building in a container on the rig is just as quick and tests the real system.

## Stack

| Part | Choice |
|---|---|
| Framework | JUCE (current major version), CMake + Ninja |
| Starting point | Pamplejuce template: CMake, Catch2 tests, pluginval and GitHub Actions already wired |
| GUI | JUCE WebView UI: HTML, CSS and JS in `source/ui/`, bound to parameters with JUCE's web relay and attachment classes |
| Tests | Catch2 unit tests on the DSP, plus an offline render tool |
| Validation | `pluginval` (VST3 and AU), `auval` (AU) and `clap-validator` (CLAP), locally and in CI |
| Realtime check | Clang RealtimeSanitizer (`-fsanitize=realtime`: Homebrew or MacPorts LLVM on macOS, system clang on Fedora) on a test build |
| CI | Required: one macOS job (build, tests, pluginval, auval), as now. Optional: one Linux job, not a required check (see CI below) |

## Fixed identifiers (never change once used)

Chosen at milestone 1. Changing any of these later breaks saved Live Sets, Bitwig and Logic projects.

| Item | Rule |
|---|---|
| Manufacturer code | 4 characters, at least one uppercase letter (all-lowercase codes are reserved by Apple) |
| Plugin code | 4 characters, unique to this plugin |
| Bundle ID | reverse domain, e.g. `com.<yourname>.<pluginname>`. Also used as the CLAP id |
| Parameter ids | defined in `Params.h` |

## Repo layout

```
<plugin-name>/
  CLAUDE.md                  read first: rules below, commands, what not to touch
  CMakeLists.txt
  docs/SPEC.md               this spec
  source/
    dsp/                     plain C++, no JUCE GUI or plugin headers: delay, reverb, looper, stretch, smoothing
      Transport.h            plain struct: bpm, ppqPosition, isPlaying, sampleRate
    params/Params.h          single parameter table: id, name, range, default, skew, unit; plus routing and mode tables
    PluginProcessor.*        thin: fills Transport from the playhead, wires params to dsp, saves state
    PluginEditor.*           thin: hosts the WebView, binds params
    ui/                      index.html, style.css, app.js, assets (embedded as BinaryData)
  tools/render/              console app: runs dsp offline, fills Transport from CLI args, writes WAV + report.json
  tests/                     Catch2
  refs/                      reference WAVs to compare against (not committed if large)
  .github/workflows/         build, test, pluginval, auval, upload VST3 and AU bundles
```

## Rules (copy into CLAUDE.md)

1. **DSP is plain C++ in `source/dsp/`.** No JUCE GUI or plugin code there, so it can be tested and rendered offline without a DAW.
2. **One parameter table.** `Params.h` is the only place a parameter's id, range, default, skew and unit are defined. Mode and routing behaviour ("modify" meaning per mode, routing modes) are tables beside it, not branches scattered in code. The processor and tests read it; the GUI builds its controls from the parameter list the processor exposes at runtime, never a hardcoded copy.
3. **Realtime rules in `processBlock`:** no allocation, no locks, no file or network IO, no logging. `ScopedNoDenormals` at the top. Allocate every buffer in `prepareToPlay` for the maximum loop length (rule 9) and block size. Mark realtime functions `[[clang::nonblocking]]` so RealtimeSanitizer checks them.
4. **Any block size, any sample rate.** Smoothing and tempo-derived values are computed per sample, not per block, so output does not depend on block size.
5. **Smooth every continuous parameter** (about 20 ms) to avoid zipper noise.
6. **Tempo through `Transport`.** The processor fills `Transport` from the playhead every block; the DSP only sees `Transport`. Synced times follow the host tempo, including tempo changes. When the transport is stopped, use the last known BPM and free-run from there.
7. **Tempo change on a running delay:** crossfade to the new time (no pitch glide). Slip mode is where pitch artefacts are intentional.
8. **Feedback is bounded.** Soft-clip inside every feedback path so no setting can exceed 0 dBFS or run away.
9. **Maximum loop length: 60 s** at up to 96 kHz stereo (about 46 MB RAM per instance).
10. **Latency.** Target zero. If any mode needs latency (Stretch, Slip), report it with `setLatencySamples` and delay the dry path to match.
11. **Looper transport is host parameters.** Record, play, overdub and clear are automatable parameters so Live's MIDI map, Logic's controller assignments and automation can reach them.
12. **Input level control with a meter.** Modular signals arrive hot; the input stage must handle that without clipping the wet or loop paths.
13. **State:** all parameters plus a schema version field, so parameters can be added later. Loop audio is not saved with the project in v1.
14. **GUI assets** are embedded as BinaryData and served through a resource provider. Dev builds may load from a localhost server for hot reload.
15. **Original look and name.** The behaviour can match the MOOD MkII. Do not use the MOOD or Chase Bliss name, their panel artwork, or a copy of their layout, especially if the repo is public.
16. **The plugin must stay usable without its WebView.** If WebKitGTK is missing (Linux without it, or a sandboxed host), the editor falls back to a plain JUCE editor built from the same runtime parameter list, so a live set never loses control of the plugin.
17. **Cross-platform from the start.** No macOS-only (or Linux-only) APIs in `source/dsp/`, and only behind a JUCE abstraction or a clearly marked `#if` in the processor and editor. Platform specifics otherwise live in CMake. Code written before milestone 1b must still build on Linux once 1b starts.

## Development loop

| Loop | Command | Who judges |
|---|---|---|
| Unit tests | `ctest` | Claude Code |
| Offline render | `tools/render --preset x --in refs/modular.wav --bpm 120` writes WAV, waveform/spectrogram PNG, `report.json` (peak, RMS, DC, decay time, loop length error in samples, tempo-sync error in ms) | Claude Code reads the report; the author listens to the WAV |
| Validation | `pluginval --strictness-level 8` on VST3 and AU, `auval -v aufx <plugin code> <manufacturer code>` | Claude Code |
| In Ableton | Build, rescan in Live, play | Author |
| In Bitwig (Linux) | Build on the rig or take the CI bundle, rescan, play; CLAP first | Bitwig tester (`thegdyne`) |
| In Logic | AU from CI, play; spot checks, not every milestone | Logic tester, when available |

Tests the plugin must pass, in CI:
- No NaN or inf at defaults, all-min and all-max.
- No peak above 0 dBFS at defaults, all-min and all-max (relies on rule 8).
- Bypass and dry paths are bit-exact or within -120 dB, after latency compensation.
- Block size invariance: with static parameters and a fixed Transport, outputs at block sizes 1, 37, 64, 512 and 2048 differ by less than -100 dB.
- Same behaviour at 44.1, 48 and 96 kHz (times scale correctly).
- Tails end: looper cleared, feedback below self-oscillation, freeze off; silence in, output below -90 dBFS within the longest decay plus 1 s.
- RealtimeSanitizer build runs the render with no violations.

### CI

Kept light: one required check per PR, as now.

| Job | Runs on | Required | Cost per PR |
|---|---|---|---|
| `macOS` (existing) | Every PR and push to `main`; docs-only PRs skip the build | Yes | Unchanged |
| `Linux` (proposed) | Pushes to `main`, and PRs that change `source/`, `CMakeLists.txt`, `cmake/` or `tests/`. Runs in parallel with `macOS` | No: a red Linux job is a warning, not a merge block | Guess: 10 to 15 minutes the first time, 4 to 8 minutes once its build cache is warm. No minutes billed while the repo is public |

The Linux job builds on GitHub's Ubuntu 24.04 runner (glibc 2.39), which runs on Fedora 45 (glibc 2.44) because glibc is backwards compatible. A Fedora container would match the rig more closely but adds several minutes of package installs per run, and local builds on the rig already cover Fedora. The job runs the Catch2 tests, `clap-validator` on the CLAP, and `pluginval` on the VST3 under a virtual display, then uploads both bundles.

When something sounds wrong, give Claude Code a reference ("like this WAV", ideally a recording of the real pedal) or ask for 3 variants to A/B, rather than describing it in adjectives.

## The plugin

Our interpretation of the MOOD MkII, refined by ear as we go.

| Section | Function |
|---|---|
| Wet channel | One of: Delay (tempo-synced or free, feedback, tone), Reverb, Slip (pitch and time smear of the delay line) |
| Loop channel | Micro-looper: record, play, overdub, clear. Modes: Env (playback follows input level), Tape (speed and direction), Stretch (time-stretch without pitch change) |
| Clock | One control sets delay time and loop length, synced to host tempo or free |
| Routing | Three modes: wet into loop, loop into wet, parallel |
| Per channel | Level, a mode selector, a "modify" control whose meaning depends on mode |
| Global | Mix, input level with meter, bypass |

### Milestones

Each one ends with a plugin that loads in Live (macOS), passes the required CI check, and passes `auval`. Linux and Bitwig are owned by `thegdyne`: they test each milestone there and file anything Linux-specific as its own issue, which does not hold up the milestone. Logic is spot-checked.

| # | Milestone | Done when |
|---|---|---|
| 0 | Setup | Getting started steps 1 to 5 done: example plugin builds locally, loads in Live, CI green |
| 1 | Template and GUI shell | Builds universal VST3 and AU in CI, fixed identifiers chosen (the bundle ID is also the CLAP id), loads in Live, Logic smoke-tested, WebView GUI shows one knob (built from the runtime parameter list) controlling output gain, plain-editor fallback (rule 16) in place, cross-platform rules (rule 17) followed, automatable, state with schema version saves with the project |
| 1b | Linux and Bitwig | CLAP added to the macOS build; Linux VST3 and CLAP build on Fedora locally and in the optional, non-required Linux CI job; loads in Bitwig on Fedora (CLAP first); WebView GUI works there or the fallback editor shows; the "Getting started on Linux" steps confirmed and corrected. Owned and tested by `thegdyne`; milestone 2 does not wait for it |
| 2 | Wet channel | Delay synced to host tempo (1/16 to 1 bar) with feedback, tone and bounded feedback; then Reverb; then Slip. Delay time error under 1 sample at 44.1, 48 and 96 kHz |
| 3 | Looper core | Record, play, overdub and clear as host parameters, loop length quantised to host bars, max 60 s. No clicks at loop boundaries (crossfade) |
| 4 | Looper modes | Tape (varispeed and reverse), Env, then Stretch. Stretch is the hardest; accept a simple granular version first. Latency reported if needed |
| 5 | Routing and finish | Three routing modes, modify controls, final GUI design, factory presets as host presets |

## Open questions

1. Plugin name, and an original visual direction for the GUI.
2. Public or private repo, and licence. Private and personal use: licence barely matters. Public and free: JUCE under AGPLv3 is simplest (the plugin's source must stay open, including the JS UI). Closed and free: JUCE Starter tier (check the EULA).
3. Which MOOD MkII behaviours matter most? Worth listing from the pedal's manual before milestone 2, e.g. whether the looper should record continuously so it can capture what just happened (changes rule 9).
4. Which Ableton Live, Bitwig Studio and Logic versions to test against, and whether Bitwig on the rig is the `.deb` or the Flatpak install.
5. CPU budget per instance. The Linux rig runs 256 samples at 48 kHz (about 5.3 ms) live and 128 when recording; budget numbers stay provisional until that rig's hardware settles.
