# Plan 18: only the Mac app, 2026-12-25

All six steps of [plan 18](../completed/18-desktop-only.md) are done on the branch `user/mseelige/desktop-only`. The tag `web-final` is on `acb8dcb`.

| Check | Result |
|---|---|
| Build and tests after steps 2, 5 and 6 | 527 tests, none failed, one skipped (it needs a display), as before; no compiler warnings |
| Fresh clone after step 5 | builds, same tests pass, `package_app.sh` makes the package, with `licenses/dejavu.txt` |
| Development build | knows the `.env` at the top |
| Lint hook | runs and leaves a clean file as it is |
| `evals/` | `ruff` and `mypy` clean |
| Evaluations with `gemma4-12b`, one run each | both programs ran to the end: 11 of 12 cases of `eval_agent` passed, F1 and F6 of `eval_footage`: F1 1/1, F6 1/1 |
| [GitHub](https://github.com/profess/video-editing/actions/runs/51837847502), [pull request 5](https://github.com/profess/video-editing/pull/5) | 527 tests, none failed, the same one skipped; 6.5 min, with the old caches |
| `edits.py check` | nothing left |

Case 11 of `eval_agent` (B-roll over 0:05–0:10) failed in its one run. One run says nothing about quality, and the requests to the agent are the same as before the move (plan, "The trial").

**Different from the plan**
- The work was done in a worktree of its own, because another session was using the usual checkout. So `desktop/build/` there wasn't involved; the rehearsal had tried that with a stand-in.
- The plan wasn't on `main` when the work started. It gets there with the pull request. The tag was made locally first and pushed at the end, before the branch.
- `main` got a `README.md` with images in `desktop/docs/` in the meantime. It was merged in; the images are in `docs/` and the paths in it are corrected.
- The user started the work without a second goldfish round.

**Not checked:** `make_icon.sh`, `measure_playback.sh` and `make_playback_clips.sh`.
