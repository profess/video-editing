# 18: Only the Mac app, at the top of the repo

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | needs-retest |
| reviewed_revision | uncommitted, on `acb8dcb` |
| review_evidence | [Round 1](critiques/18-desktop-only-goldfish-round-1.md), 2026-12-25: pass with changes. All 12 findings are worked in and rehearsed; the changes have had no second review. |
| blocked_by | The user's word to push. The user started without a second goldfish round. |
| next_action | Push the tag and the branch, open the pull request, then close the plan (§4.8). [Results](results/18-desktop-only.md). |

## 1. Problem

The repo holds two products. The web app (`backend/`, `frontend/`, `compositor/`, `renderer/`) came first; `desktop/` is a native Mac app that does what the web app did. From now on we only want the Mac app (the user, 2026-12-25). The web app is about 45,000 lines, with its own plans, that nobody develops, and the root `AGENTS.md` still tells every new session that we are building a web app.

`desktop/` can't simply stay behind alone. Four things in it depend on the rest:

| What `desktop/` uses | Where it is | Used by |
|---|---|---|
| The case tables of operations and timeline | `cases/` | the tests |
| The case tables of the planner | `compositor/cases/` | the tests |
| The font and its licence | `compositor/assets/` | the build |
| The evaluations of the agent, with real models | `backend/scripts/`, which import 60 files of the backend | plans 14 and 15 |

The last one is easy to miss: nothing breaks at build time, but without it we can no longer measure whether a change makes the agent better or worse.

**Done when**
- the Mac app is at the top of the repo, with its tests, its evaluations and its plans, and nothing of the web app is left, its plans included;
- it builds, passes the same tests and can be packaged from there, on this Mac and on GitHub;
- the evaluations send the agent exactly what they send today;
- the web app and its plans can still be found, complete, under a git tag;
- a new session that reads the root `AGENTS.md` learns about the Mac app only.

**Not included:** any change in what the app does; redesigning plan 10 for the Mac app; renaming the repo, the workflow or the CMake project; deleting local data (§4.9).

## 2. Technical plan

1. **Tag** the last commit with the web app as `web-final`.
2. **Move** the case tables and the font into `desktop/`.
3. **Copy** the evaluations to `evals/`, cut down to what they need: about 2,350 lines instead of 6,600, with two Python packages (pydantic, pydantic-settings) instead of eleven.
4. **Delete** the web app and its plans.
5. **Move everything in `desktop/` to the top.**
6. **Correct the documents.**

Steps 2 to 6 are one commit each, in one pull request. After step 3 nothing in `desktop/` needs the web app, so step 4 is only deleting. Step 5 comes after it, because `scripts/` exists in both places until then.

### What stays, what goes

| Path today | What happens |
|---|---|
| `desktop/src/`, `tests/`, `schemas/`, `scripts/`, `packaging/`, `triplets/`, `.vscode/`, the CMake, vcpkg and clang files | to the top, same names |
| `desktop/plans/` | becomes `plans/` |
| the web app's `plans/` (01 to 09, 11, results, open decisions) | deleted. Two things survive: the tracking convention in its `README.md`, and five open questions that also concern the Mac app, which go to `capability-roadmap.md` |
| `desktop/AGENTS.md` | joins the root `AGENTS.md` |
| `cases/`, `compositor/cases/` | to `tests/cases/` |
| `compositor/assets/` | to `src/engine/drawing/fonts/` |
| 11 files of `backend/` | copied, shortened, to `evals/` |
| `DEMO.md`, `.env.example` | stay, rewritten for the Mac app |
| `DECISIONS.md` | stays whole, with one new entry. The Mac app's decisions are in the same log and refer to older ones |
| `.claude/`, `.github/`, `.gitignore`, `CLAUDE.md` | stay, with new paths |
| `backend/`, `frontend/`, `compositor/`, `renderer/`, `spikes/`, today's `scripts/` | deleted. Today's `scripts/` only generates TypeScript types |
| `package.json`, `package-lock.json`, `docker-compose.yml`, `.dockerignore`, `.gitlab-ci.yml` | deleted |
| `proposal.md` | deleted: it describes the web app of 2026-12-04 |
| `.env`, `data/` | not in git. **Never touched by this plan** |

