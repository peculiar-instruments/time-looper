# Trying a CI build on a Mac

Every green build of `main` and of each PR uploads a macOS zip with the AU and VST3. One command downloads it, installs both, clears the quarantine flag and runs `auval` on the AU. Run it again whenever you want a newer build: it always starts from a fresh temp folder and replaces the previous install.

You need macOS and the [GitHub CLI](https://cli.github.com), signed in (`brew install gh`, then `gh auth login`). From a clone of this repo:

```sh
scripts/install-ci-build.sh               # newest green build of main
scripts/install-ci-build.sh 12            # newest green build of PR #12
scripts/install-ci-build.sh some-branch   # newest green build of a branch
scripts/install-ci-build.sh 47899336180   # one specific workflow run (id from the Actions URL)
```

Without a clone, pipe it straight from GitHub (add `-s -- 12` after `bash` to pass an argument):

```sh
curl -fsSL https://raw.githubusercontent.com/thegdyne/time-looper/main/scripts/install-ci-build.sh | bash
```

It installs to `~/Library/Audio/Plug-Ins/Components` (AU, for Logic) and `~/Library/Audio/Plug-Ins/VST3` (for Live). It reads the AU's type, subtype and manufacturer codes from the build itself, so it keeps working after the plugin is renamed. It prints `PASS` and exits 0 only if `auval` succeeds; on any failure it exits non-zero and keeps the downloaded files and `auval` log, printing where they are.

Then:

- **Logic**: quit and reopen Logic (or rescan in Plug-in Manager), insert the plugin on a track with audio, check it passes audio and bypasses, save, reopen the project.
- **Live**: rescan plugins (Settings > Plug-Ins), then the same checks.

Notes:

- PRs that only change docs don't build, so there's nothing to install for them; the script says so.
- CI artifacts expire after 90 days.
- After the plugin is renamed, the old `Pamplejuce Demo` bundles stay in the plug-in folders until you delete them.
