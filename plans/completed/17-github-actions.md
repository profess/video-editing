# 17: The desktop tests on GitHub Actions

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | None: the user asked for the implementation directly |
| blocked_by | none |
| next_action | none |

**Done on 2026-12-25.** [Results](../results/17-github-actions.md): everything runs, nothing is excluded, 3.5 minutes with the caches. Two things differ from the first draft: Qt is cached even if a test fails, and two tests were changed: one relied on short waits, one shared a temporary file with another.

## 1. Problem

Nothing runs the desktop app's tests except us. A broken commit on `main`, or a test that needs a file somebody forgot to commit, shows up only when somebody notices. That happened on 2026-12-25: `main` had the timeline tests but not `cases/timeline/`, which they read.

**Only the desktop app matters here** (the user, 2026-12-25). The backend, frontend, compositor and renderer get no job.

**Done when** a change to the desktop app on `main` or in a pull request runs all its tests, they are green, and a test broken on purpose turns the run red.

## 2. Technical plan

One workflow with one job, `.github/workflows/desktop-tests.yml`. On an Apple Silicon Mac with macOS 26 it builds the CMake preset `app` and runs every GoogleTest suite, as we do by hand: 526 tests.

- **It costs nothing.** The repo is public, and GitHub's standard runners are [free for public repos](https://docs.github.com/en/billing/concepts/product-billing/github-actions). If the repo becomes private, macOS minutes cost money: look at this plan again then.
- **It needs no secrets.** No test uses the network, a model or a key. Pull requests from strangers can run it safely: it triggers on `pull_request`, never `pull_request_target`, and its token can only read.
- **It runs only when it can matter:** for changes in `desktop/` except its plans, and in the three folders outside it that the build or the tests read: `cases/`, `compositor/cases/` and `compositor/assets/` (the font).
- **The slow parts are cached:** the C++ libraries that vcpkg builds (61 MB) and Qt (1.4 GB unpacked). GitHub allows 10 GB per repo.

### The trial

On 2026-12-25 the job's commands ran on a Mac with 10 cores, from a fresh clone of `main` (`b23745d`, before plan 16 moved files):

| | Without any cache | With cached libraries |
|---|---|---|
| Get vcpkg | – | 23 s |
| Get Qt | – | 29 s, or from the cache |
| Configure, which builds the libraries | 173 s | 23 s |
| Build | 60 s | 55 s |
| Test | 37 s | 39 s |

All tests passed both times, and only `Window.DrawsNewPicturesWhilePlaying` was skipped: it needs a display. `actionlint` accepts the workflow.

That was before the first run on GitHub. The runner has 3 cores and 7 GB of memory, so expect it to take several times longer, most of all the first time.

The trial also found that **a shallow clone of vcpkg doesn't work:** `cmake` fails with `read-tree ... failed`. A clone with `--filter=blob:none` works.

## 3. Alternatives

| Idea | Why not |
|---|---|
| Only the 477 tests that don't need Qt (preset `debug`) | Leaves out the window, drawing and export. It is the fallback if the runner has no usable GPU (§4.2) |
| `macos-latest` | Changes its version without a commit of ours. `macos-26` has Apple clang 21, the version we use |
| `jurplel/install-qt-action` | One more third party with access to the job. One command from [desktop/AGENTS.md](../../AGENTS.md) does the same |
| Leave out all `*.md` files, not only the plans | The agent's system prompt is a `.md` file and part of the app |
| Cache the object files too | Risks stale builds. Look at it if the job takes longer than 15 minutes |
| clang-format and clang-tidy | Not asked for. A hook runs them while editing |
| Build the disk image | Not a test |

## 4. Detailed implementation

### 4.1 Step 1: the workflow

Create `.github/workflows/desktop-tests.yml` at the root of the repo, where GitHub looks for it. Actions are pinned to commits, because a tag can be moved.

