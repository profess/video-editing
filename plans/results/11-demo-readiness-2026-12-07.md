# Plan 11 demo readiness: results (2026-12-07)

Model: `gemma4-12b` (`LLM_AGENT_MODEL`), vision off. Stack: local `docker compose`.

## R1: setup and preflight

`demo_setup.py --talk /data/eval/talk.mp4 --broll /data/eval/broll.mp4` created a 1920×1080@60 project, uploaded both files and waited until every layer was ready or skipped (on `broll.mp4`, silences and transcript were skipped). It then placed the talk and printed the editor URL. `demo_preflight.py` on that project:

```
PASS  API        GET http://backend:8000/health -> 200
PASS  Renderer   GET http://renderer:8300/health -> 200
PASS  Model      gemma4-12b replied
PASS  Project    2 assets, one clip on the main track, other tracks empty
PASS  Media      proxy and intermediate ready for every asset
PASS  Index      every analysis layer ready or skipped
PASS  Transcript talk.mp4: 7 sentence(s) transcribed
PASS  Disk       117.3 GiB free in /data (need 5 GiB)
```

The project was deleted afterwards.

## R2: demo chain

[demo-eval-2026-12-07-gemma4-12b.md](demo-eval-2026-12-07-gemma4-12b.md): **5/5 full chains, PASS**, after D4 attempt 2 (a prompt rule: "over the part where I say …" covers the whole SAID line). Baseline 0/5, attempt 1 2/5. The demo wording did not change. The existing evaluations were already below their bars with this model (eval_agent cases 9 and 11, footage F7), with and without the change. See that file.

## R3: browser test

`E2E_AGENT=1 npx playwright test e2e/demo.spec.ts`, after the final prompt change, twice in a row: **passed (6.9 min), passed (4.0 min)**.

Two runs before that failed in S6. Both failures were fixed in the test and the spec:
1. The cleanup leaves a ~24 ms sliver as the last main-track clip (the trailing SILENCE ends 24 ms before the file), so "drag the last clip's right edge left by 1 s" cannot change the duration.
2. A plain trim of an earlier clip leaves a gap, so S6 is now a Shift-drag (ripple) of the last main-track clip wider than 1.5 s. In one pre-fix run, an overrunning B-roll (a baseline-prompt behavior) blocked the ripple (`ripple_blocked`).

## R4: runbook

`DEMO.md` at the repo root. Its prompts are the ones `eval_footage.py --demo` and `demo.spec.ts` use. Its S6 says Shift-drag and to ignore the end sliver.

## Open

- The end sliver after "Cut all the silences" is a product wart (silence detection stops just before the end of the file). The presenter sees it in S2 and S6. It is not fixed here: no new features in plan 11.
- With `gemma4-12b`, the existing evaluations are below their bars for reasons unrelated to plan 11 (see R2).
- The preflight has only been run on the synthetic project. Run it on the real demo project once it is recorded.
