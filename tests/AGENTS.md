# tests/

## Purpose
GoogleTest suites for the desktop app. Case tables are value-parameterized over JSON files.

## Contents
- `layers_test.cpp`: which folder of `src/` may include which.
- `document_json_test.cpp`: every fixture loads and writes exactly as the web app does; every rejected document is rejected; the generated schema matches `schemas/document.schema.json`.
- `operation_cases_test.cpp`: runs every case in `cases/operations/`. `OPERATION_CASES_DIR` points it at another folder of case files.
- `operations_test.cpp`: what the cases can't express: param errors and conversions, tool schemas, read tools, invariants.
- `retime_test.cpp`: clips whose speed changes or whose time doesn't run forwards: points, operations, keyframes, frames. Its values are from plan 27 §4.9.
- `line_stretch_test.cpp`: their sound, measured on made-up sources: length, places, pitch, level, clicks.
- `footage_test.cpp`: search, likely mistakes and retakes on hand-made footage.
- `agent_test.cpp`: the tools and their answers against the web app's, the prompt, whole runs and the review round with a scripted model, and what a run does when things fail. Also covers progress when a streamed tool's name follows its id. `AGENT_VIEWS` points it at another views file.
- `stream_parser_test.cpp`: putting streamed answers together, for both kinds of server, however the stream is cut.
- `chat_client_test.cpp`, `claude_client_test.cpp`: the HTTP clients against a small local server, `model_server.hpp`. It can hold back a part of an answer.
- `analysis_test.cpp`: the analyzers on `fixtures/media/`, and the rules for words, shots and captions. No speech model needed.
- `engine_test.cpp`: frame times, the picture store, the ring buffer, colours, and decoding. `PLAYBACK_CLIPS` adds the videos of a folder (`scripts/make_playback_clips.sh`; takes about two minutes).
- `project_test.cpp`: the project file: reopening, undo across reopening, failed writes, a killed writer, locks, moved media, proposals.
- `playback_test.cpp`, `timeline_test.cpp`: the web app's case tables for scene, sound, text layout, snapping and drags, and the commands of `quick_edits`.
- `preview_test.cpp`: the right picture and sound across cuts and layers.
- `sound_test.cpp`: each sound effect on tones and bursts, jumps, speeds, and the mixer: pan, echo, ducking, limiter, loudness. The expected values are those of plan 25 §4.9. In this file a list of tracks or clips is a `Jsons`, because `{x}` alone would be a copy of `x`.
- `processing_test.cpp`: files made from originals (plan 29): recipes and ranges, the calm path, and small files of each kind made for real. What a machine lacks (the voice unit, macOS 15.4) is skipped; so are smooth pictures on a virtual Mac, where macOS says it can make them and fails. So GitHub never tests them.
- `face_test.cpp`: joining and covering faces, `blur_faces` and `follow_face`, checked at every frame through `scene_at`, and Vision on a small video. `FACE_VIDEO=<file>` measures the search.
- `app_made_test.cpp`: making them in the background, their cache, and an export that waits for them.
- Persons (plan 31) are tested in all these suites with outlines made by hand, whose column n is white in picture n, so that a wrong pair is seen. Only `RemembersThatNobodyIsThere` and `MadePerson` use Vision, and skip without it. **Nothing here says how good Vision finds people:** there is no footage of any.
- `made_video.hpp`: writes small videos of gray pictures for tests, also as outlines of persons.
- `drawing_test.cpp`: pictures, effects and texts (also outline, highlight, rotation) drawn by the GPU, without a window. The expected colours of effects were worked out from the formulas in plan 21, those of shapes from the table in plan 24 §4.9, those of masks and the green screen from plan 28 §4.1 and §4.3. `EFFECT_PICTURES=<folder>` saves a picture of each effect, of the first frame of `EFFECT_SOURCE` if given.
- `export_test.cpp`: exported frames match the preview, sound sits right and is as loud as estimated, cancelling leaves nothing.
- `export_formats_test.cpp`: every format, size, part and kind of captions, read back with FFmpeg. `caption_file_test.cpp`: SRT and WebVTT, and which options are refused.
- `app_export_test.cpp`: exporting with options, another size for the project, and caption files, as the window calls them.
- `app_test.cpp`: the classes behind the window: commands, lists, drags, messages.
- `app_agent_test.cpp`: runs, reviews, indexing, settings and the model download, with a scripted model.
- `window_test.cpp`: the real window with mouse and keys. `QT_QPA_PLATFORM=cocoa SCREENSHOTS=<folder>` also saves pictures of it. Keep the hands off the Mac meanwhile: keys are lost while another app is in front.
- `demo_run.cpp`: not a test suite: the script of [DEMO.md](https://github.com/profess/video-editing/blob/ebbc384/DEMO.md), which was deleted later, with the real models, by hand: `demo_run <folder with talk.mp4 and broll.mp4> <results folder>`.
- `editor_fixture.hpp`: an open project with media, a fake Keychain, for the app suites.
- `support.hpp`: JSON and fixture helpers.
- `fixtures/tools.json`, `fixtures/read_tools.json`: the web app's agent tool schemas and read-tool results.
- `fixtures/agent_tools.json`, `agent_views.json`, `agent_revisions.json`: the web app's tool definitions, perception answers and logs, prompts that revise a proposal, and a project to start tests from.
- `fixtures/media/`: small generated files. `expected.json` is what the web app finds in three of them. `beeps_44.mkv` and `beeps_48.mkv` beep every second and have a hole in the sound; `cuts.mkv` has cuts at 4, 7.5 and 11 s and a keyframe every second. Made by `ffmpeg` for plan 10: `clicks.m4a` clicks at 120 BPM, louder in the second half; `tone.m4a` is a tone of 1 s in quiet; `steady.m4a` is a tone of 2.25 s; `moving.mp4` moves between two still parts, with a hard cut. `interlaced.mp4` is `testsrc2` at 50 pictures a second, moved by 5 pixels a picture and woven to 25 with `tinterlace=interleave_top`; `progressive.mp4` is every second of these pictures. `spoken.m4a` is a sentence of macOS's voice Samantha (`say`). `face.mp4` is a NASA portrait (public domain, from scikit-image's example pictures) that moves to the right by 100 pixels a second. How the pictures of plan 24 were made is in a comment of `analysis_test.cpp`.
- `fixtures/web_projects/`: the six projects in the web app's development database. `stored` is the JSON as saved, `loaded` is what the Pydantic model makes of it.
- `fixtures/constructed.json`: the same pairs for what those projects lack (audio tracks, flags, omitted defaults, non-ASCII text).
- `fixtures/rejected.json`: documents the Pydantic model rejects.

