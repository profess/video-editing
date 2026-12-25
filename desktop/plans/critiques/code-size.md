# Critique: overcomplicated code in the desktop app

**Status: partly answered by [plan 15](../completed/15-simplify-code.md), implemented 2026-12-25; its §3 says why the rest was left out. Written 2026-12-22, so the paths below are old.** This is a review, not a spec: every cut below is a proposal and none is decided. It covers the C++/Qt app in `desktop/` only, not the web app. The question was: can the code shrink 5× with the functionality kept? Related: [13-desktop-app.md](../13-desktop-app.md) (layers and stages), [ideas.md](../ideas.md) I-002 (modularity audit).

**How it was checked:** by reading the source and counting lines in a working tree with uncommitted changes on top of `473d7df`. Nothing was built or run for this review. Savings marked "~" are estimates.

## 1. Conclusion

**5× is not possible with the functionality kept.** `desktop/src` has about 19,200 lines, so 5× means about 3,800; the QML alone has 4,093. About 2,800 lines (15%) are overcomplication that can go without losing features users see. Going further means replacing the media engine or dropping features (§4).

The main causes are a second video player kept for measurements, code that reproduces Python's exact behavior, and the same thing written several times (list models, tools, threads, decode loops).

## 2. What to cut

Ordered by estimated savings. "Conflicts with" names the rule or decision that has to change first.

| # | Overcomplication | Evidence | Proposal | Saves | Conflicts with |
|---|---|---|---|---|---|
| S1 | **A second video player**, used only by `--playback-test` and `--measure`. The editor uses `Preview` | `src/app/measure.*`, `src/app/player_controller.*`, `src/engine/player.*`, `src/engine/video_item.*`, `PlaybackTest.qml` (908 lines), `scripts/measure_playback.sh`, and support code in `main.cpp`, `sound_output`, `frame_times` | Delete once the measurements are settled (§3) | ~1,000 | Plan 13 keeps it so the test can be repeated |
| S2 | **Python imitation.** `params.cpp` reimplements Pydantic validation, `json_text.cpp` copies `json.dumps`, `notation.cpp` has another JSON escaper. Parameters are checked twice per edit | `src/operations/params.cpp`, `src/agent/json_text.cpp`, `src/document/notation.cpp`; `check_params` in `make_spec.hpp` and again in `apply_group.cpp` | Validate once with reflect-cpp and use one JSON writer | ~300 | The shared cases and error `rule` codes must still match (plan 12, D10) |
| S3 | **Verbose QML.** Menu actions and keyboard shortcuts are defined separately; panels repeat the same field and button layouts | `src/app/qml/Main.qml` and the panels | One `Action` per command, and shared field components | ~250 | |
| S4 | **One file per small operation.** `delete_text.cpp` is 26 lines for one action | `src/operations/`, `specs.hpp` | Group as `clips.cpp`, `texts.cpp`, `tracks.cpp`; drop `specs.hpp` | ~200 | "Lives in its own module" in the root `AGENTS.md`; `src/operations/AGENTS.md` |
| S5 | **Avoiding Qt in a Qt app.** Hand-written UTF-8 and base64, and libcurl for the agent while the model download uses Qt's network code | `src/document/text.cpp`, `src/agent/llm.cpp`, `src/agent/chat_client.cpp`, `src/app/speech_model.cpp` | Use Qt Core and Qt Network | ~150 | The rule that the core is plain C++ (`desktop/AGENTS.md`); [D-005](../../../DECISIONS.md) |
| S6 | **Pass-through commands.** `addTrack`, `moveClip`, `trimClip` and others only forward to an operation; the same error handler appears 11 times | `src/app/editor_session.cpp` | One `edit(op, params)` that QML calls, and one error helper | ~110 | |
| S7 | **List models written by hand.** Each field appears in a struct, an enum, a name table and a switch | `src/app/models.cpp`, `models.hpp` | Expose rows as `Q_GADGET` properties, as `TurnRow` does | ~110 | |
| S8 | **Proposal replay.** `apply_proposal` refuses any changed version, then replays every edit and compares the result with the document that was reviewed | `Project::apply_proposal`; `replay_group`, `ReplayMismatch`, `ProposalMismatch`, the `broken` state in the review card | Save the reviewed document and its operations directly | ~110 | `src/project/AGENTS.md` |
| S9 | **Two kinds of agent tool.** `OperationSpec` and `PerceptionTool` do the same job, and JSON is built one field at a time although `object({...})` exists | `src/operations/`, `src/agent/` | One tool type, and `object({...})` everywhere | ~110 | |
| S10 | **CMake repetition.** A library per folder, each repeating its options | `CMakeLists.txt` (266 lines) | Fewer libraries, or one function that makes them | ~100 | |
| S11 | **Background work written five ways** | `agent_controller`, `export_controller`, `model_settings` (threads); `indexer`, `media_importer` (pools) | One helper that runs a job and reports to the UI thread | ~80 | |
| S12 | **The FFmpeg decode loop written three times.** Opening files is already shared in `libav.cpp` | `media_file.cpp`, `sound_reader.cpp`, `video_decoder.cpp` | One shared decode loop | ~80 | |
| S13 | **Document field descriptions.** They only feed a JSON Schema that the tests read, and cause much of the `raw()` and `.value().value()` noise | `document_schema()`, used only by `tests/document_json_test.cpp` | Plain structs. Also removes 362 lines of generated schema JSON, or 771 if the check against the Pydantic schema goes too | ~60 | Plan 12, D11: the snapshot shows format changes in review |
| S14 | **Media table with 14 hand-bound columns.** `modified_ns` is stored but never compared; `State::last` is never read | `src/project/project_file.cpp` | One JSON column; drop both fields | ~50 | Existing project files need a migration |
| S15 | **A download queue for two files,** one of them under 1 MB | `src/app/speech_model.cpp` | Ship the small one (voice detector) with the app | ~40 | |

