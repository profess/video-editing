# src/app/

## Purpose
The app: its window, and the classes the window binds to (plan 13 §2.5, §2.6 and §4.2).

## Contents
- `main.cpp`: `editor [project]`; `--playback-test [video]` and `--measure <video>` for the playback test (§4.1), `--measure-cuts <n> <video>` for a project with many cuts (plan 15 §4.8), with `--speed <percent>`, `--transition <type>` and `--seconds <n>` (plan 10), `--effects` (plan 21), and `--captions` (plan 23). `--measure-stills <folder>` does the same with a slideshow of pictures (plan 24). `--measure-backwards <video>`: a clip that runs backwards, and a loop (plan 27). `--persons` and `--fps <n>` (plan 31): cuts out the persons in all clips, in a project of that rate.
- `app_controller`: opens and closes projects, recent projects, files opened from the Finder. Owns what projects share.
- **`editor/`**: the open project: its commands, lists, playback, and adding files.
  - `editor_session`: the open project for the window: selection (several clips, texts and shapes; most of what the window shows is about the one selected last), lists of tracks and history, every edit command. **`edit()` is the only caller of `Project::commit`.** `show_proposal` and `show_drag` show another document without saving it.
  - `caption_import`: captions from an SRT or WebVTT file, as requests for `add_captions`.
  - `playback`: `session.playback` in QML: the playhead, the preview, and what is wrong with the picture.
  - `media_library`: `session.library` in QML: adding files, finding them again, and the state of their index.
  - `timeline_controller`: the mouse on the track area: drags, zoom, scrubbing.
  - `waveform_item`: the sound of a clip as bars, from the loudness layer of its file.
  - `row_model.hpp`, `models`: list models that are given the new rows and work out what changed. QML sees the fields that a row lists in `roles()`.
  - `media_importer`: reads new files on a thread.
  - `attempt.hpp`: runs something that may throw and tells the user if it does.
- **`conversation/`**: the window's side of the agent. The agent itself is `src/agent/`.
  - `agent_controller`: runs the agent on a thread, saves its edits, and gives QML the rows and texts.
  - `conversation`: requests, results, and which proposal is under review. No Qt objects, no thread, and it never changes the project.
- **`background/`**: long jobs with progress.
  - `indexer`: makes footage indexes in the background, one file at a time, saving parts as they come. Its threads have a low priority, so that playback goes first.
  - `speech_model`: downloads the speech recognizer, with checksums.
  - `maker`: makes the files that clips need from their originals, one at a time, also for a proposal and for an export that waits (plan 29 §4.4).
  - `made_storage`: the cache of these files for all projects: its limit, its size, and why some could not be made.
  - `export_controller`: exports on a thread. If files are still being made it waits for them, with the project as it was at the click. It also says what the options would give. `export_settings`: the options from and for QML, and the last ones in the preferences.
- **`settings/`**: settings, key, environment.
  - `model_settings`: server, models and key. The only place that knows them. `environment`: variables, and in development builds the repo's `.env`. `key_store`: the macOS Keychain.
- **`playback_test/`**: only for the playback test.
  - `player_controller`, `measure`: its player and its measurements. `measure_project`: the same for a project with many cuts.
