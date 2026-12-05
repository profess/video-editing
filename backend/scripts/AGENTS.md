# scripts/

## Purpose
End-to-end demos and the agent evaluation harness.

## Contents
- `client.py`: small sync API client (`Api`), `op()`, lavfi demo clip generator, `describe()` (ffprobe), `timeline()`.
- `demo_manual.py`: sub-goal A against a running API: upload three clips, every v1 operation, undo/redo, export.
- `demo_agent.py`: sub-goal B against a running API with the real model: agent edit, then export.
- `eval_agent.py`: the 10-case agent evaluation (N runs each, in memory, real model); writes `plans/results/agent-eval-<date>-<model>.md`.
- `make_eval_fixtures.py`: synthetic footage-eval fixtures with exact ground truth: `speak` (host, macOS `say`) then `assemble` (container, FFmpeg) -> `data/eval/talk.mp4`, `event.mp4`, `truth.json`. Stdlib only.
- `eval_footage.py`: the 7-case footage evaluation (plan 03 §4.9; F7 is plan 09's two-step Plan-mode case: propose "Cut all the silences", revise with `build_revise_prompt` and "keep the pause before 'okay so'", pass when ≥ 1000 ms of that pause is kept and every other pause is still cut with no speech lost; `Case.revise`/`revise_check`): real analyzers (index cached in `data/eval/<name>.index.json`), real agent, checks against `truth.json`; writes `plans/results/footage-eval-<date>-<model>.md`. `--vision/--no-vision` (default `LLM_AGENT_VISION`): without vision there are no frames, the report is `...-<model>-novision.md`, and F4/F5 are reported but not gated.

- `measure_media.py`: encode time, size and FFmpeg peak memory of the proxy and intermediate for every `/data/media/*/original.*` plus a generated 4K60 clip; writes `plans/results/07-a3-media-layers-<date>.md` (plan 07-a3 §4.6). Same container command as the evals.

- `measure_render.py` (plan 07-a2 §4.5): with the stack and renderer running, uploads the files given (and A3's generated 4K60 clip unless `--no-4k`), then renders a one-clip document (up to 60 s; 1920×1080@60, plus the source size for larger sources) of every ready intermediate **directly** on the renderer (output PUT to a throwaway server on the script's container IP) and records wall time, × real time, MP4 size and the renderer's peak memory into `plans/results/07-a2-compositor-renderer-<date>.md` between `<!-- measure_render -->` markers. Same container command as `measure_media.py`.

## How it fits in
`make demo-manual` / `make demo-agent` inside the backend container (`API_URL`, `DEMO_DIR` env vars); `make eval-agent MODEL=... RUNS=...` (runs on the host with uv, needs `NRP_API_KEY`).

## Gotchas
- The eval fixtures are **synthetic stand-ins** (TTS speech, generated shots). Replace them with real recorded footage (a talk with pauses/fillers/"okay so", and a clip with a visible event) and a hand-written `truth.json` in the same format when available.
- `eval_footage.py` needs FFmpeg and Whisper, so it runs in the backend container; mount the code and plans: `docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend python -m scripts.eval_footage --model <name>` (same for `eval_agent.py` in the container).
- `eval_agent.py` imports the test DSL from `tests/support`; run it from `backend/`.
- The evaluation costs real model calls; never run it in CI.

eval_agent includes upper-track B-roll and a non-sync-locked music-bed fixture.
