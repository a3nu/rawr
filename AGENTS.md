# Agent Guidelines

Shared by every coding agent on this repository (Claude Code, Codex and others) and by human contributors.
`CLAUDE.md` only imports this file, so write rules here.

## Start here

1. Read [docs/handoff.md](docs/handoff.md): current state and open work.
2. `git fetch origin` and check what changed before you edit.
3. Before touching upstream code, read [docs/upstream.md](docs/upstream.md).

## What this project is

RAWR Frame is a still-photography Android camera app, a fork of RAWR. The owner shoots RAW.

- DNG image quality and correct DNG metadata come before speed. Performance trade-offs are opt-in.
- Video code is inherited from upstream and unsupported. Don't extend it.
- Frame's composition engine replaces upstream's aspect-ratio code. Don't bring upstream's back.
- The owner is new to GitHub: explain Git steps in plain words and give commands that can be copied.

## Map

| Path | Contents |
| --- | --- |
| `app/src/main/kotlin` | UI and app logic |
| `app/src/main/cpp` | Native engine; see [ARCHITECTURE.md](app/src/main/cpp/ARCHITECTURE.md) |
| `native/` | Processing modules; see [native/README.md](native/README.md) |
| `tests/` | Host tests; see [tests/README.md](tests/README.md) |
| `docs/` | Feature, build and release documentation |

## Build and check

```sh
./gradlew :app:testDebugUnitTest :app:assembleDebug      # needs JDK 17 and the Android SDK
cmake -S tests -B tmp/host-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build tmp/host-tests --parallel 4 -- -k 0
ctest --test-dir tmp/host-tests --output-on-failure
uv run --no-project tools/release/repository_hygiene.py
```

- Without an Android SDK (common in cloud containers), say so. The `Debug build` workflow builds pull requests.
- Host tests don't compile every native file, `MfsrCaptureJob.cpp` and `MfsrCaptureService.cpp` among them.
  A green host run is not a build.
- Some host tests fail in Linux cloud containers without any change; see [docs/handoff.md](docs/handoff.md).
  Compare against an unmodified checkout, and never skip or disable a test to get green.
- Report what was not built or not tested on a phone.

## Invariants

- Saved capture journals must stay readable after an update; see the traps in [docs/upstream.md](docs/upstream.md).
- DNG noise models are handed to the writer in normal-white units; the writer applies the stored data's scale.
- Never commit signing keys, passwords or build outputs.

## Working alongside other agents

- One agent per branch, named for the agent (`claude/…`, `codex/…`). Don't commit to another agent's branch.
- Don't push to `main`. Open a pull request, merge or publish a release only when the owner asks.
- A push to `main` publishes the public `debug` pre-release automatically.
- Before you finish, update [docs/handoff.md](docs/handoff.md), and [CHANGELOG.md](CHANGELOG.md) if users would
  notice the change. Keep the README for what the app does, not its history.
- A release also needs `versionName` and a higher `versionCode` in `app/build.gradle.kts`, and
  `docs/releases/v<version>.md`. The owner signs release APKs; see [docs/build.md](docs/build.md).

## General

- Use `uv` whenever Python or its libraries are needed.
- Keep temporary work in `./tmp`, not in the root or system `/tmp`.

## UI testing on device

- Drive the debug app with `scripts/ui`, not `uiautomator dump` + coordinates + screenshots.
  Debug builds publish every `testTag` as a resource-id; chain steps in one call:
  `scripts/ui seq "app" "tap capture_topbar_settings" "wait section:Image"`.
- Prefer `ui state` / `ui text <id>` over screenshots. `text:Foo` / `desc:Foo` selectors reach
  untagged controls and dialogs (popup windows get no resource-ids).
- `ui open <SettingsSection>` deep-links Settings; `ui audit` lists clickable nodes with no tag.
- The phone must be unlocked and awake; never enter credentials. End every run with `ui stop`.
- When adding a control, give it a `testTag` (see `CaptureTestTags`, `SettingsTestTags`).

## Git workflow

This describes the owner's own computer. Cloud agents have no `dev` branch: branch from `origin/main`, and
don't create or push a `dev` branch.

### Branches

- `origin/main` is the trunk. The remote squash-merges every PR, so `main` only
  ever gains one flattened commit per change.
- `dev` is a long-lived local archive branch. It must contain the complete
  development history — every granular commit, kept forever. It is never the
  source of a PR and is never used as the PR head.
- PR branches are disposable and always derived fresh from `origin/main`.

### PR branch rule

- A PR branch must contain exactly `origin/main` plus the commits for the work
  being proposed.
- It must never carry any of `dev`'s local commit history.
- If `origin/main` advances before the PR merges, the PR branch is rebased onto
  the new `origin/main`.

### Why the two histories coexist

- Because the remote is squash-only, `main` (squashed snapshots) and `dev`
  (granular commits) share no commits naturally.
- After each PR squash-merges, `origin/main` is folded into `dev` with
  `git merge -s ours` so `dev` records main's new commit while keeping its own
  detailed tree and history.

### The loop

1. Cut a clean PR branch from `origin/main`.
2. Put only the work commits on it (cherry-picked/rebased out of `dev` if that is
   where the work was authored).
3. Push and open the PR against `main`.
4. Squash merge on the remote.
5. Fetch and absorb the new `origin/main` into `dev`; keep `dev` as the permanent
   full-history archive.

### Commands

Open a PR:

```sh
git stash -u                       # keep uncommitted WIP out of the PR
git push -u origin <pr-branch>     # branch already based on origin/main
```

After the squash merge, sync and maintain `dev`:

```sh
git fetch origin
git switch main && git pull --ff-only
# Only if dev already has every change in the new main commit. `-s ours` takes none of main's files.
# If work was written elsewhere (a cloud agent, the web), use `git merge origin/main` instead.
git switch dev && git merge -s ours origin/main
git switch -
```
