# Plan 30: implementation and validation — 2027-01-01

Steps a–e are implemented in the working tree. Live Claude validation is still outstanding, so the plan remains `implementing`.

## Behavior

- Running turns show an activity and a token estimate that rises as streamed output arrives, including NRP reasoning deltas and Claude thinking-token estimates.
- *Changed the same day (D-051, [results](30-tool-definitions.md)): the number now leaves out cached tokens.* The total includes tokens sent on each model call and tokens written. Cached input is a subset of sent tokens, not an extra charge in the total. Failed attempts retain estimates; completed calls use server usage when available.
- Finished, stopped and failed turns retain usage, with the sent/cached/written split on hover. CLI JSON and evaluation logs expose the same usage.
- The activity comes from tool names. A short unsolicited model sentence can replace it; the prompt does **not** ask for one.
- The live display uses a high-water mark to avoid decreases during a run. Finished-turn totals use the actual accumulated usage, which can be below the last live estimate. Missing server counts and broken attempts are marked estimated in the usage details.

## How it fits together

```mermaid
flowchart LR
  S[Model server] --> T[Shared streaming transport: new]
  T --> P[OpenAI or Claude parser: new]
  P --> G[ProgressTracker: new]
  G --> C[AgentController: changed]
  C --> U[QML activity and tokens: changed]
  P --> A[Agent loop: changed]
  A --> R[Final usage: UI, CLI, evaluations]
```

The transport and parsers own network formats; the agent owns turn-wide accounting. The worker stores only the latest progress under a mutex. The existing UI timer copies it every 250 ms, keeping streamed updates out of the conversation model and its document comparisons. There are no extra model calls for status.

For example, `cut_silences` changes the activity to “Cutting the pauses” while its arguments are still arriving. An id-only chunk leaves the prior activity alone; a later name updates it. If the connection breaks, the consumed attempt remains estimated, and a retry starts a fresh parser. Exact final usage replaces that successful attempt's estimate.

### Suggested review order

| Read | Depth | What to verify |
|---|---|---|
| [`TokenUsage`, `Writing`](../../src/model/llm.hpp) | normal | Cached input is part of sent; progress references the parser's current answer. |
| [`ProgressTracker`](../../src/agent/progress.cpp) | deep | Retry estimates accumulate, the live total never decreases, and late tool names work without overriding a usable sentence. |
| [`StreamingClient`](../../src/model/streaming_client.cpp), [OpenAI](../../src/model/chat_client.cpp), [Claude](../../src/model/claude_client.cpp) | deep | Both protocols share retries and cancellation; Claude preserves blocks and translates messages only at this boundary. |
| [`AgentController`](../../src/app/conversation/agent_controller.cpp), [`TokenCount.qml`](../../src/app/qml/conversation/TokenCount.qml) | normal | Progress is sampled on the UI timer; completed usage belongs to the turn. |
| [Agent tests](../../tests/agent_test.cpp), [parser tests](../../tests/stream_parser_test.cpp), [UI tests](../../tests/app_agent_test.cpp) | normal | Cancellation, retries, missing usage, protocol boundaries and no conversation rebuild during progress. |
| [Decision log](../../DECISIONS.md), [plan](../30-agent-progress.md) | skim | Decisions D-046–D-050 and final implementation deviations. |

## Deterministic validation

- `cmake --build --preset app`: successful. Existing missing-caption-initializer and duplicate-library warnings remain.
- `ctest --preset app -j 6`: 225 tests. `Window.DrawsNewPicturesWhilePlaying` is always skipped, because it needs a display. Before the last fix (late tool names) all others passed. After it, two full runs each had failures that look unrelated:
  - `Window.EditsWithTheMouseAndKeys` crashed once while the program closed, after the test itself had passed. It passed in the next full run and twice alone. The test never starts the agent. The cause is **not known**; there was no crash report.
  - `Preview.PlaysWithTheSoundAsItsClock` and `Editor.PlaysAndStopsAtTheEnd` failed in the second run and again alone. macOS couldn't start any sound then: Apple's `afplay` failed too (`AudioQueueStart failed (-66681)`). Both passed in the run before.
- Added and passed `Progress.NamesAToolWhoseIdArrivesFirst`; all six selected progress/agent accounting tests passed after the fix.
- `uv run --project evals ruff check evals`, `ruff format --check evals`, and `mypy --config-file evals/pyproject.toml -p evals`: passed (15 Python files).
- An independent [implementation review](../critiques/30-agent-progress-implementation.md) found the late-name bug above, now fixed. No other material finding; live Claude testing remains a gap.

## Real-model evidence and the prompt experiment

The earlier implementation session completed the full agent evaluation with the proposed sentence rule: **39/47 runs passed** ([report](30-agent-eval-2027-01-01.md)), with failures in A9 (caption placement: 0/2), A11 (B-roll: 3/5), A12 (music bed: 0/2) and A13 (unsupported background removal: 0/2). Runs are retained locally under `data/eval/runs/2027-01-01-154507/`. Median usage was 31,446 sent, 31,104 cached, and 399 written tokens. This is evidence for the experimental prompt, not a clean pass of the final prompt.

A focused comparison then ran A12 and A13 three times each. Without the rule: A12 2/3, A13 3/3 (`2027-01-01-155127`). With the rule: A12 1/3, A13 3/3 (`2027-01-01-155205`). Combined with the preceding full run, the rule failed the plan's retention criterion. It was removed. These small samples do not establish that the rule caused every timeout or failure. The [initial measurements](30-agent-progress-measurements-2027-01-01.md) also found only 13 usable sentences among 62 answers when asked.

The earlier footage evaluation was stopped on resumption: after more than 22 minutes it had no saved runs, no log output and no active CLI child. Its command did not set `DESKTOP_CLI`, selecting the older `build/debug/editor-cli`. It is not validation evidence. A replacement evaluation explicitly uses `build/app/editor-cli`, the original prompt, and one run per case; its [report](30-footage-eval-2027-01-01.md) is summed up below. A one-run sweep is a smoke test, not the normal 4/5 reliability gate.

**Footage evaluation: 19 of 25 cases passed**, one run each, without vision, with the final prompt. The late-name fix was built into `editor-cli` while it ran. F5, F7, L1, B1, G4 and G5 failed; all six also failed in earlier reports ([footage](footage-eval-2026-12-26-gemma4-12b-desktop.md), [long videos](15-long-videos-2026-12-26.md)). Median usage: 56,619 sent (52,016 cached), 1,018 written.

## Remaining validation

No Anthropic API key was available in the environment or repository configuration. Local protocol tests pass, and the thinking-estimate contract was rechecked against [Anthropic's documentation](https://platform.claude.com/docs/en/build-with-claude/thinking/reference/blocks) on 2027-01-01. It specifies incremental estimates, including for redacted blocks, at irregular intervals. This does not establish live behavior or cache savings.

The remaining check is plan 30 step e: with a Claude key, compare time, cached tokens and the longest pause in the displayed count, and inspect the running/finished turn in the app. No paid Claude evaluation was run. No claim is made that every model edits reliably or that the count is exact while streaming.
