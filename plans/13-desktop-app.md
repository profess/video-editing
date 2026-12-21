# 13: The desktop app

**Status: DRAFT, 2026-12-20.** Scope, order and the decisions in §5 are agreed. Stage 1 (§4.1) is ready to build. Each later stage gets its details filled in here before it is built. Nothing is implemented yet.

Builds on [12-desktop-migration.md](12-desktop-migration.md), whose decisions are cited as "12 D5" and so on. The C++ document, operations, agent and analyzers exist already (12 D10, `desktop/src/`).

## 1. Problem

The desktop app has its core but no window, playback, project files or export. This plan brings everything the web app does today to one native Mac app.

**Done when** every step of [DEMO.md](../DEMO.md) (S1 to S7) works in the app, and every line of the checklist in §6 is ticked. New features ([10-editing-toolkit.md](10-editing-toolkit.md)) wait until then.

**Not included:** Windows or Linux, importing web projects, preview copies of media (proxies), notarization, and the gateway server.

## 2. Technical plan

### 2.1 Layers

| Folder in `desktop/src/` | Job | May use |
|---|---|---|
| `document`, `operations`, `footage`, `agent`, `media`, `analysis` | exist | as today |
| `planner/` | port of `compositor/src/`: which picture, text and sound belong at each frame | plain C++ |
| `project/` | the open project: document, undo history, media list, saving | plain C++, SQLite from macOS |
| `engine/` | decode, draw, play sound, export | Qt Gui (RHI), Apple headers, FFmpeg |
| `app/` | `main`, Qt objects and list models that QML binds to, background work | Qt |
| `app/qml/` | the window. No editing rules here | QML |

Dependencies point upwards in this table: a layer may use those above it, never those below.

### 2.2 The open project

`Project` replaces the web's edit service and lives on the UI thread. It holds the document and a version number that every change raises.

- `commit(actor, operations)` applies a group of operations with `apply_operation`, all or nothing, and stores one history entry with the document before and after. **This is the only way to edit**, for the UI and the agent.
- `undo()` and `redo()` move through those entries. An agent run is one entry.
- `apply_proposal()` commits a reviewed proposal if the version is still the one it was made for.
- Other threads get a copy of the document, never the live one (12 D9).

**While dragging**, the timeline runs the real operation on a copy and draws the result. The web app has a second implementation of the make-room rule for this (`geometry.ts`); the desktop app doesn't need one.

### 2.3 The project file

