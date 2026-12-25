# Goldfish test of plan 18, round 1

| Field | Value |
|---|---|
| Plan | [18-desktop-only](../completed/18-desktop-only.md) |
| Date | 2026-12-25 |
| Reviewed revision | uncommitted, on `acb8dcb` |
| Scope | the whole plan and its scripts |
| Reviewer | a fresh subagent without the discussion; it ran all six steps in a scratch clone |
| Verdict | **pass with changes**: 1 blocker, 2 major, 9 minor |
| Resolution | all 12 worked in on 2026-12-25, and all steps rehearsed again. Finding 1: `/desktop/build/` stays ignored, with two checks before anything is committed. Finding 6: a new part `finish` closes the plan before the merge |

The report follows as the reviewer wrote it.

**Verdict: pass with changes.** All six steps ran in my scratch clone without any repair, and the results match the spec's claims. In the real checkout, however, step 5 stages 4 GB of build output and puts the user's packaged app at risk (finding 1). The trial ran in a clone and couldn't show this. Fix finding 1 before starting; the rest are small text changes.

## 1. Comprehension

1. The repo goes from two products to one, the Mac app, at the top of the repo.
2. Before starting: the plan is on `origin/main`, the tree is clean, no other session or build is running, and the tests pass with their number noted. Then make a branch.
3. Step 1 tags `origin/main` as `web-final` and pushes the tag. It comes first because corrected links and `edits.py` read from it, and it is the only complete copy of the web app.
4. Step 2 moves the case tables and the font into `desktop/`, so the build reads nothing outside it.
5. Step 3 copies the evaluations, cut down, to `evals/`. They don't run until step 5, because they expect the final layout.
6. Step 4 deletes the web app and its plans, which is now only deleting. It keeps three files of `plans/`, because step 5 reads the tracking convention from them.
7. Step 5 moves `desktop/*` to the top. It comes after step 4 because `scripts/` exists in both places until then. It merges the paired guides, corrects paths that depend on folder depth, and is followed by build, test, package and evaluation checks.
8. Step 6 corrects the documents, adds D-022, saves five open questions, runs `check`, and writes the results.
9. Steps 2 to 6 are one commit each in one pull request, merged with a merge commit so git can follow the files.
10. Must not be touched: `.env`, `data/`, the tag once made, the text of finished plans and `DECISIONS.md` (only links change), and the expected values in fixtures. `desktop/build/package/` stays until the user has a new package. Never run `git clean` without the listed paths.

## 2. Findings

### Blocker

**1. After `hoist`, git no longer ignores `desktop/build/`, so `git add -A` stages 4 GB, including the user's packaged app.**
- **Where:** §4.6, first command block; `HOIST[".gitignore"]` in `edits.py`.
- **Cause:** the script replaces `desktop/build/` with `/build/`, which doesn't match the old folder. The next command is `git add -A`.
- **Evidence:** I put dummy files in `desktop/build/` in a clone and ran `hoist` and `git add -A`. The result was `A desktop/build/app/o.o` and `A desktop/build/package/Video Editor.app/bin`. The real folder is 4.0 GB and holds `Video Editor.app` and `Video Editor.dmg`.
- **Data loss:** §4 tells the implementer to recover with `git reset --hard`. In a small test repo, that deleted files staged this way from the disk. If they were committed, switching to another branch would remove them too.
- **It also hits later steps:** §4.6 keeps `package/`, so step 6's `git add -A` would stage it again.
- **Fix:** change the replacement to `/build/\n/desktop/build/\n`. I checked that `check` still prints `nothing left` with that line. Say in §4.9 that the line goes when the user deletes `desktop/`. After `git add -A`, add a stop condition: `git diff --cached --name-only -- desktop/build` lists nothing.

### Major

**2. `capability-roadmap.md`, a living document, still tells the reader to build the web architecture first.**
- **Where:** §4.7. `docs` only appends the open questions to this file, and `check` skips everything in `plans/` except the README.
- **Evidence:** after step 6, "Foundations (do these first)" still lists "One TypeScript compositor … in a `renderer/` service on headless Chromium" (line 116). The top of the file says these foundations come first. This contradicts "a new session … learns about the Mac app only".
- **Fix:** add a note like plan 10's to `DOCS`. Mark which phase A items the Mac app already has, and drop item 2.

**3. Text replaced as a whole can silently lose later changes.**
- **Where:** §4.1 point 4 and §4.7 point 3.
- **Evidence:** `root-agents.txt`, `plans-agents.txt` and `demo.txt` overwrite whole texts, without the "exactly once" protection. §4.1 checks only `backend cases compositor`, and §4.7 checks only `desktop/AGENTS.md`. A rule added to the top half of the root `AGENTS.md`, to `plans/AGENTS.md`, `desktop/plans/AGENTS.md` or `DEMO.md` would disappear unnoticed.
- **Fix:** move the check to §4.1: `git diff --stat acb8dcb -- AGENTS.md DEMO.md plans/AGENTS.md desktop/AGENTS.md desktop/plans/AGENTS.md backend cases compositor` must print nothing.

### Minor