- `qml/`: the window. `Main` has menus and shortcuts, `EditorView` the panels (it opens on the Agent tab; selecting a clip doesn't change the tab). `controls/`: building blocks that know no project, and `Theme`, the web app's colours and sizes. `panels/`: library, inspector (`CanvasSize` the project's size, `ClipProperties` has a clip's speed, picture, look and transition, `ClipSound` its sound, `ClipImprove` what is done to its file, `EffectList` is the list of effects for both picture and sound, `MaskEditor` the area of a crop or of an effect, `TextProperties` the look of one or more texts, `ShapeProperties` that of shapes), preview (`MaskOutline` draws the edge of the selected mask over it, to be dragged), history. `timeline/`, `conversation/`, `dialogs/`: these parts of the window. All files are one QML module, so none needs an import.
- `icons/`: lucide icons (ISC license, included).

## How it fits in
Built only with the CMake option `EDITOR_APP`. Everything but `main.cpp`, `measure.cpp` and `measure_project.cpp` is the library `editor_ui`, so `tests/app_test.cpp`, `app_export_test.cpp`, `app_agent_test.cpp` and `window_test.cpp` can use it.

## Gotchas
- **What a command does** is worked out in `src/timeline/quick_edits`. `EditorSession.can` says which are possible, for menus and buttons. Keys that edit are `EditKey` in `Main.qml`: off while a text field has the focus or a proposal is shown.
- With several clips selected, a change goes to all on the same kind of track. `EffectList` then sends only the effect that changed (`add`, `remove`), so that the others stay.
- With one clip `EffectList` sends the whole list with `was`, the present place of each effect. Without it an effect would get the mask of another.
- `shownMask` is a place in the list of effects, so whatever changes the order sets it to -1.
- `changeMask` sends the soft edge and `inverted` alone, without areas, if the mask moves or has several areas. Otherwise its places would be lost.
- For a person `changeMask` sends only the shape and `inverted`. Another shape after it begins with the usual place.
- `EditorSession.captions` says for the window whether captions can be made and why not. `makeCaptions` uses `plan_captions` of `src/agent/tools`, so the dialog and the agent give the same.
- `matchLoudness`, `loudness` and `setLoudness` use `src/agent/tools/loudness_tools`, because this folder may not include `src/footage/`. The dialog asks for the loudness only while it is open.
- `blurFaces` and `followFace` use `src/agent/tools/face_tools` in the same way; the window shows what the tool says, also "please check". `AppController` tells the session and the library whether finding faces is switched off (`set_faces_off`).
- `changeText` sends text and times through `update_text` for the text selected last, and `style` through `set_text_style` for all selected texts.
- `changeShape` sends times and the kind for the shape selected last, and `style` for all selected shapes, as one edit. Sizes of shapes have decimals: `generic` in `editor_session.cpp` keeps them, and a `ValueSlider` shows them if it has `decimals`.
- On overlay tracks a click on the only selected item selects the next one under it, and a drag takes the selected one. Otherwise one of two equal shapes could never be reached.
- `ExportController.describe` is about the saved document; `canvasWidth` and `canvasHeight` of the session are about the one shown, which can be a proposal with another size.
- After an edit select with `select_first`: with `overwrite` the last new id can be the rest of the clip that was cut.
- `changeTransition` resets what isn't sent. So `ClipTransition` sends all settings with a change of one, and only the length with another type.
- `WaveformItem` covers only the visible part of a clip, or an hour at a large zoom would be a texture of 100,000 pixels.
- `ValueSlider` sets a value, or a keyframe at the playhead if the property has some. It saves when it is let go, not while it moves.
- The amount of an effect is animated under the name `effect_amount:<place in the list>` in `selection.animated` and `setKeyframe`. While the clips selected together have such keyframes, the slider is `frozen`.
- In `EffectList` the model of each `Repeater` is a number. A list would be a new one at every movement of the playhead if the clip has keyframes, and a slider being dragged would be lost.
- `ClipTime` shows and changes how time runs in a clip. `selection.speeds` is empty at one constant speed; only then `ClipProperties` shows the slider.
- `Playback` gives the document with only the solo tracks to the preview, but takes length and notes from the whole one. Otherwise soloing a short track would move the playhead.
- `show_made` shows the document again with the made files that are there now. The maker calls it when one is ready, but not while playing, or the picture would jump.
- `MadeFilesMaker.revision` is what QML bindings on `stateOf` depend on.
- `MadeFilesMaker.settled`: where the picture could not be made, the original is shown, so the outline of the persons is that of the original. Everything that asks which files are needed or there goes through it.
- An export never offers the original for an outline that could not be made: that would show the background. It names the clips instead and can select them.
- The maker leaves a file alone while `Indexer::wants` it, because the agent waits for the index.
- `EditorSession` declares `library_` and `playback_` after `project_`, because `library_` points to it.
- Name no subfolder like a folder of `src/`: `src/app` comes before `src` on the include path, so `app/agent/x.hpp` would hide `agent/x.hpp`.
- A new subfolder with a `QML_ELEMENT` class goes into the include paths of `editor_ui` in `CMakeLists.txt`, because Qt's generated code includes headers by their bare name.
- The document stays on the UI thread. Threads get copies and answer with queued calls; destructors stop their thread and wait for it. That takes up to two seconds while speech is being recognized.
- What a run is doing (`activity`, `tokens`, `elapsedSeconds`) are properties of `AgentController`, not of the turn's row: a changed row compares whole documents. The run's thread only stores its newest state; the clock takes it over 4 times a second.
- The brief is saved when its box loses the focus or is closed.
- While a proposal is shown nothing can be edited: `edit()` refuses.
- An agent result commits only if the project's version is still the one it started from. Otherwise it stays in the conversation as out of date.
- The key must never reach preferences, the project file, logs or messages. Tests pass a fake `KeyStore`: `keychain()` is the user's real one.
- `EDITOR_DEV_ENV` builds in the path of the repo's `.env`. The preset `app` has it on; `app-release` and the package must not.
- `~Indexer` delivers the calls its thread queued last; otherwise the newest part would be lost on closing.
- Clips outside the visible part of the timeline are `visible: false`. Without that, 1,000 clips cost 9 % of the pictures while playing.
- Rows are kept by id. A clip that goes to another track gets a new QML item, so the mouse belongs to the whole track area and not to the clips.
- Without a display (tests with the platform `offscreen`) the preview draws nothing.
- For measuring playback: macOS stops drawing a covered window, so measuring keeps it on top. The frame numbers and clicks exist only in the clips of `scripts/make_playback_clips.sh`. "Drawn" is when Qt hands over the frame; the screen shows it up to two refreshes later.