## 3. Risks

- **S1 can't go yet.** The [stage 1 results](../results/13-stage1-playback-2026-12-22.md) are recorded but not passed: `long_gop` and the exact frame numbers are not measured. Settle or drop those marks first. Keep `make_playback_clips.sh`: the decoding tests use its clips through `PLAYBACK_CLIPS`. The results also show that the test found a real bug in the editor's preview, so its loss has a cost.
- **S2 and S9 can change what the model reads.** Rerun the agent evaluations afterward.
- **S8 removes a safety check.** Because the version must be unchanged, a mismatch can only come from a bug, which the replay would catch and a direct save would not. Running `validate_document` before saving keeps part of the protection.

## 4. Larger cuts that cost something

| Cut | Saves | Cost |
|---|---|---|
| Use Apple's AVFoundation for playback and export | ~2,200 of about 3,000 lines of engine, sound and export code | No MKV or WebM, less control over timing, tied to Apple. Plan 12 rejected it for these reasons |
| Show one summary per proposal instead of the operations and a before/after comparison | ~200 | Less detail when reviewing the agent's work |
| Drop the agent and footage indexing | ~5,100 | The product's main feature. Even with every cut in §2 this leaves about 11,000 lines, not 3,800 |

## 5. Leave alone

Ripple and make-room, frame seeking, HDR drawing, word timing, and drag and snapping. They are complex because the problem is.

## 6. Recommendation

1. Commit the app first: most of it is uncommitted, so a bad cut would be hard to undo.
2. Do S6, S7 and S8 (~330 lines), one at a time, with the tests run after each. They need no change to a plan or a logged decision.
3. Do S1 (~1,000 lines) once the open stage 1 marks are settled.
4. Decide S4, S5 and S13 separately, since each reverses a written rule or decision.

**Open question:** does the app need MKV and WebM import? If not, AVFoundation is the largest cut that keeps the main features. Try it on one real project before deciding.