**4. The root `AGENTS.md` still names a deleted file.** "Specs still in progress, … trackers, and `open-decisions.md` stay in `plans/`" (line 160 of the result). `check` skips this file. Fix: add the replacement to `DOCS["AGENTS.md"]`, pointing to the open questions in `capability-roadmap.md`.

**5. Some guides and active plans still treat the web app as present.** `check` misses all of these:
- `src/operations/AGENTS.md:34`: "in the same order as the Python operation; the shared cases check it".
- `src/document/AGENTS.md:12` and `tests/AGENTS.md:10`: "shared cases".
- `plans/13-desktop-app.md:625`: "until the web app is retired"; lines 70 and 485 name `compositor/cases`.
- `plans/15-long-videos.md:74` lists the web app under "What stays as it is". Line 342 keeps the "shared operation registry" the web app's, a design limit that no longer applies. Line 459 names `backend/scripts/`. The added note covers only the evaluations.
- `tests/cases/operations/make_room.json:2`: "The frontend implements the same rows in …geometry.test.ts".

Fix: add these to `DOCS`, and give plan 13 a one-line note too.

**6. The work after the merge breaks links, with no tool left to find them.**
- **Where:** §4.8. Moving the plan and deleting its folder breaks the links in `DECISIONS.md` (D-022) and `plans/README.md`, and the plan's own links to `18-desktop-only/`. The deleted folder contains `check`.
- **Fix:** list these links, run `check` after the move but before deleting the folder, and say whether this is a second pull request.

**7. `ls -A desktop # only build/ is left` won't match in the real checkout.** An ignored `.ruff_cache/` lies in `desktop/plans/18-desktop-only/`, so `plans/` remains as well (inferred from the ignored-files list; my clone had no cache). Fix: delete that cache before starting.

**8. The `find` command prints an error.** `find desktop compositor cases …` gave `cases: No such file or directory`, because git already removed the folder. It is harmless. The same command also walks `desktop/build/`; use `-not -path 'desktop/build/*'`, or name only the folders that can remain.

**9. Reasoning about the agent's model is only at the tag.** `backend/AGENTS.md` lines 256–261 say why `qwen3-small` was chosen and `minimax-m2` is the fallback, and to avoid NRP's aliases. The app still defaults to `qwen3-small`. `DECISIONS.md` keeps only a remark that names and aliases change. Fix: two lines in `evals/AGENTS.md` or `src/model/AGENTS.md`.

**10. "No compiler warnings" needs a definition.** My build log had 23 lines with "warning". The ones I looked at were CMake's `FindWrapOpenGL` and `ld: ignoring duplicate libraries`, none from the compiler. Fix: name these two as expected.

**11. `P` is lost between shells.** `$P` is set in §4.3 and §4.6 and used in later sections. An agent's shell doesn't keep variables between calls. It fails visibly, not dangerously. Fix: set it at the start of each block.

**12. §4.9's list of `data/` is incomplete.** `data/demo/` (demo videos) and an empty `data/tmp/` aren't mentioned.

## 3. Readiness

I couldn't start today, because this precondition isn't met: the plan is uncommitted, along with changes to `15-long-videos.md`, `README.md` and `ideas.md`. The spec tells me to stop and ask. My questions:

1. Should the changes to plan 15 and `ideas.md` be committed together with plan 18 and be on `main` before the tag?
2. What should happen to `.gitignore` and `desktop/build/` (finding 1)?
3. May the implementer push the tag without asking again? §4.8 asks for the user's word only for the branch and the pull request.

With finding 1 fixed and these answered, no other question would stop me.

## 4. What I ran

All in the scratch clone (`origin` removed, tag made locally), which is now deleted.

| Step | Result |
|---|---|
| Steps 2 to 6 as written | every script ended with 0; the list of top-level names after step 4 matched exactly |
| Step 4 `git grep` | only comments and `AGENTS.md` lines, as promised |
| `ruff check`, `ruff format`, `mypy` on `evals` | all passed, 14 files |
| Build of `app` after step 5 | succeeded in 67 s |
| `ctest --preset app -j5`, once | 527 tests, 0 failed, 1 skipped |
| `.env` path in `compile_commands.json` | 1 match |
| Lint hook | ended with 0, no change in git |
| `package_app.sh` | made the disk image, with `dejavu.txt` in it |
| `check` after step 6 | `nothing left` |
| Size of the change | 907 files, +1,149 / −51,707; 2,349 lines of Python in `evals/` |
| `eval_agent` with a stand-in for `editor-cli` | ran to the end and wrote its report where the spec says |
| `git clean -ndX` in the real checkout (preview only) | only caches, environments, `node_modules` and `frontend/dist` |

I didn't change the repo: its status is the same as at the start, with no new tag or branch. `uv sync` may have downloaded Python packages from PyPI if they weren't cached.

**Not checked:**
- pushing the tag, GitHub links and the workflow
- the evaluations with a real model, and `eval_footage` at all
- the claim of 29 identical requests
- building before step 5, the `debug` preset, and the fresh-clone check
- the package check refusing a development build, and clang-tidy findings in headers
- making the evaluation fixtures
