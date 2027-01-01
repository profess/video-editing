# evals/

## Purpose
Judges the agent and the analyzers with real models. Python, because it only starts `editor-cli` and compares JSON; nothing of it ships with the app (plan 18).

## Contents
- `eval_agent.py`: 25 requests on made-up projects, without media files. `--cases 9,22` runs only some, `--runs 1` every case exactly once; neither writes a report.
- `eval_footage.py`: F1 to F7 edit one generated file (F7 proposes and revises), L1 and L2 take footage from the library, B1 follows a brief, R1 and R2 check the review round. G1 to G6 edit an hour of footage, if `data/eval/long.mp4` was made (plan 15 §4.9); G2 leaves out fillers that Whisper did not hear. H1 to H7 make and change an edit to music, if `action` was made (plan 10 §5); their captions come from `truth.json`, because the pictures show no crash. `--cases L1,R1` runs only some, `--no-vision` gives no frames (F4, F5 and G4 then don't count). `--demo` runs the demo chain instead: cleanup, B-roll, title, each on the result before it.
- `compare_beats.py`: the beat tracker against the known beats of real songs, in `data/eval/beats/` (`<name>.mp3` and `<name>.txt`, one beat in ms per line). The songs are for private tests and never go into git.
- `desktop_agent.py`: runs `editor-cli` ([src/cli/AGENTS.md](../src/cli/AGENTS.md)) and saves every run. Reports end with the tokens per run (plan 30).
- `make_eval_fixtures.py`: makes the footage and `truth.json`. `long` is an hour of speech in six topics with 410 pauses and 54 fillers, and only made by name: `speak long`, then `assemble long`, about 5 minutes together. `assemble action`, also only by name, makes three videos with loud and moving moments, and a song.
- `support/`: `document.py` (the project document), `dsl.py` (builds projects), `footage.py` (the index), `notation.py` (a timeline as text), `probe.py` (facts of a file), `revise_prompt.py`, `settings.py`, `types.py`.
- `pyproject.toml`, `uv.lock`: a small environment of its own.

## How to run
From the repo root, with a `.env` there, after building the preset `debug` (`DESKTOP_CLI` names another `editor-cli`):

```
uv run --project evals python -m evals.eval_agent --model gemma4-12b --cases 9,22   # while working
uv run --project evals python -m evals.eval_agent --model gemma4-12b                # once, at the end
uv run --project evals python -m evals.eval_footage --model gemma4-12b --runs 5
uv run --project evals python -m evals.eval_footage --demo --model gemma4-12b --runs 5
```

`eval_footage` needs `ffprobe` (`brew install ffmpeg`) and the fixtures (`make_eval_fixtures.py speak`, then `assemble`). To index a fixture again it also needs `WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL` as environment variables. After a change here: `uv run --project evals ruff check evals`, `ruff format --check evals`, and `mypy --config-file evals/pyproject.toml -p evals`.

## How it fits in
Fixtures, cached indexes (`<name>.desktop-index.json`) and saved runs (`runs/<start>/`) are in `data/eval/`, which is not in git. Reports go to `plans/results/`. The bar is 4 of 5 runs per case. `eval_agent` runs a case twice, and three times more only if the two disagree (D-044). **Nearly all the time is waiting for the model, so make one full run per plan, when everything else is done.** After a change to a prompt or a tool run only the cases it can affect, with `--cases`.

## Gotchas
- They cost real model calls: never in CI.
- More at once doesn't help on NRP: its [fair use rules](https://nrp-portal.pages.dev/documentation/userdocs/ai/llm-managed/fair-use) limit the requests and their tokens together, and 5 runs are about at that limit. So never run two evaluations at the same time.
- The default model is `qwen3-small`: on 2026-11-11 it and `minimax-m2` passed all cases, and it was twice as fast (reports at the tag `web-final`, `plans/results/agent-eval-2026-11-11-*.md`). Use names of models, not NRP's aliases (`agents`, `general`): those can change to another model without notice.
- An index is cached until its file is deleted, so delete it after a change to the analyzers.
- `support/document.py` repeats the C++ structs of `src/document/document.hpp`. After a format change, change both.
- `support/revise_prompt.py` repeats `src/agent/prompts/revise_prompt.cpp`; `tests/fixtures/agent_revisions.json` holds the expected text for the C++ one.
- The fixtures are generated speech and shapes. They say little about real recordings.
