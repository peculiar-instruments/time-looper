# SPEC: plugin-lab, first plugin: dual-channel time effect and micro-looper

2026-12-06, rev 5. Built with a coding agent on a Mac. Tested in Ableton Live (VST3) and Logic Pro (AU).

## What it is

A free audio plugin for Ableton Live on macOS that recreates the behaviour of the Chase Bliss MOOD MkII: a wet channel (delay, reverb, slip) and a micro-looper, clocked together and routable into each other. Main use: processing a modular synth coming into Ableton through an audio interface.

Written mostly by Claude Code, judged by ear. Claude Code checks it is correct and stable; the author decides whether it sounds and feels right.

One plugin, one repo. If a second plugin follows, shared code gets pulled into a template then, not now.

## Design principles

These guide every design and code decision. When a proposal conflicts with one, change the proposal or change the principle by PR, not quietly in code.

1. **One central clock.** A single, robust, lightweight clock is the only source of timing in the plugin. Every time-based part (delay, looper, reverb pre-delay and modulation, any LFO or ramp) reads its timing from that clock instead of keeping its own. Changing the clock moves all of them together, so they cannot drift apart.
2. **Time is counted in samples, from the host.** Each block, the clock takes the host's position and tempo and counts forward in samples. It never uses wall-clock time. No timers, extra threads or allocation in the audio path (see rules 3, 4 and 6). The aim is the steady, deterministic timing of a dedicated sequencer, not the jitter of general-purpose OS scheduling.
3. **Central, not bulky.** Build results from a small, solid base rather than chasing them with special cases. Add complexity only when listening tests against reference recordings of the real pedal show it is needed, and say which test showed it in the PR.
4. **Efficient.** The central engine should be cheap enough to leave on everywhere. The low-power Linux CPU figure is a reference point, not the ruling constraint; efficiency comes from the design in principle 3, not from cutting features.

How the clock behaves in detail (what Clock does while synced to the host, capture length, the list of note divisions) is still open in #8, and reverb research is in #10. Those decisions should fit these principles.

## Targets

| Item | Choice |
|---|---|
| OS | macOS, universal binary (arm64 + x86_64) |
| Hosts | Ableton Live (VST3) and Logic Pro (AU). Do not mix VST3 and AU instances of the plugin in one Live Set |
| Formats | VST3 and AU, both built from one JUCE project |
| Bus layouts | mono to stereo, stereo to stereo |
| Price | Free |
| Not in v1 | Windows, CLAP, AAX, MIDI learn, custom preset browser (host presets only), signing and notarisation |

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

## Stack

| Part | Choice |
|---|---|
| Framework | JUCE (current major version), CMake + Ninja |
| Starting point | Pamplejuce template: CMake, Catch2 tests, pluginval and GitHub Actions already wired |
| GUI | JUCE WebView UI: HTML, CSS and JS in `source/ui/`, bound to parameters with JUCE's web relay and attachment classes |
| Tests | Catch2 unit tests on the DSP, plus an offline render tool |
| Validation | `pluginval` (VST3 and AU) and `auval` (AU), locally and in CI |
| Realtime check | Clang RealtimeSanitizer (`-fsanitize=realtime`, Homebrew LLVM) on a test build |

## Fixed identifiers (never change once used)

Chosen at milestone 1. Changing any of these later breaks saved Live Sets and Logic projects.

| Item | Rule |
|---|---|
| Manufacturer code | 4 characters, at least one uppercase letter (all-lowercase codes are reserved by Apple) |
| Plugin code | 4 characters, unique to this plugin |
| Bundle ID | reverse domain, e.g. `com.<yourname>.<pluginname>` |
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

## Development loop

| Loop | Command | Who judges |
|---|---|---|
| Unit tests | `ctest` | Claude Code |
| Offline render | `tools/render --preset x --in refs/modular.wav --bpm 120` writes WAV, waveform/spectrogram PNG, `report.json` (peak, RMS, DC, decay time, loop length error in samples, tempo-sync error in ms) | Claude Code reads the report; the author listens to the WAV |
| Validation | `pluginval --strictness-level 8` on VST3 and AU, `auval -v aufx <plugin code> <manufacturer code>` | Claude Code |
| In Ableton | Build, rescan in Live, play | Author |
| In Logic | AU from CI, play | Logic tester |

Tests the plugin must pass, in CI:
- No NaN or inf at defaults, all-min and all-max.
- No peak above 0 dBFS at defaults, all-min and all-max (relies on rule 8).
- Bypass and dry paths are bit-exact or within -120 dB, after latency compensation.
- Block size invariance: with static parameters and a fixed Transport, outputs at block sizes 1, 37, 64, 512 and 2048 differ by less than -100 dB.
- Same behaviour at 44.1, 48 and 96 kHz (times scale correctly).
- Tails end: looper cleared, feedback below self-oscillation, freeze off; silence in, output below -90 dBFS within the longest decay plus 1 s.
- RealtimeSanitizer build runs the render with no violations.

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

Each one ends with a plugin that loads in Live and Logic and passes CI.

| # | Milestone | Done when |
|---|---|---|
| 0 | Setup | Getting started steps 1 to 5 done: example plugin builds locally, loads in Live, CI green |
| 1 | Template and GUI shell | Builds universal VST3 and AU in CI, fixed identifiers chosen, loads in Live and Logic, WebView GUI shows one knob (built from the runtime parameter list) controlling output gain, automatable, state with schema version saves with the project |
| 2 | Wet channel | Delay synced to host tempo (1/16 to 1 bar) with feedback, tone and bounded feedback; then Reverb; then Slip. Delay time error under 1 sample at 44.1, 48 and 96 kHz |
| 3 | Looper core | Record, play, overdub and clear as host parameters, loop length quantised to host bars, max 60 s. No clicks at loop boundaries (crossfade) |
| 4 | Looper modes | Tape (varispeed and reverse), Env, then Stretch. Stretch is the hardest; accept a simple granular version first. Latency reported if needed |
| 5 | Routing and finish | Three routing modes, modify controls, final GUI design, factory presets as host presets |

## Open questions

1. Plugin name, and an original visual direction for the GUI.
2. Public or private repo, and licence. Private and personal use: licence barely matters. Public and free: JUCE under AGPLv3 is simplest (the plugin's source must stay open, including the JS UI). Closed and free: JUCE Starter tier (check the EULA).
3. Which MOOD MkII behaviours matter most? Worth listing from the pedal's manual before milestone 2, e.g. whether the looper should record continuously so it can capture what just happened (changes rule 9).
4. Which Ableton Live version and Logic version to test against.
5. CPU budget per instance.