One file the user can put anywhere. Inside it is an SQLite database: the document as JSON (the web's format), the media list, the undo history and the footage index.

- **Every edit is saved at once**, as in the web app, so there is no Save command and a crash loses nothing. "Duplicate Project…" replaces "Save As".
- **Media stays where it is.** The file stores each path twice, relative to the project file and absolute, with the file's size and modification time. The relative path is tried first, so a folder with the project and its media can be moved.
- **A file that can't be found** shows as missing in the library, and black in the preview. "Locate…" lets the user pick it; one with a different duration or without the needed picture or sound is refused. Export is blocked and names the missing files.
- SQLite must use its rollback journal, not WAL, so that a closed project is really one file.
- Opening a project that another window or copy of the app has open is refused.
- A format number in the file. A file made by a newer app is refused with a clear message.

### 2.4 Playback engine

Follows 12 D5, D6, D7, D9 and D12.

- **Planner:** `scene_at`, `audio_plan`, `contain_rect` and `text_layout`, tested with the existing `compositor/cases/*.json`.
- **Decoding:** FFmpeg reads the file and VideoToolbox decodes it; FFmpeg's software decoder is the fallback. One decoder per clip. Pictures go to Metal without a copy.
- **Drawing:** one routine draws the planner's layers through Qt's RHI: for the preview into the window, for export into an offscreen texture.
- **Sound:** a mixer thread fills a ring buffer that the Core Audio callback reads. **The sound is the clock**; pictures follow it and may be dropped. Without sound in the project, silence is played, so there is always one clock.
- **Paused:** the exact frame is shown. While scrubbing, only the newest position matters and older requests are dropped.
- **Export:** every frame is drawn and encoded with VideoToolbox H.264, 192 kbit/s AAC at 48 kHz, BT.709, MP4, as the web app makes. It works on a copy of the document, on its own thread.

### 2.5 The window

Same layout as the web app: library left, preview in the middle, inspector and agent tabs right, timeline below, resizable. What becomes Mac-like:

- a menu bar with every command and its shortcut;
- file dialogs, and dropping files from the Finder;
- a start window with recent projects instead of the projects page;
- the window title shows the project's name.

QML binds to objects in `app/`: `EditorSession` (project, selection, playhead, zoom, snapping, solo, review state), and list models for tracks, media, history and agent turns. Rules that can be tested without a window belong in C++, not in QML.

### 2.6 The agent in the app

- `run_agent` runs on a background thread with a copy of the document and its version. One run at a time.
- **Normal:** if the project hasn't changed, the result is committed as one agent entry. If it has, nothing is applied: the result is kept as an "out of date" proposal that can be re-run. (The web app throws it away.)
- **Plan:** the proposal is shown and nothing is saved until Apply. The Proposed view is read-only.
- Runs and analysis need a way to be stopped, for closing a project and quitting. `run_agent` has none yet (D-005).
- Indexing starts when media is added, one file at a time.

### 2.7 API key

**For now** the app reads `NRP_API_KEY`, `NRP_BASE_URL` and the model names from the environment, or in development builds from the repo's `.env`. The code that reads `.env` is compiled in only with the CMake option `EDITOR_DEV_ENV`. A build for other people must not have it on, and no build may contain the key itself (12 D4).

**Later, needed before anyone else uses the app: the user sets their own API key.**

- A Settings window with the key, the server address and the model, and a "Test" button.
- The key is kept in the macOS Keychain, never in the project file, in preferences or in logs.
- Without a key everything works except the agent and shot captions; the agent panel says so and links to Settings.
- With this, the gateway of 12 D4 may not be needed at all. Decide that when building it.

So that it can be added without rework, the settings are read in one place (`app/model_settings`), and the agent and analyzers get them passed in.

## 3. Stages

Each stage ends with something to open and try, and with its tests, docs and results.

| # | Stage | You can then | Done when |
|---|---|---|---|
| 1 | Playback test | play and scrub one video in a window | the pass marks in §4.1 are met |
| 2 | Open, edit, save | make a project, add media, edit on the timeline, undo, reopen it | S1 and S6 work, with a preview of the current frame |
| 3 | Playback | play the whole timeline | sound in sync, several layers, text, hide, mute, solo |
| 4 | Manual editing | do every edit the web app has | all lines "4" in §6 |
| 5 | Export | get an MP4 | S7 works; chosen frames match the preview |
| 6 | Agent | use Normal and Plan mode | S2 to S5 work |
| 7 | Finish | hand over an `.app` | all of §6 ticked, `DEMO.md` run twice without a fault |

**Before stage 6:** the evaluation with the real model (12 §3.1; 4 of 5 demo chains). It can run any time.

## 4. Detailed implementation

### 4.1 Stage 1: playback test

**Goal:** prove 12 D5 and D7 (own engine, no proxies) before building on them.

**Setup**
- Qt **6.10.3** in `~/Qt`: `uvx --from aqtinstall aqt install-qt mac desktop 6.10.3 clang_64 -O ~/Qt -m qtshadertools`. The presets find it through `QT_ROOT`. Qt is linked dynamically (12 D2).
- A CMake option for the app, so the core still builds and tests without Qt.

**Build:** `src/engine/` (decoder, frame queue, video item) and `src/app/` (`main`, one window). The window has the picture, play/pause and a scrub bar. One video at a time, no project. If the test passes, this code is the base for stages 2 and 3.

- `VideoDecoder`: opens a file, seeks to the key frame before a time, decodes to the frame wanted. A source frame number becomes a time at the file's nominal rate, and the decoder returns the frame closest to it (12 D12).
- The picture is drawn in a `QQuickRhiItem`. VideoToolbox pictures become Metal textures through `CVMetalTextureCache`; a shader turns YUV into BT.709 RGB, and applies rotation and the simple HDR tone mapping.
- Sound in this stage: the file's own track, through the ring buffer of §2.4, as the clock.
- `--measure <file>`: plays 20 s, makes 50 random seeks, scrubs for 10 s, and prints JSON.

**Clips,** made by a script, not committed: 4K60 HEVC; 4K H.264 with a key frame every 5 s; variable frame rate; 10-bit HLG; rotated. Real phone clips too, if we have some, because generated ones are easier to decode.

**Pass marks,** on the M1 Pro, in a release build:

| Measure | Pass |
|---|---|
| 4K60 HEVC, 20 s of playback | less than 1 % of frames dropped |
| Seek in the 5 s key-frame clip, slowest of 50 | the right frame within 250 ms |
| Scrubbing the same clip | at least 15 new pictures per second |
| Sound against picture | within 40 ms |
| Frame shown after a seek | the same frame that `grab_frame` finds, for all five clips |

Results go to `plans/results/13-stage1-playback-<date>.md`.

**If it fails:** first find out which part is slow. If the approach itself can't reach the marks, try AVFoundation under our planner (12 §4, engine C) before starting stage 2's preview.

### 4.2 Stage 2: open, edit, save

To detail before building. Settled so far: §2.2, §2.3 and §2.5. Ports: `geometry.ts` (scales, snapping, ruler; not `makeRoom`) with its test table, and the web's order of operations for a head trim (`trim_clip`, then `move_clip`, in one group). Tests: `Project` against a temporary file, including a kill during a write.

### 4.3 Stages 3 to 7

To detail before building. Known questions:

| Stage | Question |
|---|---|
| 3 | How many layers play live, and what is shown beyond that (the web app: 6, then a placeholder); size of the frame cache |
| 3 | Text is measured by Qt instead of the browser. The font (DejaVu Sans) and layout rules stay; how far may it differ? |
| 5 | The VideoToolbox quality setting that matches x264 at CRF 18. Measure it |
| 6 | Where the speech models (490 MB) come from: download in the app with progress and a checksum, into Application Support |
| 7 | App name, icon and the project file's extension |

## 5. Decisions

| # | Topic | Decision | Reasoning |
|---|---|---|---|
| 13-a | Scope | What the web app does today, then new features | 12 D13, widened from the demo to everything in §6 |
| 13-b | Look | The web app's layout, with Mac menus and dialogs | Porting and redesigning at once would hide mistakes in either |
| 13-c | Project file | One file, media stays in place, every edit saved | D-010 |
| 13-d | API key | From `.env` for now; set by the user later | D-011 |
| 13-e | Web projects | No import | They are test projects. The format stays the same, so a converter remains possible |
| 13-f | Order | Playback test first, agent late | The engine is the largest risk. The agent needs the timeline, preview and undo to show its work |
| 13-g | Qt version | 6.10.3, replacing 6.8 LTS in 12 D16 | D-009 |
| 13-h | Edits during a Normal agent run | Allowed; the agent's result is kept as out of date | Losing a finished result is worse than asking for a re-run |

## 6. Checklist

What the web app does, with the stage that brings it.

**Projects and media**
- [ ] 2 Create (name, size presets, frame rate), open, delete; recent projects
- [ ] 2 Add video and audio-only files by dialog and by drop; refuse others with a reason
- [ ] 2 Library rows: name, duration, size, rate, audio-only mark
- [ ] 2 Add to the timeline by drag (outline, others make room, new track) and by button
- [ ] 6 Index badge per file with details per layer, and Retry

**Timeline**
- [ ] 2 All tracks, clips and text; ruler; zoom with ⌘ and scroll; selection
- [ ] 2 Drag to move, also to other tracks; trim at the edges; Shift for ripple trim
- [ ] 2 Snapping, with a switch; always whole frames
- [ ] 2 Playhead: click, drag on the ruler or its head
- [ ] 2 Split, delete, ripple delete
- [ ] 4 Tracks: add, rename, reorder, delete, lock, sync lock
- [ ] 3 Hide, mute, solo

**Preview**
- [ ] 2 Exact picture when paused
- [ ] 3 Playback with sound, several layers and text; play, pause, step, start, end
- [ ] 3 Says when media is missing or can't keep up

**Inspector, history, shortcuts**
- [ ] 4 Clip: start, in and out, ripple switch. Text: content, start, duration, size, position, colour, background
- [ ] 4 Time fields take `m:ss.mmm` or seconds; Esc restores; one undo step per change
- [ ] 2 Undo and redo
- [ ] 4 History list with You and Agent, undone entries dimmed
- [ ] 4 Shortcuts as in the web app's list, and the list itself (without "Alt + drag", which the web app no longer has)

**Agent**
- [ ] 6 Normal and Plan mode, Shift+Tab, ⌘Enter, example prompts, conversation
- [ ] 6 What it did in plain words; Undo agent edit; "Undone"
- [ ] 6 Review: Current and Proposed, list of changes, Apply, Revise, Re-run, Discard, out of date
- [ ] 6 Proposed view is read-only
- [ ] 6 Clear messages for each failure; Retry

**Export**
- [ ] 5 Progress, choose where to save, show in Finder. New: cancel, because quitting must be able to stop it
- [ ] 5 Names what blocks it: empty project, missing media

**Dropped, because a desktop app doesn't need it:** uploads and their size limit, proxies and intermediates, the renderer service, the job server and polling, version conflicts between browser tabs, the connection indicator, download links.

## 7. Alternatives

| Alternative | Why not |
|---|---|
| Copy media into the project | Safer against moved files, but doubles the disk use of large videos. Could become an optional "Collect media" command |
| Project as a plain JSON file | Easy to read, but every edit would rewrite the history and index too, and a crash during a write could damage it |
| Project as a folder (bundle) | Several files to keep consistent; one database does that itself |
| Build the window first, the engine later | Quicker to show, but if the engine fails its test, the preview and media handling are redone |
| Agent right after stage 2 | Its results couldn't be played or reviewed properly |
| Qt SQL for the project file | Would tie the project code to Qt; the SQLite in macOS does the same from plain C++ |

## 8. Risks

- **Playback speed** (stage 1 tests it). Many layers of 4K at once are only tested in stage 3.
- **Sound and picture drifting apart** in long or variable-rate recordings.
- **Two versions of the drawing rules** until the web app is retired. The shared cases guard the planner, not the pixels.
- **The agent with the real model** has not been evaluated in C++ yet.
