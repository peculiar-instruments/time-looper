# Intel Mac and Codex setup

Milestone 0 baseline on 2026-12-07. The source checkout was at `93c1698`, with the submodules at their pinned revisions. The example plug-in appears in hosts as **Pamplejuce Demo**. Follow [CONTRIBUTING.md](../CONTRIBUTING.md) and [AGENTS.md](../AGENTS.md) when working from the repository root in Codex. [Spec revision 5](SPEC.md) governs this baseline while [issue #3](https://github.com/thegdyne/time-looper/issues/3) and [draft PR #4](https://github.com/thegdyne/time-looper/pull/4) await a joint decision.

## Tools and Codex

The Intel iMac runs macOS 15.7.5 with full Xcode 16.0, Apple Clang 16.0.0, CMake 3.31.12 and Ninja 1.13.2. Verify the selected Xcode with `xcode-select -p`.

Install the MacPorts package for your macOS version, then open a new terminal and install the build tools. The default MacPorts prefix is `/opt/local`. [MacPorts installation guide](https://guide.macports.org/chunked/installing.macports.html)

```sh
sudo /opt/local/bin/port selfupdate
sudo /opt/local/bin/port install cmake ninja gh
```

Install the standalone Codex CLI with OpenAI's installer. [Codex CLI installation](https://github.com/openai/codex#installing-and-running-codex-cli)

```sh
curl -fsSL https://chatgpt.com/codex/install.sh | sh
```

If the shell cannot find the tools or picks up a different copy, add this line to `~/.zprofile` for zsh and open a new terminal.

```sh
export PATH="$HOME/.local/bin:/opt/local/bin:/opt/local/sbin:$PATH"
```

Check the resolved paths and sign in before starting work from the repository root.

```sh
command -v codex cmake ninja gh
codex --version
gh auth status
codex
```

On the validated machine, `codex` resolves to `~/.local/bin/codex`, a symlink to `~/.codex/packages/standalone/current/bin/codex`. CMake, Ninja and GitHub CLI resolve under `/opt/local/bin`. Choose **Sign in with ChatGPT** on the first Codex launch.

## Local build

For a fresh checkout and a new build directory, run these commands from the repository root.

```sh
git submodule update --init --recursive
cmake -S . -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64
```

For an existing Intel Release build, run the build and validation commands without reconfiguring.

```sh
cmake --build Builds --config Release
ctest --test-dir Builds --build-config Release --output-on-failure
/usr/bin/auval -strict -v aufx P001 Pamp
```

Run `auval` from a terminal session with access to the macOS user Audio Unit registry. The Codex sandbox could not resolve the installed component during the earlier validation, and the same command passed with registry access.

The initial Intel Release build reported linker warnings involving Intel IPP. The Intel configuration fetches and links the IPP 2021.9.1 static libraries. The original warning text was unavailable during review. A subsequent VST3 relink using the existing build command and a temporary output succeeded with no linker diagnostics. Keep the initial warnings in the validation record alongside the clean relink.

`COPY_PLUGIN_AFTER_BUILD TRUE` enables JUCE's post-build copy into the current user's plug-in folders. The VST3 goes to `~/Library/Audio/Plug-Ins/VST3` and the AU to `~/Library/Audio/Plug-Ins/Components`. Before copying, JUCE verifies the bundle signature and applies an ad-hoc signature if verification fails. Both installed bundles reported `Signature=adhoc`. This is local code signing. Developer ID signing and notarisation are separate distribution steps.

## Milestone 0 validation

| Check | Result |
| --- | --- |
| Intel Release build | Passed. Ninja checked the VST3 manifest helper and found the compiled targets up to date. The incremental build emitted no warnings. |
| CTest | 4 of 4 passed in 5.69 seconds. The tests were `one is equal to one`, `Plugin instance`, `IPP version` and `Boot performance`. |
| Strict AU validation | Passed. `auval` reported `AU VALIDATION SUCCEEDED` for Pamplejuce Demo 0.0.1. |
| Installed VST3 | `~/Library/Audio/Plug-Ins/VST3/Pamplejuce Demo.vst3`. The `x86_64` executable matched the Release build output byte-for-byte. |
| Installed AU | `~/Library/Audio/Plug-Ins/Components/Pamplejuce Demo.component`. The `x86_64` executable matched the Release build output byte-for-byte. |
| Ableton Live 12.4.16 Suite, VST3 | Passed on the Intel iMac. `stevebriggs-tech` verified discovery and instantiation, audio passthrough, enabling and disabling without audible interruption, and saving, closing and reopening the Live Set. |

The dedicated **Time Looper** Live test project is stored outside the Git repository. The project was created without collecting factory packs.

To repeat the host check, open **Settings → Plug-Ins** in Live, enable **Use VST3 Plug-In System Folders** and click **Rescan**. In the browser, find **Pamplejuce Demo** under VST3, insert it on an audio track and play a clip. Toggle the device during playback, then save, close and reopen the test Set.

## Outstanding checks

- The Logic Pro AU host check remains outstanding. Strict `auval` passed locally.
- `pluginval` was missing from the local PATH. Local `pluginval` checks for VST3 and AU remain outstanding.
- Apple Clang 16.0.0 rejected `-fsanitize=realtime`. A compatible LLVM toolchain is needed for the later RealtimeSanitizer build.
- The earlier macOS CI run at `bbdb103` passed the build, tests, VST3 validation and AU validation. The push run at `93c1698` reported `startup_failure` with no jobs. [Green macOS run](https://github.com/thegdyne/time-looper/actions/runs/47893630522) · [Startup failure](https://github.com/thegdyne/time-looper/actions/runs/47900459501)
