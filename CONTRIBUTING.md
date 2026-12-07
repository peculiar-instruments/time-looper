# Working together

How `stevebriggs-tech` and `thegdyne` work on this repo, and how their coding agents (Codex for `stevebriggs-tech`, Claude Code for `thegdyne`) hand work to each other. **GitHub is the shared memory.** Anything said only in a chat with an agent is lost to the other person, so if it matters, it goes in an issue, a PR or the spec.

Agents: `AGENTS.md` and `CLAUDE.md` point here. Follow this file as well as the build rules there.

## Who

| GitHub | Role | Agent | Tests in |
|---|---|---|---|
| `stevebriggs-tech` | Lead developer | Codex, Intel iMac | Ableton Live (VST3) |
| `thegdyne` | Repo owner, reviewer | Claude Code | Logic Pro (AU) |

## Where things go

| Kind of thing | Goes in |
|---|---|
| A task (one milestone step, a bug) | An issue, using the **Task** template |
| A question one of us has to decide | An issue, using the **Decision** template, labelled `decision` |
| A code, spec or process change | A pull request linked to its issue |
| What the plugin should do | `docs/SPEC.md`, changed by PR |
| Sound feedback | A comment on the issue or PR with a reference WAV attached (zip it if GitHub refuses the file), plus the settings and host used. Not adjectives |
| Where a piece of work got to | A handoff comment on its PR or issue (below) |

The spec's milestones are the plan. Break each milestone into Task issues when you start it; no separate plan doc.

## Who decides

| Area | Decides |
|---|---|
| Plugin name, look, which MOOD-style behaviours matter, how it sounds | `stevebriggs-tech` |
| Merges to `main`, `.github/workflows/`, licence, repo settings | `thegdyne` |
| Fixed identifiers (codes, bundle ID, parameter ids) | Both, once, in milestone 1. Never changed after |
| Anything else | Whoever is doing the work; flag it in the PR if it's a judgement call |

## Flagging the other person

Add a label, and say in one line what you need:

- `needs-stevebriggs-tech`: waiting on `stevebriggs-tech` (a decision, a listen in Live, a review)
- `needs-thegdyne`: waiting on `thegdyne` (a review, a Logic test, a settings change)

Remove the label once answered. These labels are the inbox: each of us (or our agent) starts a session by checking issues and PRs carrying our label.

## Branches and pull requests

1. One short branch per task off `main`, named for the issue, e.g. `12-delay-feedback`.
2. Open the PR as a **draft** early. Mark it ready when it builds, tests pass and you've tried it in your host. To try a CI build of the PR on a Mac, run `scripts/install-ci-build.sh <PR number>` ([docs/testing-ci-builds.md](docs/testing-ci-builds.md)).
3. The PR description says: which issue it closes (`Closes #12`), what changed, how it was tested (unit tests, render report, Live or Logic, and which version), and anything the reviewer should listen for.
4. `main` needs a green `macOS` check and one approval. The other person reviews; the author merges once approved.
5. Changes to `.github/workflows/` are called out in the PR description and need review from `thegdyne`.
6. Never commit firmware dumps, MOOD or Chase Bliss names or artwork, or large WAVs (`refs/` is for small ones; link big ones).

## Handoffs

When you or your agent stop partway through something, leave a comment on the PR (or the issue if there's no PR yet) so the other person's agent can carry on from it alone:

```
**Handoff**
Done: ...
Next: ...
Open questions: ... (add needs-stevebriggs-tech / needs-thegdyne if one of us must answer)
How to test: ...
```

## Rules for agents (Codex and Claude Code)

- Before starting, read the issue and every comment on it and its PR, including review comments and the latest handoff.
- Work only on the issue you were given. If you find other work, open a new issue instead of widening the PR.
- Reference the issue number in branch names, commits and the PR.
- Leave a handoff comment when the session ends with work unfinished.
- Do not merge, approve, force-push to someone else's branch, change repo settings or edit `.github/workflows/` unless your person asked for it in so many words.
- Ask questions in the issue or PR, not only in your chat, and add the right `needs-*` label.
- Keep spec changes in their own PR, separate from code.
