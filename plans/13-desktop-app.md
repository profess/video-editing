# 13: The desktop app

## Plan tracking

| Field | Value |
|---|---|
| kind | master |
| status | implementing |
| goldfish | needs-retest |
| reviewed_revision | not-recorded |
| review_evidence | Legacy review history is described below; no reviewed revision or standalone goldfish report is recorded. |
| blocked_by | none; open checks are in the tracking table. |
| next_action | Run `demo_run` with the real models, then settle the open points of stage 1. |

**Status: all stages are built, 2026-12-22.** The user asked for the whole plan to be implemented; stages 3 to 8 were built without a detailed design or goldfish review first. What was built, and where it differs from the design below, is in §4.3. Still open: some stage 1 pass marks, the evaluation bar of stage 6, the checks by hand, and the app's name.

**Since plan 18** the web app is gone (tag `web-final`), and this app is at the top of the repo: `desktop/src/` is `src/`, `compositor/cases/` is `tests/cases/playback/`. The `planner/` below is now `src/playback/` (D-026).

Builds on [12-desktop-migration.md](completed/12-desktop-migration.md), whose decisions are cited as "12 D5" and so on. Where the two differ, this plan applies. The C++ document, operations, agent and analyzers exist already (12 D10, `src/`).

## 1. Problem

The desktop app has its core but no window, playback, project files or export. This plan brings everything the web app does today to one native Mac app.

