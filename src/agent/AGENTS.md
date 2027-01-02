# src/agent/

## Purpose
The editing agent: it gives the model the project, the footage log and the tools, and runs the tool calls it answers with (plan 12, D10 step 4). It began as a port of the web app's and has gone further since plan 14.

## Contents
- `agent_loop.hpp/.cpp`: `run_agent`. Ends when the model answers without a tool call, or throws `AgentFailed` with what was done `so_far`. If the edit left likely mistakes, the model gets one review round first; its result counts only if it isn't worse (plan 14 §4.3).
- `tool_runner.hpp/.cpp`: `ToolRunner` runs the model's tool calls on the working document of one run.
- `progress.hpp/.cpp`: `ProgressTracker` adds up the tokens of a run and says what it is working on, for the window (plan 30). `activity_of` has the words for every tool.
- `edit_review.hpp/.cpp`: what the model is told in the review round, and whether the result got worse.
- `agent_result.hpp`: what a run leads to.
- `project_view.hpp/.cpp`: the project as the model gets it: whole, as an outline from 61 items on, or only what an edit changed.
- `json_text.hpp/.cpp`: writes JSON exactly as Python's `json.dumps`.
- **`prompts/`**: text the model reads.
  - `system_prompt.hpp/.cpp`: fills in the prompt. CMake embeds its text from `system_v4.md` through `system_prompt_text.hpp.in`.
  - `footage_log.hpp/.cpp`: the footage of the main track as text, for the system prompt.
  - `outline.hpp/.cpp`: the same in at most 50 sections, if the log would be longer than 12,000 characters.
  - `library_summary.hpp/.cpp`: one line about each file, for the system prompt.
  - `revise_prompt.hpp/.cpp`: the prompt for changing an earlier proposal.
- **`tools/`**: what the model can call.
  - `tools.hpp/.cpp`: the tool definitions the model gets: every operation, read tool, planned edit and perception tool. Their schemas differ from `params_schema`: optional fields without `anyOf`, the looks of texts only in `set_text_style` and those of shapes only in `add_shape` (D-052).
  - `perception.hpp/.cpp`: the list of tools that look at footage. The model gets them in this order.
  - `transcript_tools.cpp`: `get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers`.
  - `project_tools.cpp`: `get_clips`, for a part of a large project.
  - `planned_edits.hpp/.cpp`: the list of tools for which the app works out many operations (D-043). `planned_edit_tool.hpp`: makes one from a params struct and a function.
  - `caption_tools.hpp/.cpp`: `make_captions`, and `plan_captions`, which the window calls too: groups words, and knows the three looks.
  - `loudness_tools.hpp/.cpp`: `level_clips` and `set_loudness`, and what the window calls for the same (plan 25).
  - `face_tools.hpp/.cpp`: `list_faces`, `blur_faces` and `follow_face`; the window calls the last two as well (plan 28 §4.4). `face_areas.hpp/.cpp`: the pure part: which ellipses cover which faces when.
  - `notes.hpp`: puts the notes of a planned edit together.
  - `bulk_cuts.hpp/.cpp`: `cut_silences`, `cut_fillers` and `split_at_shots`. `cut_ranges.hpp/.cpp`: what they share with `get_silences` and `find_fillers`.
  - `library_tools.cpp`: `search_footage` and `get_asset_footage`, for files that are not on the timeline.
  - `frame_tools.cpp`: `view_frames`.
  - `music_tools.cpp`: `get_beats`. Asked for `parts`, it divides a stretch of the timeline into that many parts on beats.
  - `highlight_tools.cpp`: `find_highlights`. Asked for `length_ms`, it gives source ranges of that length.
  - `perception_specs.hpp`: declares one `<tool>_spec()` per tool, for the list. `perception_common.hpp`: what these files share. Only they include it (slow to compile).

## How it fits in
Talks to the model through `src/model/`. Edits only through `src/operations/registry.hpp`. Knows no media files: it reads the index from `src/footage/` and gets frames through `FrameSource`.

## Gotchas
- `run_agent` blocks. Call it off the UI thread, with a copy of the document.
- The prompt and tools are no longer the web app's. The web app's own tools and their answers must still match it, down to the JSON text (`json_text`); `tests/agent_test.cpp` checks that.
- Times are timeline ms everywhere except in `search_footage`, `get_asset_footage`, `find_highlights` and the library summary, whose fields are called `source_…`.
- Projects with more than 60 clips, texts and shapes are never sent whole: `get_project` gives an outline, and edits answer with `changes` instead of `project`.
- **Captions never reach the model one by one.** The project shows their number and look, an edit counts the changed ones, and the prompt to revise shortens `add_captions`. `find_texts` lists them in pages. A new view of the project must leave them out too.
- The planned edits (`cut_silences`, `cut_fillers`, `split_at_shots`, `make_captions`, `level_clips`, `set_loudness`, `blur_faces`, `follow_face`) are the one exception to rule 3 of the root AGENTS.md (one tool call, one operation): the app works out the places, and the document gets ordinary operations (D-023, D-040, D-043).
- `PlannedEdit::made` names the part of the answer that says what was made: `captions`, `loudness`, `faces`.
- **A face that should be blurred is never uncovered** (D-P28-3). In `face_areas.cpp` round so that an area is rather too large or too long, and test it frame by frame through `scene_at`, as `face_test.cpp` does.
- The views have `shapes` only if there are any, so that projects without them look as before.
- `get_silences` and `find_fillers` differ from the web app's: at most 100 ranges, and always a `total`.
- A layer can be there in part. Say so in every answer that depends on it (`partly_indexed`): "nothing found" is only true for what was indexed.
- Models are bad at arithmetic over many numbers: cutting to a song failed until `get_beats` and `find_highlights` calculated the ranges. Let a tool calculate.
- No code or prompt may depend on which model is used.
- A new tool needs its words in `activity_of` (`progress.cpp`); a test says so. A model's own sentence replaces them, but small models don't write one, so never rely on it. Asking for it in the prompt made results worse (D-049).
- `AgentResult::usage` is exact unless `estimated`. The number in `AgentProgress` is only for show: new tokens without cached ones (D-051), partly an estimate, and it never goes back.
- A streamed tool's id can arrive before its name. Recheck its activity when the name arrives, even if the number of calls hasn't changed.
- Old frames leave the conversation, except with a server that checks it (`LlmResponse::blocks`).
- One deliberate difference: placeholders in the prompt are replaced in one pass. Python replaces them one after another, so a project that contains the text `{footage}` gets the log inserted there too.
- The app must not ship a model key (plan 12, D4). The key comes from the user's Settings (`src/app/settings/model_settings`).
- Accents and letters are compared with macOS's Unicode tables, a possible source of differences on another system.
