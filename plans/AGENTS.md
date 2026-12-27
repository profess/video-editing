# plans/

## Purpose
Specs, reviews and results. Numbers 01 to 09 and 11 were plans of the web app; plan 18 removed them.

## Contents
- `README.md`: index of plans, status, review evidence and next actions, and the tracking convention.
- `ideas.md`: rough user ideas with stable IDs; proposals are not approved specs.
- Numbered Markdown files: specs, master plans and trackers; each has a Plan tracking block. New plans go on from the highest number.
- `capability-roadmap.md`: living capability backlog, and open questions.
- `critiques/`: design reviews and goldfish reports, with the revision and scope they reviewed.
- `results/`: experiments, evaluations and implementation evidence.
- `completed/`: implemented plans. Create `retired/` for the first abandoned one.

## How it fits in
Follow the workflow in the root [AGENTS.md](../AGENTS.md) and the [tracking convention](README.md#tracking-convention). The README is a navigation view; each plan's tracking block is authoritative.

## Gotchas
- **Plans up to 17 and `DECISIONS.md` name old places.** Until plan 18 the app was in `desktop/`, so read `desktop/src/…` as `src/…`. `backend/`, `frontend/`, `compositor/` and `renderer/` were the web app, and `plans/` held its plans: see them with `git show web-final:<path>`.
- **`planner/` is now `src/playback/`** (D-026), also in `tests/cases/`. Plans up to 18 use the old name.
- Keep active plans at stable paths. Review outcomes are metadata, not folders.
- Update the index with tracking changes. Mark substantive changes as needing a fresh scoped review.
- Never infer review passes, approvals, or validation from implementation alone.
- Preserve legacy evidence; unknown review outcomes are `not-recorded`.