**Done when** every step of [DEMO.md](https://github.com/profess/video-editing/blob/ebbc384/DEMO.md) (S1 to S7) works in the app, and every line of the checklist in §6 is ticked. New features ([10-editing-toolkit.md](../plans/10-editing-toolkit.md)) wait until then.

**Not included:** Windows or Linux, importing web projects, preview copies of media (proxies), the gateway server, and notarization (D-018). The user's own API key comes after parity, in stage 8.

## 2. Technical plan

### 2.1 Layers

| Folder in `src/` | Job | May use |
|---|---|---|
| `document`, `operations`, `footage`, `agent`, `media`, `analysis` | exist | as today |
| `planner/` | port of `compositor/src/`: which picture, text and sound belong at each frame | plain C++ |
| `timeline/` | snapping, and what a drag on the timeline means as operations | plain C++ |
| `project/` | the open project: document, undo history, media list, saving | plain C++, SQLite from macOS |
| `engine/` | decode, draw, play sound, export | Qt Gui and Qt Quick (only for the video item), Apple headers, FFmpeg |
| `app/` | `main`, Qt objects and list models that QML binds to, background work | Qt |
| `app/qml/` | the window. No editing rules here | QML |

Dependencies point upwards in this table: a layer may use those above it, never those below.

### 2.2 The open project

`Project` replaces the web's edit service and lives on the UI thread. It holds the document and a version number that every change raises.

- `commit(actor, operations)` applies a group of operations with `apply_operation`, all or nothing, and stores one history entry with the document after it; the entry before it holds the document before (§4.2). **This is the only way to edit**, for the UI and the agent.
- **Agent edits are replayed with their recorded ids** (`AppliedOperation::created_ids`), because later operations refer to items that earlier ones created. `commit` takes them as an optional list per operation. It refuses the group if an operation wants more or fewer ids, or if the result differs from the agent's document. `apply_proposal()` does the same.
- `undo()` and `redo()` move through those entries. An agent run is one entry. The history, including undone entries, is still there after reopening the project.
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

- **Planner:** `scene_at`, `audio_plan`, `contain_rect` and `text_layout`, tested with the web app's cases. Those for the first two are in `compositor/cases/*.json`. Those for the other two are still TypeScript (`compositor/test/fit_text.test.ts`): move them to JSON there first, so both versions read the same file.
- **Decoding:** FFmpeg reads the file and VideoToolbox decodes it; FFmpeg's software decoder is the fallback. One decoder per clip. Pictures go to Metal without a copy.
- **Times** count from the start of the file (D-007), so its start time is added when a frame number becomes a timestamp. The nominal rate of a variable-rate file is the one `probe` reports.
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

**For now** the app reads `NRP_API_KEY`, `NRP_BASE_URL` and the model names from the environment, or in development builds from the repo's `.env`. The code that reads `.env` is compiled in only with the CMake option `EDITOR_DEV_ENV`, which also stores the repo's path, because an app started from the Finder gets no shell variables. A build for other people must not have it on, and no build may contain the key itself (12 D4).

**Stage 8, needed before anyone else uses the app: the user sets their own API key.**

- A Settings window with the key, the server address and the model, and a "Test" button.
- The key is kept in the macOS Keychain, never in the project file, in preferences or in logs.
- Without a key everything works except the agent and shot captions; the agent panel says so and links to Settings.
- With this, the gateway of 12 D4 may not be needed at all. Decide that when building it.

So that it can be added without rework, the settings are read in one place (`app/model_settings`), and the agent and analyzers get them passed in.

## 3. Stages

### Stage tracking

This table separates implementation from review. Existing source work does not prove acceptance checks passed. Update each row with evidence as work finishes; the old stage descriptions below remain the scope reference.

| Stage | Status | Goldfish | Next action |
|---|---|---|---|
| 1 Playback test | implementing | needs-retest; historical whole-plan reviews have no revision/scope record | Measured, [not passed yet](results/13-stage1-playback-2026-12-22.md): find out why single seeks time out, measure `long_gop`, repair the frame-number check. |
| 2 Open, edit, save | implementing | not-recorded for what was built | Built, tests pass. Check the lines "2" of §6 by hand. |
| 3 Timeline playback | implementing | not-recorded | Built, tests pass. Check by hand, with several 4K layers. |
| 4 Manual editing | implementing | not-recorded | Built, tests pass. Check by hand. |
| 5 Export | implementing | not-recorded | Built, tests pass; [quality measured](results/13-stage5-export.md). Check with phone footage. |
| 6 Agent integration | implementing | not-recorded | Built, tests pass with a scripted model. With `gemma4-12b` the demo chain passed 3 of 5 runs; the bar is 4. Both failures were the B-roll step, and one of them also happened once with the web agent. Repeat with more runs; a comparison was cut off by a network failure. |
| 7 Finish | implementing | not-recorded | Built; the disk image starts without Qt installed. Run `demo_run` and `DEMO.md` twice (not done), choose name and icon. |
| 8 Own key | implementing | not-recorded | Settings and Keychain are built, tests pass. Check by hand with a real key. |


Each stage ends with something to open and try, and with its tests, docs and results.

| # | Stage | You can then | Done when |
|---|---|---|---|
| 1 | Playback test | play and scrub one video in a window | the pass marks in §4.1 are met |
| 2 | Open, edit, save | make a project, add media, edit on the timeline, undo, reopen it | S6 works, and S1 except for the "Indexed" badges, with a preview of the current frame |
| 3 | Playback | play the whole timeline | sound in sync, several layers, text, hide, mute, solo |
| 4 | Manual editing | do every edit the web app has | all lines "4" in §6 |
| 5 | Export | get an MP4 | S7 works; chosen frames match the preview |
| 6 | Agent | use Normal and Plan mode | S2 to S5 work |
| 7 | Finish | start it like any Mac app (team only: built with `EDITOR_DEV_ENV`) | all of §6 ticked, `DEMO.md` run twice without a fault |
| 8 | Own key | use the agent with your own key | Settings with the user's own key (§2.7). Not part of "what the web app does" |

**Before stage 6:** the evaluation with the real model (12 §3.1; 4 of 5 demo chains). It can run any time.

## 4. Detailed implementation

### 4.1 Stage 1: playback test

**Goal:** prove 12 D5 and D7 (own engine, no proxies) before building on them.

**Setup**
- Qt **6.10.3** in `~/Qt`: `uvx --from aqtinstall aqt install-qt mac desktop 6.10.3 clang_64 -O ~/Qt -m qtshadertools`. Linked dynamically (12 D2). Checked 2026-12-20: a small app with a `QQuickRhiItem`, a shader and a `CVMetalTextureCache` builds with Command Line Tools only and runs on Metal.
- CMake option `EDITOR_APP`, off by default, so the core still builds and tests without Qt. Two new presets turn it on and take Qt from the environment variable `QT_ROOT` (`~/Qt/6.10.3/macos`): `app` (debug) and `app-release`.

**Build**
- `src/engine/`: the decoder, the frame queue, the sound output, and the video item (a `QQuickRhiItem`).
- `src/app/`: `main` and one window with the picture, play/pause and a scrub bar. One video at a time, no project. If the test passes, this code is the base for stages 2 and 3.

How it works:
- `VideoDecoder` opens a file, seeks to the key frame before a time, and decodes to the wanted frame. The chain is: time → frame number at the nominal rate (rounded, halves up) → that frame's time at the nominal rate → the frame of the file with the closest timestamp, the earlier one if two are equally close (12 D12). `grab_frame` follows another rule (the first frame at or after a time), so it is no reference here.
- **While seeking**, the nearest picture that is ready is shown at once and replaced when the exact one arrives.
- Decoded frames around the playhead are kept, so that stepping and scrubbing backwards don't decode the same stretch again.
- VideoToolbox pictures become Metal textures through `CVMetalTextureCache`. A shader turns YUV into RGB with the matrix and range the file states; without that, BT.709 for a height of 720 or more, else BT.601, limited range. It also applies rotation. HLG and PQ are mapped to SDR with the BT.2390 curve; how good that looks is judged by eye in this stage.
- Sound: the file's own track through the ring buffer of §2.4, as the clock.

**Clips,** made by `scripts/make_playback_clips.sh` and not committed. Each picture has its frame number drawn in as black and white blocks that a program can read, and each clip has a click every second at a white flash.

All are 30 s long.

| Clip | Key frames, bit rate | What it stands for |
|---|---|---|
| `phone`: 4K60 HEVC | 1 s, 50 Mbit/s | an ordinary phone video |
| `long_gop`: 4K30 H.264 | 5 s, 50 Mbit/s | screen recordings and web downloads |
| `vfr`: 1080p H.264, by turns one second at 30 and one at 24 frames per second | 1 s, 15 Mbit/s | phones in low light |
| `hlg`: 4K30 HEVC, 10-bit HLG | 1 s, 50 Mbit/s | HDR phone video |
| `rotated`: 1080p30 H.264, 90° | 1 s, 15 Mbit/s | upright phone video |

Real phone clips too, if we have some, because generated ones are easier to decode. They have no frame numbers or clicks, so only dropped frames, seek times and scrubbing are measured on them. Those are reported, and don't decide the result.

**Measuring:** `--measure <file>` handles one file and prints JSON. It plays 20 s, makes 50 seeks to random times (always the same ones), then drags the playhead forwards and back over 10 s of video, 10 s each way.

**Pass marks,** on the M1 Pro, in the `app-release` build. The first three are for `phone`.

| Measure | How | Pass |
|---|---|---|
| Dropped frames | frames of the file that were never drawn, out of those due | less than 1 % |
| Seek | time from the request until a picture from the target's key-frame interval, and until the exact one, is drawn | a picture within 250 ms every time; the exact frame within 600 ms every time |
| Scrubbing | different pictures drawn per second | at least 15 |
| Seek in `long_gop` | the same | a picture within 250 ms; the exact frame within 2.5 s |
| Sound against picture, all clips | time of a flash being drawn against its click leaving the mixer, with the output delay that Core Audio reports | within 40 ms |
| Exact frame, all clips | the number read from the picture, against the one the chain above gives from the list of all timestamps in the file | equal for all 50 seeks |

**Why the exact frame takes longer than 250 ms:** all frames since the last key frame must be decoded first. Measured on this Mac with the `ffmpeg` tool, start-up included: 150 frames of 4K H.264 take 2.2 s in hardware and 1.2 s in software, and 300 frames of 4K HEVC take 2.7 s in hardware. No engine on this Mac avoids that, AVFoundation included.

**Tests:** frame number to timestamp, choice of the closest frame, and the ring buffer have unit tests. The decoder is tested on the small files in `tests/fixtures/media/`.

Results go to `plans/results/13-stage1-playback-<date>.md`.

**If it fails:** first find out which part is slow. If only `long_gop` misses its marks, the engine passes, and such files get optimized media later (12 D7). If an exact frame comes late only because decoding itself takes that long, no other engine helps: discuss the mark instead. Wrong frames, or sound out of step, are bugs to fix before stage 2. If `phone` misses its marks for another reason, try AVFoundation under our planner (12 §4, engine C) before stage 2's preview.

### 4.2 Stage 2: open, edit, save

**Status: built 2026-12-22.** The choices at the end of this section apply (D-013). §4.3 lists where the code differs from this design.

**Result:** make a project, add media, edit it on the timeline, undo, quit, reopen, and see the exact picture at the playhead. No playback and no text yet (stage 3), no inspector (stage 4), no agent (stage 6).

#### Overview

```mermaid
classDiagram
  direction TB
  class AppController { opens and closes projects; recent projects }
  class EditorSession { the open project for QML; selection; playhead }
  class TimelineController { zoom; snapping; drags; scrubbing }
  class MediaImporter { probes files in the background }
  class TrackModel
  class ItemModel
  class MediaModel
  class PreviewItem { draws a PreviewFrame }
  class Preview { which pictures belong at the playhead }
  class SourcePool { one VideoSource per clip }
  class VideoSource { exists: decodes on its own thread }
  class Project { the only way to edit }
  class ProjectFile { SQLite }
  class timeline_functions { snapping; clip_drag }
  class apply_group { pure }
  class scene_at { pure }

  AppController *-- EditorSession
  EditorSession *-- Project
  EditorSession *-- Preview
  EditorSession *-- TrackModel
  EditorSession *-- MediaModel
  EditorSession *-- MediaImporter
  TrackModel *-- ItemModel
  TimelineController --> EditorSession
  TimelineController ..> timeline_functions
  timeline_functions ..> apply_group
  Project *-- ProjectFile
  Project ..> apply_group
  PreviewItem --> Preview
  Preview *-- SourcePool
  Preview ..> scene_at
  SourcePool *-- VideoSource
```

One edit, from mouse to screen:

1. The user drags a clip. `TimelineController::update_drag` calls `clip_drag`, which runs the real operations on a **copy** and returns that copy. The track models show it.
2. On release, `EditorSession::commit` passes the operations to `Project::commit`.
3. `Project` applies them, writes the file, and only then replaces its document. If either step fails, nothing has changed.
4. `EditorSession` updates the models and the preview, drops a selection that no longer exists, and keeps the playhead inside the project.

#### `src/operations/apply_group` (plain C++)

Used by `Project`, by drags and, later, by proposals. `AppliedOperation` moves here from `agent/agent_loop.hpp`, so that `project/` doesn't depend on the agent.

```cpp
struct OperationRequest { std::string op; rfl::Generic params; };

struct GroupResult {
  ProjectDocument document;
  std::vector<AppliedOperation> operations;  // with checked params and created ids
};

/// All or nothing. Throws OperationError.
GroupResult apply_group(const ProjectDocument&, const std::vector<OperationRequest>&,
                        const EditContext&);

/// Applies recorded operations with their recorded ids. Throws ReplayMismatch if one wants more
/// or fewer ids than it recorded.
GroupResult replay_group(const ProjectDocument&, const std::vector<AppliedOperation>&,
                         const std::vector<AssetInfo>&);
```

#### `src/project/` (plain C++ and SQLite)

```cpp
struct MediaEntry {
  AssetInfo info;
  std::filesystem::path path;      // absolute, as last seen
  std::filesystem::path relative;  // from the project file's folder
  std::int64_t size_bytes = 0;
  std::int64_t modified_ns = 0;
  bool missing = false;            // found out when opening; not stored
};

struct HistoryEntry {
  int seq = 0;
  Actor actor = Actor::user;
  std::vector<AppliedOperation> operations;
  std::int64_t at_ms = 0;          // Unix time
};

/// Reads and writes the file. Knows no editing rules. Every method is one transaction.
/// Throws ProjectFileError {cannot_open, in_use, newer_format, not_a_project, write_failed}.
class ProjectFile {
 public:
  static ProjectFile create(const std::filesystem::path&, const ProjectDocument&);
  static ProjectFile open(const std::filesystem::path&);

  struct State { ProjectDocument document; int head; int last; std::int64_t version; };
  State load() const;
  std::vector<MediaEntry> media() const;
  std::vector<HistoryEntry> history() const;

  /// Deletes the entries after `head`, adds this one, and moves the head to it.
  void append(int head, const HistoryEntry&, const ProjectDocument& after, std::int64_t version);
  /// Undo and redo. Returns the document of that entry.
  ProjectDocument move_head(int seq, std::int64_t version);
  void put_media(const MediaEntry&);
  void copy_to(const std::filesystem::path&) const;  // sqlite3_backup
};

/// The open project. UI thread only.
class Project {
 public:
  static Project create(const std::filesystem::path&, const ProjectSettings&);
  static Project open(const std::filesystem::path&);

  const ProjectDocument& document() const;
  std::int64_t version() const;             // goes up with every commit, undo and redo
  const std::vector<MediaEntry>& media() const;
  std::vector<AssetInfo> assets() const;    // for EditContext

  /// Applies, saves, then replaces the document. Throws OperationError or ProjectFileError.
  std::vector<AppliedOperation> commit(Actor, const std::vector<OperationRequest>&);
  bool can_undo() const;
  bool can_redo() const;
  void undo();
  void redo();

  /// Returns the asset's id; the existing one if this file is in the project already.
  std::string add_media(const std::filesystem::path&, const MediaFacts&);
  /// Null if it worked, else why this file doesn't fit.
  std::optional<std::string> locate(const std::string& asset_id, const std::filesystem::path&,
                                    const MediaFacts&);
  void check_media();                       // on opening, and when the window becomes active
  void duplicate_to(const std::filesystem::path&) const;
};
```

**Tables** (`PRAGMA user_version = 1`, plus an `application_id` that marks the file as ours):

| Table | Columns |
|---|---|
| `project` (one row) | `head`, `version` |
| `history` | `seq` (primary key), `actor`, `operations` (JSON), `document` (JSON, **after** the edit), `at_ms` |
| `media` | `id`, `position`, `filename`, `path`, `relative_path`, `size_bytes`, `modified_ns`, and the fields of `MediaFacts` |

- **The current document is `history[head].document`.** Entry 0 is the new, empty project. So the document can't disagree with the history, and "before" is simply the previous entry. The footage index has its table from the start, in format 1.
- **Locking:** `locking_mode=EXCLUSIVE` with `journal_mode=DELETE`, and one write right after opening to take the lock. SQLite keeps it until the file is closed, which is how a second copy of the app is refused.
- **Name:** the project's name is its file name. New projects start as the web app's do: video track "Main" below overlay track "Text".
- **Locate** refuses a file whose duration differs by more than 50 ms, or that lacks the picture or sound the original had. Otherwise its facts replace the old ones, except the duration, so existing edits stay valid.

#### `src/planner/` (plain C++)

A port of `compositor/src/`. `audio_plan` and `text_layout` follow in stage 3.

```cpp
std::int64_t project_frame(Ms, int fps);     // halves go up
Ms frame_time(std::int64_t frame, int fps);
Ms snap_to_frame(Ms, int fps);

struct Rect { int x, y, width, height; };
Rect contain_rect(int w, int h, int canvas_w, int canvas_h);

struct SourceFacts { Rate rate; std::int64_t frame_count; int width, height; bool has_video; };
struct VideoLayer { std::string clip_id, asset_id; std::int64_t source_frame; Rect rect; };
struct TextLayer { std::string item_id, text; TextStyle style; };
using Layer = std::variant<VideoLayer, TextLayer>;

/// Bottom to top.
std::vector<Layer> scene_at(const ProjectDocument&, std::int64_t frame,
                            const std::map<std::string, SourceFacts>&);
```

- `Rate` moves here from `engine/frame_times.hpp`.
- `frame_count` is `max(1, frame number at the file's duration)`, at the nominal rate. `MediaFacts` needs no new field: if the number is slightly too high, `PictureStore` shows the last picture anyway.

#### `src/timeline/` (plain C++)

A port of `geometry.ts` with its test table, except `makeRoom`: the real operation takes its place.

```cpp
struct SnapContext { int fps; double px_per_second; std::vector<Ms> targets; };  // none: frames only
std::vector<Ms> snap_targets(const ProjectDocument&, std::optional<Ms> playhead,
                             std::string_view excluded = {});
Ms snap_edge(Ms, const SnapContext&);
Ms snap_block(Ms start, Ms duration, const SnapContext&);
Ms scrub_time(Ms raw, Ms duration, const SnapContext&);
Ms tick_step(double px_per_second);

enum class DragKind { move, trim_start, trim_end };
struct NewTrack { std::string kind; };                     // "video" or "audio"
using Destination = std::variant<std::monostate, std::string, NewTrack>;  // nowhere, track id, new

struct DragResult {
  std::vector<OperationRequest> operations;   // empty: nothing would change
  std::optional<ProjectDocument> preview;     // the document after them
  std::optional<std::string> rejection;       // for the user
};
DragResult clip_drag(const ProjectDocument&, const EditContext&, const std::string& clip_id,
                     DragKind, Ms delta, bool ripple, const Destination&, const SnapContext&);
DragResult media_drop(const ProjectDocument&, const EditContext&, const std::string& asset_id,
                      Ms at, const Destination&, const SnapContext&);
```

A plain head trim is `trim_clip` then `move_clip` when the clip gets shorter, and the other way round when it gets longer. If an operation refuses the drag, its message becomes the `rejection`.

#### `src/engine/` additions

```cpp
struct LayerPicture {
  Rect rect;
  int rotation = 0;
  std::optional<Picture> picture;  // none: still opening, or missing
};
struct PreviewFrame { int width, height; std::vector<LayerPicture> layers; bool exact; };

/// The picture at the playhead, for a paused project.
class Preview {
 public:
  explicit Preview(std::function<void()> on_change);  // called on a decoding thread
  void set_media(std::map<std::string, PreviewMedia>);  // asset id to path and SourceFacts
  void set_document(std::shared_ptr<const ProjectDocument>);
  void show(Ms at);                                     // the newest call counts
  PreviewFrame current();
};

/// Opens and closes files on a thread of its own, since both can take a while.
class SourcePool {
 public:
  /// Null until the file is open.
  std::shared_ptr<VideoSource> get(const std::string& clip_id, const std::filesystem::path&);
  /// Closes the least recently used ones beyond the limit, never one of these.
  void trim(const std::set<std::string>& in_use);
};
```

- `PreviewItem` (`QQuickRhiItem`) draws a `PreviewFrame`. The code in `video_item.mm` that turns a `Picture` into textures becomes a class `PictureDrawer`, used by both items.
- `VideoItem`, `Player` and `--measure` stay as they are, so the playback test can be repeated. The test's window becomes `PlaybackTest.qml`, opened with `editor --playback-test [video]`.
- **Memory:** `VideoSource` gets its picture limit as a parameter. The pool uses 8 pictures and at most 6 files, about 600 MB with 4K at 8 bits.
- At the end of the project the last frame is shown, as in the web app. A missing file leaves its area black.

#### `src/app/` (Qt)

| Class | Properties for QML | What QML can call |
|---|---|---|
| `AppController` | `session`, `recentProjects` | `create(file, preset, fps)`, `open(file)`, `duplicate(file)`, `moveToTrash(file)`, `closeProject()` |
| `EditorSession` | `title`, `tracks`, `media`, `selectedId`, `playheadMs`, `durationMs`, `fps`, `canUndo`, `canRedo`, signal `message(text)` | `undo()`, `redo()`, `split()`, `deleteSelection(ripple)`, `addToTimeline(assetId)`, `addFiles(urls)`, `locate(assetId, file)`, `step(frames)`, `seek(ms)` |
| `TimelineController` | `pxPerSecond` (5 to 400), `snapping`, `contentWidth`, `tickMs`, `dragging`, `ghost`, `rejection` | `press(x, y, shift)`, `move(x, y, shift)`, `release()`, `cancel()`, `zoom(factor, x)`, `dragMedia(assetId, x, y)`, `dropMedia()` |
| `MediaImporter` | `busy` | none: `EditorSession` uses it. Signals `ready(path, facts)`, `failed(path, reason)` |

```cpp
/// Rows in display order: video and overlay tracks from top to bottom, then audio.
class TrackModel : public QAbstractListModel;   // trackId, name, kind, locked, items (ItemModel*)
/// The clips or texts of one track. Changes rows by id, so QML keeps the blocks that stay.
class ItemModel : public QAbstractListModel;    // itemId, startMs, durationMs, label, hue, missing
class MediaModel : public QAbstractListModel;   // assetId, name, durationMs, size, fps, audioOnly, missing
```

- **`EditorSession::commit(operations)` is private** and the only caller of `Project::commit`. It turns `OperationError` and `ProjectFileError` into `message`.
- **The mouse belongs to the whole track area, not to the clip blocks.** `TimelineController` works out what is under it. A block that moves to another track is destroyed and made anew, and would lose the mouse in the middle of the drag.
- **A new track is not previewed as a row**, because all rows would jump under the mouse. The drop zone shows an outline (`ghost`) instead.
- Dropping files from the Finder adds them to the library, wherever they land. Files are probed one at a time on a background thread.

**QML files** in `app/qml/`: `StartWindow`, `NewProjectDialog`, `EditorWindow`, `LibraryPanel`, `PreviewPanel`, `TimelinePanel`, `TrackRow`, `ClipBlock`, `Ruler`, `Playhead`, `Toast`, and `Theme` (the web app's colours and sizes).

#### Threads

| Thread | Does | Gives its result to the UI thread by |
|---|---|---|
| UI | `Project` and its writes, models, drags | |
| Drawing (Qt) | reads `Preview::current()` while the UI thread waits | |
| Decoding, one per open file | `VideoSource` | `on_change`, posted as a queued call |
| `SourcePool` | opens and closes files | the same |
| `MediaImporter` | `probe` | a queued signal |

#### Order of work

Each step builds, passes its tests, and can be committed alone.

| Step | Contains | Tests |
|---|---|---|
| 2a | `apply_group`, `project/` | save and reopen; undo and redo across reopening; an edit after undo drops the redo entries; a refused group and a failed write change nothing; a process killed while writing leaves a file that opens; second opener refused; newer format refused; moved folder; Locate; replaying an agent run |
| 2b | `planner/`, `timeline/` | `compositor/cases/scene_at.json`; the tables of `geometry.test.ts`, moved to JSON so both apps read them; `contain_rect` cases from `fit_text.test.ts`, moved the same way |
| 2c | `Preview`, `SourcePool`, `PreviewItem` | right frames across cuts and with two layers; quick scrubbing ends on the last position; missing file; opening doesn't block the caller |
| 2d | Qt classes and models | without a window: every command changes the document as expected; models match the document after each edit; drag, cancel and release; messages |
| 2e | QML, menus, start window, saving window size | by hand, with the list of lines "2" in §6 and S6 of `DEMO.md` |

2a and 2b don't depend on the stage 1 measurements. 2c does.

#### Choices (applied, D-013)

| # | Proposal | Instead of |
|---|---|---|
| 1 | One project open at a time. Opening another closes the first; nothing is lost, because every edit is saved | Several windows. Possible later: nothing below `AppController` knows about it |
| 2 | "Delete project" moves the project file to the Trash and never touches media | Deleting it for good |
| 3 | Adding a file that is already in the project selects the existing one | A second entry, as in the web app |
| 4 | The file extension is `.vproj` until the app has a name (stage 7) | Deciding the name now |

**For stage 3:** text is measured by Qt instead of the browser. The font (DejaVu Sans) and the layout rules stay. Lines break only where the text has line breaks, so only sizes and positions can differ. Proposal: accept up to 2 px at 1080p.

### 4.3 What was built

Each directory's `AGENTS.md` describes the code. This section has what a reader of the design above would not expect.

**Differences from §4.2**

| Designed | Built |
|---|---|
| `Layer` | `SceneLayer`: `Layer` is a part of the footage index |
| `PictureDrawer`, used by two QML items | `FrameDrawer`, which draws whole frames for both items and for export (D-014) |
| `EditorSession::commit` is private | `edit()` is public C++, because `TimelineController` needs it. QML can't call it, and it is still the only caller of `Project::commit` |
| `Preview::set_media` and `set_document` | one `set_project(document, assets, files)`, so that both always fit together |
| Drags return `DragResult`; texts not covered | `text_drag` exists too, also between overlay tracks |
| `VideoSource` at 8 pictures and 6 files | the same limits, shared by all layers of the pool |

**Stage 3, playback.** `Mixer` mixes the audio plan ahead of the sound output, which stays the clock. Hide and mute are in the document; solo is only in the window and never saved. Text is measured by Qt with the web app's font: up to 2 px of difference is accepted.

**Stage 4, manual editing.** Every field commits once, on Return or when it loses the focus, as one undo step.

**Stage 5, export.** On a thread of the app (D-014). Always the saved project, never a proposal shown at that moment. Leaving the project or quitting asks before it stops an export.

**Stage 6, agent**

- `AgentController` holds the conversation. It lasts until the project is closed and is not saved.
- A run gets copies of the document, the assets and the index. Its result is saved only if the project's version is still the same; otherwise it stays as "Out of date" with Review and Re-run (13-h).
- One review is open at a time. The newest Plan request opens its own, unless the user discarded the review it came from. A review starts at Current.
- "Undone" is found through the history: the entry's number and time.
- New compared with the web app: a Stop button, and the reason when the model's server fails.
- `Indexer` makes only layers that are not ready. Without a key or speech model those layers stay open ("Partly indexed") and are made as soon as there is one. Files that were indexed before are not touched.
- The speech model is downloaded in the app (D-016).

**Stage 7, finish.** `scripts/package_app.sh` makes a disk image with everything the app needs. It refuses to package a build with `EDITOR_DEV_ENV`, one that contains the key from `.env`, or one that needs a library of this Mac. The name "Video Editor", the bundle id `local.video-editor`, the icon and `.vproj` are placeholders. `tests/demo_run.cpp` runs the script of `DEMO.md` with the real models.

**Stage 8, own key.** Settings (⌘,) are built (D-017). Notarization was dropped from this plan (D-018).

**Still open**

- The open points of the stage 1 measurements ([results](results/13-stage1-playback-2026-12-22.md)).
- The demo chain with the real model: 3 of 5, the bar is 4 of 5. `demo_run` has been built but never run.
- A pass through §6 by hand with real footage. The tests cover the classes behind the window, and the window itself only in part.
- The app's name, icon, bundle id and extension: the user's decision.
- Whether the gateway of 12 D4 is still wanted.
- A list of licences in the app's window (they are in the bundle).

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
| 13-i | Seek marks | A nearby picture within 250 ms, the exact frame within 600 ms (`phone`) or 2.5 s (`long_gop`) | Replaces "the exact frame within 250 ms", which the hardware can't reach (§4.1) |

## 6. Checklist

What the web app does, with the stage that brings it. Ticked: built, and covered by automated tests or seen in screenshots. None has had a full check by hand yet (§4.3).

**Projects and media**
- [x] 2 Create (name, size presets, frame rate), open, delete; recent projects
- [x] 2 Add video and audio-only files by dialog and by drop; refuse others with a reason
- [x] 2 Library rows: name, duration, size, rate, audio-only mark
- [x] 2 Add to the timeline by drag (outline, others make room, new track) and by button
- [x] 2 Missing files marked, Locate…; Duplicate Project… (new, §2.3)
- [x] 6 Index badge per file with details per layer, and Retry

**Timeline**
- [x] 2 All tracks, clips and text; ruler; zoom with ⌘ and scroll; selection
- [x] 2 Drag to move, also to other tracks; trim at the edges; Shift for ripple trim
- [x] 2 Snapping, with a switch; always whole frames
- [x] 2 Playhead: click, drag on the ruler or its head; with the head focused, arrows step a frame, with Shift a second, Home and End
- [x] 2 Split, delete, ripple delete
- [x] 3 Add text at the playhead (button and T)
- [x] 6 Banner while a Normal run is working
- [x] 4 Tracks: add, rename, reorder, delete (asks first if it isn't empty), lock, sync lock
- [x] 3 Hide, mute, solo

**Preview**
- [x] 2 Exact picture when paused
- [x] 3 Playback with sound, several layers and text; play, pause, step, start, end
- [x] 3 Says when media is missing or can't keep up

**Inspector, history, shortcuts**
- [x] 4 Clip: start, in and out, ripple switch. Text: content, start, duration, size, position, colour, background. Nothing selected: facts about the project
- [x] 4 Time fields take `m:ss.mmm` or seconds; Esc restores; one undo step per change
- [x] 2 Undo and redo
- [x] 2 A plain message when an edit is refused
- [x] 4 History list with You and Agent, undone entries dimmed
- [x] 4 Shortcuts as in the web app's list, and the list itself (without "Alt + drag", which the web app no longer has)

**Agent**
- [x] 6 Normal and Plan mode, Shift+Tab, the mode remembered, ⌘Enter, example prompts, conversation
- [x] 6 What it did in plain words; Undo agent edit; "Undone"
- [x] 6 Review: Current and Proposed, list of changes, Apply, Revise, Re-run, Discard, out of date
- [x] 6 Proposed view is read-only, and labelled "Proposed (not saved)" on the timeline and preview
- [x] 6 Clear messages for each failure; Retry

**Export**
- [x] 5 Progress, choose where to save, show in Finder. New: cancel, because quitting must be able to stop it
- [x] 5 Names what blocks it: empty project, missing media

**Dropped, because a desktop app doesn't need it:** uploads and their size limit, proxies and intermediates, the renderer service, the job server and polling, version conflicts between browser tabs, the connection indicator, download links, the list of recent exports (they are files in the Finder).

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
- **The cases guard the planner, not the pixels.**
- **The agent with the real model** has not been evaluated in C++ yet.
