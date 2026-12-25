# src/app/

## Purpose
The app: its window, and the classes the window binds to (plan 13 §2.5, §2.6 and §4.2).

## Contents
- `main.cpp`: `editor [project]`; `--playback-test [video]` and `--measure <video>` for the playback test (§4.1).
- `app_controller`: opens and closes projects, recent projects, files opened from the Finder. Owns what projects share.
- `editor_session`: the open project for the window: lists, selection, playhead, every command. **`edit()` is the only caller of `Project::commit`.** `show_proposal` and `show_drag` show another document without saving it.
- `timeline_controller`: the mouse on the track area: what is under it, drags, zoom, scrubbing.
- `agent_controller`: the conversation with the agent: runs on a thread, reviews, Undo agent edit.
- `indexer`: makes footage indexes in the background, one file at a time.
- `model_settings`: server, models and key. The only place that knows them. `environment`: variables, and in development builds the repo's `.env`. `key_store`: the macOS Keychain.
- `speech_model`: downloads the speech recognizer, with checksums.
- `media_importer`, `export_controller`: probing files and exporting on threads.
- `row_model.hpp`, `models`: list models that are given the new rows and work out what changed.
- `player_controller`, `measure`: only for the playback test.
- `qml/`: the window. `Main` has menus and shortcuts, `EditorView` the panels, `Theme` the web app's colours and sizes.
- `icons/`: lucide icons (ISC license, included).

## How it fits in
Built only with the CMake option `EDITOR_APP`. Everything but `main.cpp` and `measure.cpp` is the library `editor_ui`, so `tests/app_test.cpp`, `app_agent_test.cpp` and `window_test.cpp` can use it.

## Gotchas
- The document stays on the UI thread. Threads get copies and answer with queued calls; destructors stop their thread and wait for it. That takes up to two seconds while speech is being recognized.
- The brief is saved when its box loses the focus or is closed.
- While a proposal is shown nothing can be edited: `edit()` refuses.
- An agent result commits only if the project's version is still the one it started from. Otherwise it stays in the conversation as out of date.
- The key must never reach preferences, the project file, logs or messages. Tests pass a fake `KeyStore`: `keychain()` is the user's real one.
- `EDITOR_DEV_ENV` builds in the path of the repo's `.env`. The preset `app` has it on; `app-release` and the package must not.
- Rows are kept by id. A clip that goes to another track gets a new QML item, so the mouse belongs to the whole track area and not to the clips.
- Without a display (tests with the platform `offscreen`) the preview draws nothing.
- For measuring playback: macOS stops drawing a covered window, so measuring keeps it on top. The frame numbers and clicks exist only in the clips of `scripts/make_playback_clips.sh`. "Drawn" is when Qt hands over the frame; the screen shows it up to two refreshes later.