```yaml
# The desktop app's tests (desktop/plans/completed/17-github-actions.md).
# Needs no secrets: no test uses the network or a real model.
name: Desktop tests

on:
  push:
    branches: [main]
    paths: &paths
      - desktop/**
      - "!desktop/plans/**"
      - cases/**
      - compositor/cases/**
      - compositor/assets/**
      - .github/workflows/desktop-tests.yml
  pull_request:
    paths: *paths
  workflow_dispatch:

permissions:
  contents: read

# A new push to a pull request stops the older run. Runs on main always finish.
concurrency:
  group: desktop-tests-${{ github.ref }}
  cancel-in-progress: ${{ github.event_name == 'pull_request' }}

jobs:
  tests:
    runs-on: macos-26
    timeout-minutes: 60
    defaults:
      run:
        working-directory: desktop
    env:
      QT_VERSION: 6.10.3
      VCPKG_BINARY_SOURCES: clear;files,${{ github.workspace }}/.vcpkg-cache,readwrite
    steps:
      - uses: actions/checkout@3d3c42e5aac5ba805825da76410c181273ba90b1 # v7.0.1
      - uses: astral-sh/setup-uv@36300bab3f61b84e19f32b6bd26b7897f3c7e951 # v10.4.2
        with:
          enable-cache: false
      - name: Set paths
        run: |
          mkdir -p "$GITHUB_WORKSPACE/.vcpkg-cache"
          echo "VCPKG_ROOT=$RUNNER_TEMP/vcpkg" >> "$GITHUB_ENV"
          echo "QT_ROOT=$RUNNER_TEMP/Qt/$QT_VERSION/macos" >> "$GITHUB_ENV"

      # vcpkg rebuilds the libraries for another compiler, so the compiler belongs in the key.
      - name: Get the compiler version
        id: compiler
        run: echo "version=$(clang --version | head -1 | tr -cd '[:alnum:].-')" >> "$GITHUB_OUTPUT"
      - uses: actions/cache/restore@55cc8345863c7cc4c66a329aec7e433d2d1c52a9 # v6.1.0
        id: libraries
        with:
          path: .vcpkg-cache
          key: vcpkg-${{ steps.compiler.outputs.version }}-${{ hashFiles('desktop/vcpkg.json', 'desktop/triplets/*') }}
      - uses: actions/cache/restore@55cc8345863c7cc4c66a329aec7e433d2d1c52a9 # v6.1.0
        id: qt
        with:
          path: ${{ runner.temp }}/Qt
          key: qt-${{ runner.os }}-${{ env.QT_VERSION }}

      # The commit that vcpkg.json names. A shallow clone is not enough: vcpkg reads its history.
      - name: Get vcpkg
        run: |
          git clone --filter=blob:none --no-checkout https://github.com/microsoft/vcpkg "$VCPKG_ROOT"
          git -C "$VCPKG_ROOT" checkout "$(jq -r '."builtin-baseline"' vcpkg.json)"
          "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
      - name: Get Qt
        if: steps.qt.outputs.cache-hit != 'true'
        run: >
          uvx --from aqtinstall==3.3.0 aqt install-qt mac desktop "$QT_VERSION" clang_64
          -O "$RUNNER_TEMP/Qt" -m qtshadertools

      # The caches are saved here and not at the end, so that a failing test doesn't cost them.
      - uses: actions/cache/save@55cc8345863c7cc4c66a329aec7e433d2d1c52a9 # v6.1.0
        if: steps.qt.outputs.cache-hit != 'true'
        with:
          path: ${{ runner.temp }}/Qt
          key: ${{ steps.qt.outputs.cache-primary-key }}

      - run: cmake --preset app
      - uses: actions/cache/save@55cc8345863c7cc4c66a329aec7e433d2d1c52a9 # v6.1.0
        if: steps.libraries.outputs.cache-hit != 'true'
        with:
          path: .vcpkg-cache
          key: ${{ steps.libraries.outputs.cache-primary-key }}
      - run: cmake --build --preset app
      - run: ctest --preset app -j3
```

Notes:

- The preset `app` sets `EDITOR_DEV_ENV`. Without a `.env` the app just has no key, and the tests use fakes.
- A few tests skip themselves on a machine without sound output.

### 4.2 Step 2: the first run

1. Push step 1 on a branch and open a pull request, so that `main` stays clean until it works. Ask the user before pushing.
2. **Never make the job green by skipping tests silently.** The runner is a virtual machine, so this may go wrong:

   | What happens | Do this |
   |---|---|
   | Drawing, export or window tests fail because there is no Metal device or no H.264 encoder | Exclude exactly those tests with `ctest -E`, with a comment that says why, and list them here. If most of the 49 tests that need Qt are affected, use the preset `debug` and drop Qt from the job |
   | A test runs into its time limit | Find what it waits for. Raise a limit only if the test is right and the machine just slow |
   | The job takes longer than 60 minutes | Raise `timeout-minutes`, because the first run builds all libraries. If it is still slow afterwards, see §3 on caching |
3. Run it once more ("Re-run all jobs"). The libraries and Qt must now come from the cache.
4. Prove that it catches errors: break one expected value on the branch, see the run turn red, and take that commit out again.
5. Merge when it is green.

### 4.3 Docs, in the same change

- [desktop/AGENTS.md](../../AGENTS.md), under Build and test: the workflow, and when it runs. **A build or test that reads a new folder outside `desktop/` must add it to `paths`.**
- The root `AGENTS.md`: `.github/workflows/` in the layout.
- `DECISIONS.md`: one entry with the next free number: 17-a and 17-b.
- [ideas.md](../ideas.md): I-3 is done.
- This file and [README.md](../README.md): tracking, the real times, and any excluded tests. Results go to `results/17-github-actions.md`; then this plan moves to `completed/`.

## 5. Decisions

| # | Topic | Decision | Status |
|---|---|---|---|
| 17-a | What runs | Only the desktop app's tests, all of them | the user, 2026-12-25 |
| 17-b | Red runs | They only inform. Making them required would also stop direct pushes to `main`, which we use, and block pull requests that don't touch the desktop app | proposed |

## 6. Risks

- **The virtual Mac may lack a GPU or a video encoder.** It has both today, but GitHub doesn't promise it.
- **Runner images change.** `macos-26` gets new Xcode versions. A new compiler rebuilds the libraries once, and may bring new warnings.
- **GitHub deletes caches that nobody used for 7 days.** The next run is then as slow as the first.