## How it fits in
The fixtures and most of the cases come from the web app, which was the reference until plan 18 removed it. They hold the behaviour that was agreed there. The app is the reference now.

## Gotchas
- Suites marked `ONE_PROGRAM` in `CMakeLists.txt` are one test for `ctest`; its output names the cases that failed. Run one case with `build/app/<suite> --gtest_filter='*<name>*'`. Use it for suites of many short tests: starting a program for each took two thirds of all test time.
- A test that plays and wants every picture in time belongs to `ALONE` of its suite in `CMakeLists.txt`: nothing else runs beside it. GitHub's Mac has no Neural Engine, so Vision needs about 0.3 s a picture there: give it videos of a second.
- The app suites must not see the user's key, Keychain or preferences: use `editor_fixture.hpp`.
- **Never regenerate a fixture or a case from the app's output**: that would make every bug the expected value. If behaviour changes on purpose, work out the new value from the plan or decision that asks for it, change only the entries concerned by hand, and name that plan in the commit. What can't be worked out by hand gets a new test, and the old entry is deleted.
- Whole runs with the speech model are not tested here. `plans/results/12-step4-5-agent-analyzers-2026-12-20.md` says what was compared by hand.
- Compare parsed JSON, not text: key order differs.
- Don't add documents from project history: their text overlays contain people's names.
