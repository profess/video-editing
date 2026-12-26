# scripts/

## Purpose
End-to-end demos and the agent evaluation harness.

## Contents
- `client.py`: small sync API client (`Api`), `op()`, lavfi demo clip generator, `describe()` (ffprobe), `timeline()`.
- `demo_manual.py`: sub-goal A against a running API: upload three clips, every v1 operation, undo/redo, export.
- `demo_agent.py`: sub-goal B against a running API with the real model: agent edit, then export.
- `eval_agent.py`: the 10-case agent evaluation (N runs each, in memory, real model); writes `plans/results/agent-eval-<date>-<model>.md`.
- `make_eval_fixtures.py`: synthetic footage-eval fixtures with exact ground truth: `speak` (host, macOS `say`) then `assemble` (container, FFmpeg) -> `data/eval/talk.mp4`, `event.mp4`, `truth.json`, `plain.mp4`, `retakes.mp4` (repeated lines; desktop plan 14), plus `broll.mp4` (a byte copy of `event.mp4`, the demo's "B-roll", plan 11). `assemble <names>` makes only those and leaves the others alone. `long` (desktop plan 15) is an hour of speech in six topics with 410 pauses and 54 fillers; it is only made by name: `speak long`, then `assemble long`, about 5 minutes together on a Mac. Stdlib only.
- `eval_footage.py`: the 7-case footage evaluation (plan 03 §4.9; F7 is plan 09's two-step Plan-mode case: propose "Cut all the silences", revise with `build_revise_prompt` and "keep the pause before 'okay so'", pass when ≥ 1000 ms of that pause is kept and every other pause is still cut with no speech lost; `Case.revise`/`revise_check`): real analyzers (index cached in `data/eval/<name>.index.json`), real agent, checks against `truth.json`; writes `plans/results/footage-eval-<date>-<model>.md`. `--vision/--no-vision` (default `LLM_AGENT_VISION`): without vision there are no frames, the report is `...-<model>-novision.md`, and F4/F5 are reported but not gated. `--demo` (plan 11 §4.2) runs only the demo chain instead: C1 Plan-mode "Cut all the silences and the ums and uhs" (`check_clean`), C2 "Put the B-roll over the part where I say the second trick…" (`check_broll`: one `broll` clip on an upper video track covering ≥ 80 % of the phrase, main track unchanged), C3 "Add a title 'Three editing tricks'…" (`check_demo_title`: one new text item, nothing else changed), each on the previous step's result, 1920×1080@60, vision off; `broll` reuses `event`'s cached index; a failed step ends the chain; bar ⌈0.8 × N⌉ full chains; writes `plans/results/demo-eval-<date>-<model>.md`.
  With `--desktop` also L1, L2 (footage from the library), B1 (brief), R1, R2 (review round); `--cases L1,R1` runs only some. With `data/eval/long.mp4` also G1 to G6, edits of an hour of footage (desktop plan 15 §4.9); G2 leaves out fillers that Whisper did not hear.
- `demo_setup.py` (plan 11 §4.1): `--talk`, `--broll`, `--name`; warns above 1080p/60 fps (`app.media.probe`), creates a 1920×1080@60 project, uploads both, polls every 2 s until media layers are `ready` and analysis layers `ready`/`skipped` (exit 1 on `failed` or after 30 min), places the talk with one `add_clip`, prints the id and editor URL.
- `demo_preflight.py` (plan 11 §4.1): `--project <id>`; one PASS/FAIL line per check (API, renderer, model via `NRPClient` + `asyncio.wait_for` 30 s, S1 project state, media, index, transcript has a non-blank sentence, ≥ 5 GiB free in `DATA_DIR`); exit 1 on any FAIL; prints only the model name and exception types, never secrets.

- `desktop_agent.py`: `run_agent` and `build_layers` of the desktop app behind this backend's interfaces, by running `editor-cli` (desktop/src/cli/AGENTS.md). Used by `--desktop`.
  Its `RunLog` saves every run of a `--desktop` evaluation (request, document, reply, issues; failed ones too) to `data/eval/runs/<start>/<case>-<run>.json`, and the reports count issues per rule (desktop plan 14 §4.8).
- `export_agent_fixtures.py`: writes what this backend's agent sends the model to `desktop/tests/fixtures/`; the C++ tests compare with it. `--random N --seed S` writes random cases instead.
- `measure_media.py`: encode time, size and FFmpeg peak memory of the proxy and intermediate for every `/data/media/*/original.*` plus a generated 4K60 clip; writes `plans/results/07-a3-media-layers-<date>.md` (plan 07-a3 §4.6). Same container command as the evals.

- `measure_render.py` (plan 07-a2 §4.5): with the stack and renderer running, uploads the files given (and A3's generated 4K60 clip unless `--no-4k`), then renders a one-clip document (up to 60 s; 1920×1080@60, plus the source size for larger sources) of every ready intermediate **directly** on the renderer (output PUT to a throwaway server on the script's container IP) and records wall time, × real time, MP4 size and the renderer's peak memory into `plans/results/07-a2-compositor-renderer-<date>.md` between `<!-- measure_render -->` markers. Same container command as `measure_media.py`.

## How it fits in
`make demo-manual` / `make demo-agent` inside the backend container (`API_URL`, `DEMO_DIR` env vars); `make eval-agent MODEL=... RUNS=...` (runs on the host with uv, needs `NRP_API_KEY`).

## Gotchas
- `demo_setup.py` and `demo_preflight.py` run in a one-off backend container (`docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend python -m scripts.<name> ...`, container paths) and default `API_URL` to `http://backend:8000` (in that container `localhost:8000` is not the API).
- The eval fixtures are **synthetic stand-ins** (TTS speech, generated shots). Replace them with real recorded footage (a talk with pauses/fillers/"okay so", and a clip with a visible event) and a hand-written `truth.json` in the same format when available.
- `eval_footage.py` needs FFmpeg and Whisper, so it runs in the backend container; mount the code and plans: `docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend python -m scripts.eval_footage --model <name>` (same for `eval_agent.py` in the container).
- `eval_agent.py` imports the test DSL from `tests/support`; run it from `backend/`.
- `eval_agent.py --desktop` and `eval_footage.py --desktop` judge the C++ version with the same cases. Run them on the Mac from `backend/`, not in the container, after building `desktop/`; the footage one also needs `WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL`. Its index is cached in `data/eval/<name>.desktop-index.json`, and reports end in `-desktop.md`. The fixtures must exist already.
- The evaluation costs real model calls; never run it in CI.

eval_agent includes upper-track B-roll and a non-sync-locked music-bed fixture.