### Paths in old documents

Finished plans, reviews, results and `DECISIONS.md` are history: their text keeps the old paths, and `plans/AGENTS.md` says how to read them. Only their **links** are corrected, so that each still leads to its file, or to the tag on GitHub if the file is gone (all links to the web app's plans). Everything else says the new paths.

### The app becomes the reference

Until now the web app said what is right: `tests/fixtures/` was exported from it. After this plan nobody can export again. The files stay as they are and keep guarding the agreed behaviour. The new rule, in `tests/AGENTS.md`: never write the app's own output into a fixture or a case; work out a changed value by hand from the plan that asks for the change.

### The trial

All six steps ran in a clone of this repo on 2026-12-25, at `acb8dcb`, with the files in [18-desktop-only/](18-desktop-only/). In the result:

- it builds without compiler warnings, and `ctest --preset app` runs 527 tests: none failed, one skipped (it needs a display), as before;
- the package is made, with the font's licence in it; its repaired check refuses a development build;
- the lint hook formats a file, and clang-tidy reports findings in headers again;
- old and new evaluations gave a stand-in for `editor-cli` the same 29 requests, byte for byte, with the same settings, and judged its answers the same;
- the fixtures of the evaluations can be made without Docker;
- `check` finds nothing left. The change against the tag: 907 files, about 1,160 lines added, 51,700 removed.

After the goldfish review the six steps ran once more with its corrections, with a file in `desktop/build/package/` that had to survive: it did, git left it alone, and the build and the 527 tests passed again. `finish` (§4.8) was tried too.

Not tried: the evaluations with the real model, and the workflow on GitHub. §4.6 and §4.8 do that.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Leave the web app where it is, unused | Every session reads it, searches hit it, and the root guide has to explain two products |
| Move it to `legacy/` | The same, one folder deeper |
| Keep the app in `desktop/` | Two guides and two plan folders for one product. The user chose the top (18-b) |
| A new repo with only the Mac app | Loses the pull requests and the links in plans and decisions |
| Rewrite git history without the web app | Breaks every clone and every commit named in a plan, to save a few MB |
| Drop the evaluations | Plans 14 and 15 can't be judged without them |
| Rewrite the evaluations in C++ | Work without a gain: they start a command and compare JSON |
| Keep the parts of `backend/` they import | A second implementation of the agent and of all operations, kept alive only for imports |
| Keep the web app's plans | The first draft did. The user decided against it (18-c): readers would have to tell two sets of plans apart, and the tag has them |
| Correct the paths in old plans too | Hundreds of changes in documents that describe a moment in the past |

## 4. Detailed implementation

All commands run from the **repo root**, in the worktree `~/Desktop/Coding/video-editing/desktop`. (That folder's name has nothing to do with `desktop/` in the repo, and stays.) The files of this plan are in [18-desktop-only/](18-desktop-only/):

| File | What it is |
|---|---|
| `edits.py` | makes the changes of steps 2, 5 and 6, and checks the result |
| `evals.patch` | the whole of `evals/`, as copies of the old files with their changes |
| `cases-agents.txt` | the new `tests/cases/AGENTS.md`, with the case format that `backend/tests/support/cases.py` documents today |
| `root-agents.txt` | the new root `AGENTS.md` up to "Development workflow"; the rest stays |
| `plans-agents.txt` | the new `plans/AGENTS.md` |
| `demo.txt` | the new `DEMO.md` |
| `decision.txt` | the new entry in `DECISIONS.md` |

`edits.py` looks for exact texts. If one isn't there exactly once, it names it and stops before it changes any text. Then the file has changed since this plan: read it, correct the script, `git reset --hard` to the last step's commit, and run the part again. **Only do that with a clean tree before the step**, which §4.1 makes sure of.

### 4.1 Before starting

Stop and ask if one of these isn't so:

1. This plan and its folder are committed and on `origin/main`. If not, ask the user to have them pushed: step 1 needs it. Ask in the same question whether the tag may be pushed (§4.2).
2. `git status --short` is empty, and no other session works in this checkout (`ListAgents`, or ask the user). Step 5 moves every file. Changes that aren't part of this plan belong to the user or another session: ask, and neither commit nor discard them.
3. `git fetch origin && git log --oneline HEAD..origin/main` is empty; else merge `main` first.
4. Nothing the plan copies or replaces as a whole has changed since the trial. This prints nothing:
   ```
   git diff --stat acb8dcb -- backend cases compositor \
     AGENTS.md DEMO.md plans/AGENTS.md desktop/AGENTS.md desktop/plans/AGENTS.md
   ```
   If it prints something: changes in the first three go into `evals/` or `desktop/tests/cases/` by hand after step 3; changes in the guides go into `root-agents.txt`, `plans-agents.txt` or `demo.txt` now, in a commit of their own.
5. No evaluation is running, and no build.
6. The tests pass (`cd desktop && cmake --preset app && cmake --build --preset app && ctest --preset app -j5`, then `cd ..`). Note the number of tests: it must be the same at the end. `VCPKG_ROOT` and `QT_ROOT` must be set (`desktop/AGENTS.md`, "Build and test").

Then make a branch: `git switch -c user/mseelige/desktop-only`.

`$P` in the commands below is `desktop/plans/18-desktop-only` up to step 4 and `plans/18-desktop-only` from then on. Set it again in every new shell.

### 4.2 Step 1: the tag

```
git tag -a web-final -m "The last commit with the web app (plan 18)" origin/main
git push origin web-final
git ls-remote --tags origin web-final     # must print it
```

It is a commit of `main`, so that no rebase or squash can lose it. Corrected links lead to this tag: don't go on before it is on GitHub. Never move or delete it.

### 4.3 Step 2: move what the build and the tests read

```
P=desktop/plans/18-desktop-only
mkdir -p desktop/tests/cases desktop/src/engine/drawing/fonts
git mv cases/operations cases/timeline cases/CLAUDE.md desktop/tests/cases/
git mv compositor/cases desktop/tests/cases/planner
git mv compositor/assets/DejaVuSans.ttf compositor/assets/DejaVu-LICENSE desktop/src/engine/drawing/fonts/
cp $P/cases-agents.txt desktop/tests/cases/AGENTS.md
python3 $P/edits.py inputs
git add -A
```

What `inputs` changes:
- `CMakeLists.txt`: the font and the three case folders. `COMPOSITOR_CASES_DIR` becomes `PLANNER_CASES_DIR`. The font keeps its name inside the app, `:/engine/fonts/DejaVuSans.ttf`.
- Three tests: the new name, and comments.
- `package_app.sh`: the font's licence goes into the app. Its terms ask for that, and it was missing.
- `desktop-tests.yml`: the paths outside `desktop/` go.

Configure, build and test as in §4.1. Commit: `Plan 18, step 2: cases and font move into desktop/`. From here on the web app no longer works on this branch; it does at the tag.

### 4.4 Step 3: the evaluations

```
git apply --index $P/evals.patch
```

`backend/` stays as it is until step 4. The new files:

| In `evals/` | From, in `backend/` | Changed |
|---|---|---|
| `eval_agent.py`, `eval_footage.py` | `scripts/` | judge only this app: no `--desktop`, no analyzers in Python, no `-desktop` in the names of reports |
| `desktop_agent.py` | `scripts/` | has the result types itself instead of the backend's |
| `make_eval_fixtures.py` | `scripts/` | says how to run it without Docker |
| `support/document.py`, `types.py`, `notation.py` | `app/domain/` | imports |
| `support/footage.py` | `app/domain/` | only the types of the index |
| `support/probe.py` | `app/media/` | its own exception |
| `support/revise_prompt.py` | `app/agent/revise_context.py` | – |
| `support/dsl.py` | `tests/support/` | without the parts only unit tests used |
| `support/settings.py` | new, after `app/config.py` | only the settings used here |
| `pyproject.toml`, `uv.lock`, `AGENTS.md`, `CLAUDE.md` | new | |

They are written for the layout after step 5: they look for `build/debug/editor-cli`, `.env` and `data/eval/` from the repo root, and write reports to `plans/results/`. The fixtures, cached indexes and saved runs in `data/eval/` stay valid.

**Check:**

```
uv sync --project evals
uv run --project evals ruff check evals && uv run --project evals ruff format --check evals
uv run --project evals mypy --config-file evals/pyproject.toml -p evals
```

They run for the first time in §4.6. Commit: `Plan 18, step 3: the evaluations move to evals/`.

### 4.5 Step 4: delete the web app

First show that nothing uses it any more. This may print only comments and lines of `AGENTS.md` files, which step 6 changes:

```
git grep -nE '(^|[^a-z/])(\.\./)*(backend|frontend|compositor|renderer)/|\.\./cases/' -- desktop evals .github .claude ':!desktop/plans' ':!desktop/tests/fixtures'
```

Then:

```
git rm -rq backend cases compositor frontend renderer scripts spikes \
  .dockerignore .gitlab-ci.yml docker-compose.yml package.json package-lock.json proposal.md \
  plans/completed plans/results plans/0*.md plans/open-decisions.md
git ls-files | cut -d/ -f1 | sort -u
```

The second command must print exactly: `.claude .env.example .github .gitignore AGENTS.md CLAUDE.md DECISIONS.md DEMO.md desktop evals plans`. In `plans/` only `AGENTS.md`, `CLAUDE.md` and `README.md` are left: step 5 still reads the tracking convention from them. **Don't delete them by hand.** `desktop/plans/` isn't touched here.

`git rm` leaves files that git ignores, such as `node_modules/` and `backend/.venv/`. They can be made again, so remove them, but **look first**:

```
git clean -ndX -- backend frontend compositor renderer spikes scripts node_modules     # only shows
git clean -fdX -- backend frontend compositor renderer spikes scripts node_modules
```

Then remove the empty folders that are left: `find backend cases compositor frontend renderer spikes scripts -type d -empty -delete 2>/dev/null`.

The list may hold only environments, caches, build output and `node_modules`. **Never run `git clean` without these paths:** `.env`, `data/` and `desktop/build/` are ignored files too.

Commit: `Plan 18, step 4: remove the web app and its plans (tag web-final)`.

### 4.6 Step 5: everything moves to the top

```
python3 $P/edits.py hoist
P=plans/18-desktop-only
git check-ignore desktop/build                 # must print it, before the next line
git add -A
git diff --cached --name-only --diff-filter=AM -- desktop    # must print nothing
rm -rf desktop/plans/18-desktop-only/.ruff_cache
find desktop -type d -empty -not -path 'desktop/build/*' -delete
ls -A desktop                                  # only build/ is left
```

**`desktop/build/` must stay ignored.** It has 4 GB and may hold the packaged app the user opens. If git had it in the index, a `git reset --hard` would delete it. `hoist` therefore adds `/desktop/build/` to `.gitignore`.

What `hoist` does:
- Moves every tracked file of `desktop/` with `git mv`, and corrects every relative link in every Markdown file. It stops before it moves anything if a name is taken at the top.
- Makes one file of each pair with the same name: the root `AGENTS.md` (`root-agents.txt`, then the old part from "Development workflow"), `plans/AGENTS.md` (`plans-agents.txt`), and `plans/README.md` (the app's index, then the tracking convention).
- Corrects the places where the depth of the folder counted: the prompt and `.env` in `CMakeLists.txt`; `.env` in `package_app.sh`, which checks that no key is in the app; the folder in the lint hook; `HeaderFilterRegex` in `.clang-tidy`, which looked for a folder named `desktop`; `/build/` in `.gitignore`; the working folder and paths of the workflow.
- Repairs a check in `package_app.sh`. It should refuse an app that was built to read this Mac's `.env`, but it never could: it looked for the path as plain text, and Qt stores it as UTF-16. It now looks at the build's `EDITOR_DEV_ENV`. The check for the key itself always worked.
- Takes `desktop/` off the paths in running text, except in the history (§2).

The workflow now runs for every change except to `plans/`, `evals/`, `.claude/` and Markdown files at the top. Markdown inside `src/` counts, because the agent's prompt is one.

**`desktop/build/` can't move along:** CMake stores absolute paths. Build again; with the cached libraries that takes about a minute:

```
cmake --preset app && cmake --build --preset app && ctest --preset app -j5
cmake --preset debug && cmake --build --preset debug
```

**Check**
1. The same number of tests as in §4.1, none failed, no compiler warnings (`warning:` with a `.cpp` or `.hpp` file and a line). CMake's note about `FindWrapOpenGL` and the linker's `ignoring duplicate libraries` were there before.
2. The dev build reads the right `.env`: `grep -c "$PWD/.env" build/app/compile_commands.json` prints at least 1. (Searching the app itself finds nothing: UTF-16.)
3. The hook works: `echo "{\"tool_input\":{\"file_path\":\"$PWD/src/planner/scene.cpp\"}}" | .claude/hooks/cpp-lint.sh; echo $?` prints 0, and `git status` shows no change.
4. In a fresh clone, so that no leftover file helps:
   ```
   git commit -qm "Plan 18, step 5: the app moves to the top of the repo"
   git clone -q . /tmp/desktop-only && cd /tmp/desktop-only
   cmake --preset app && cmake --build --preset app && ctest --preset app -j5
   scripts/package_app.sh        # licenses/dejavu.txt is in the app it makes
   cd - && rm -rf /tmp/desktop-only
   ```
5. The evaluations run (about 14 runs with the real model):
   ```
   uv run --project evals python -m evals.eval_agent --runs 1 --model gemma4-12b
   uv run --project evals python -m evals.eval_footage --runs 1 --model gemma4-12b --cases F1,F6
   ```
   This shows that the parts work together, not how good the agent is: a failed case is no reason to stop, an exception is. Delete the two reports they write to `plans/results/`. Without a key, network or fixtures, write in the results that this wasn't checked.

If a check fails, fix it and amend the commit.

**The old `desktop/build/`** (4 GB) may hold the packaged app that the user opens, `desktop/build/package/Video Editor.app`. Delete the rest of it, and leave `package/` until the user has a new one (§4.9): `find desktop/build -mindepth 1 -maxdepth 1 ! -name package -exec rm -rf {} +`.

### 4.7 Step 6: the documents

```
python3 $P/edits.py docs
git add -A && python3 $P/edits.py check       # must print: nothing left
```

What `docs` does:
- Writes the new `DEMO.md` and `.env.example`, and corrects the guides and comments that name files of the web app. Comments like "as in the web app" stay: they say why something is so, and the root `AGENTS.md` says which version is meant.
- Adds D-022 to `DECISIONS.md`. It stops if that number is taken.
- Marks plans 10, 13 and 15 (long videos) and the foundations in `capability-roadmap.md` with what changed for them. Plan 10 builds on phases B to E of the web app's plan 07, which is then only at the tag; its link leads there.
- Adds the open questions B2, B3, B7, D7 and D8 to `capability-roadmap.md`. It reads them from the tag. The others were decided, or concerned only the web app.

`check` looks for broken links everywhere, and for old paths outside the history.

By hand:
1. `plans/results/18-desktop-only.md`: what was done, the numbers of the checks, what wasn't checked. Link it in `plans/README.md`.
2. The tracking of this plan, and its row in `plans/README.md`.
3. Read the new root `AGENTS.md`, `plans/README.md` and `tests/AGENTS.md` once from top to bottom: do they describe the repo as it is?

Run `check` again. Commit: `Plan 18, step 6: documents describe only the Mac app`.

### 4.8 Merge

Push the branch and open a pull request to `main` when the user says so. The workflow must be green. The first run may take long, if its caches don't fit any more. Merge **with a merge commit**, not a squash: git then still follows the files through both moves.

**Before the merge**, when the workflow is green, one more commit on the same branch closes the plan. Write the run's result into the results, set the plan's tracking to `completed`, then:

```
python3 $P/edits.py finish       # must print: nothing left
git add -A && git commit -m "Plan 18: move to completed"
```

`finish` moves this plan to `plans/completed/`, corrects the links to it, and deletes `plans/18-desktop-only/`, itself included: it has done its work and stays in git's history. This commit changes only `plans/` and `DECISIONS.md`, so the workflow's result still counts.

**To go back:** before the merge, drop the branch. After it, `git revert -m 1 <merge commit>`. Single files of the web app: `git restore --source web-final -- <path>`.

### 4.9 For the user

Tell the user these; nobody else does them:

- **The app is somewhere else now:** `build/app/editor.app` instead of `desktop/build/app/editor.app`. The packaged app is still the old one until `scripts/package_app.sh` runs again; then macOS may ask once more for access to the key in the Keychain. After that `desktop/` can be deleted, and the line `/desktop/build/` in `.gitignore`.
- **Sessions and editors** that had `desktop/` open must be started again at the repo root.
- **Other checkouts.** `../final-project-arthakar-mseelige` and `../cases-json` are worktrees of the same repo. Pulling `main` in the first one removes the web app there too. To run the old app: `git worktree add ../web web-final`.
- **Docker.** The web app's containers and volumes stay on this Mac. The volume of MySQL holds the projects made in the web app; the Mac app can't open those from there. Delete them only when sure that none is needed.
- **`data/`** (405 MB). `data/eval/` is still used. `data/demo/` holds the clips for the demo. `data/media/`, `data/exports/`, `data/e2e/`, `data/spike/` and `data/tmp/` belonged to the web app.

## 5. Decisions

Decided by the user on 2026-12-25.

| # | Question | Decision | Why |
|---|---|---|---|
| 18-a | The evaluations | stay, as a small Python package in `evals/` | The only way to measure the agent. Python never ships with the app |
| 18-b | Does `desktop/` move to the top of the repo? | yes, in this plan | One product needs no folder of its own. The first draft recommended doing it later, because every path changes; now they change once |
| 18-c | The web app's plans | removed; `DECISIONS.md` stays | "Just use the new desktop ones, and remove the old ones." This is an exception to "specs are kept forever" (root `AGENTS.md`): the tag keeps them |
| 18-d | How the web app is kept | the tag `web-final` in this repo | Complete, costs nothing. A second repo would have to be looked after |

## 6. Risks

- **Unmerged work gets lost or hard to merge.** On 2026-12-25 no branch on either remote had commits that `main` lacks. Work that starts before the merge should wait for it: git follows moved files, but new files in `desktop/` would land in the wrong place.
- **The reasons behind old rules are harder to find.** The Mac app copied its document, its operations and its agent from the web app, and the plans that explain them are only at the tag. `DECISIONS.md` keeps the reasons in short. The links need GitHub; without it, `git show web-final:plans/completed/<name>`.
- **Plan 10 loses its base.** It must be designed again for C++ anyway, and now has to take what it needs from plan 07 at the tag.
- **A path was missed.** The checks of §4.6 cover the build, the tests, the package, the hook and the evaluations; `check` covers the documents. Not covered before the merge: scripts run only by hand (`make_icon.sh`, `measure_playback.sh`, `make_playback_clips.sh`). They find their folder from their own place, so the move doesn't change them.
- **The Python document model and the C++ one drift apart.** The evaluations load every result with it, so a renamed or newly required field fails at once. A new field with a default is silently ignored until somebody adds it.
- **A change in the evaluations hides behind the move.** The trial compared the requests; §4.1 point 4 catches later changes.
- **Bugs copied from the web app are now "right".** That was already so; the rule for changed values (§2) at least makes each change deliberate.
