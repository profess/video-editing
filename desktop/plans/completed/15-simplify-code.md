# 15: Less code, clearer modules, same app

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none. The user asked for the implementation on 2026-12-25 without a goldfish test |
| blocked_by | none |
| next_action | None required. Never tried by hand (§4.4): the new, open and duplicate project dialogs, scrubbing, soloing a short track, and locating a moved file. The user closed the plan without it on 2026-12-25 |

**All 15 steps are in, 2026-12-25:** [results](../results/15-simplify-code.md).

## 1. Problem

**Part 1, less code.** The critique [code-size.md](../critiques/code-size.md) lists code in the desktop app that could go. The user wants the cuts that **cost nothing**: no feature, safety check, logged decision, tool or test lost, and nothing the user or the model sees changed.

**Part 2, clearer modules.** The user wants files with one job each (once idea I-002 in `ideas.md`). The folders have no circular dependencies, but the audit of 2026-12-25 found:

- **Folders that know too much.** Playback and export depend on every edit operation, only for the helper `raw()`. The footage analyzers depend on the whole agent, only for the model client and `StopFlag`. Nothing stops the next such include.
- **Files with several jobs.** `EditorSession` edits, plays and imports. `AgentController` runs a thread and keeps the review rules. `perception.cpp` has seven tools. `agent_loop.cpp` also runs tools and judges reviews. `project_file.cpp` also wraps SQLite. `TimelineController` also computes what is under the mouse.

**Done when** all steps in §4 are in, every test that passed before passes, the layer check (step 9) passes, and the text sent to the model is the same byte for byte (§4.4).

**The app doesn't get smaller overall.** Part 1 removes about 245 lines. Part 2 adds about 630 in `src/`: headers, includes and declarations for 26 new files. What it buys is smaller files that can be read, changed and tested separately. The 5× the user first asked for is not possible without losing features.

## 2. Technical plan

### Part 1: less code

| Step | What | Lines, measured |
|---|---|---|
| 1 | List models: one table per row type instead of an enum, a name table and a switch | −119 |
| 2 | Agent JSON: build it with the existing `object({...})` | −49 |
| 3 | QML: one `Divider`, one `ProjectDialog` | −28 |
| 4 | One `attempt()` instead of 11 `try`/`catch` blocks | −27 |
| 5 | CMake: warning flags set once | −16 |
| 6 | Remove `ProjectFile::State::last`, which nothing reads | −6 |

These steps don't depend on each other. Each is one commit.

### Part 2: clearer modules

| Step | What | Largest file, lines before → after |
|---|---|---|
| 7 | `document/generic`: JSON helpers out of `operations/` | |
| 8 | `src/model/`: the model client out of `agent/` | |
| 9 | A test that says which folder may include which | |
| 10 | `timeline/layout`: hit testing without Qt | `timeline_controller.cpp` 222 → 179 |
| 11 | `Playback` and `MediaLibrary` out of `EditorSession` | `editor_session.cpp` 507 → 315 |
| 12 | `Conversation` out of `AgentController` | `agent_controller.cpp` 341 → 312, header 185 → 154 |
| 13 | `ToolRunner` and the review rules out of the agent loop | `agent_loop.cpp` 321 → 128 |
| 14 | Perception tools in three files | `perception.cpp` 492 → 15, the largest new file 231 |
| 15 | SQLite and media paths out of the project | `project_file.cpp` 355 → 275, `project.cpp` 251 → 201 |

**Order:** part 1 first, then 7, 8, 9. After that, 10 to 15 in any order. Step 12 gains the fewest lines; its point is that the review rules can be tested without a window or a thread.

The folders afterwards, each depending only on those named:

```
document
footage, model, operations, planner   → document
media                                 → document footage
timeline                              → document operations planner
agent                                 → document footage model operations
analysis                              → document footage media model
project                               → document footage media operations
engine                                → document media planner
export                                → document engine media planner
cli, app                              → what they put together
```

### The trial

**These numbers come from a trial on 2026-12-25:** all 15 steps were made in a copy outside the repo, on the source that is now commit `0028689` (20,633 lines of C++ and QML). Preset `app`, before and after:

- All 526 tests ran without a failure after part 1 and after part 2, which adds the layer check as number 527. `Window.DrawsNewPicturesWhilePlaying` is skipped without a display.
- No new warnings from the compiler or `qmllint`.
- The 4,181,761 bytes that the agent tests send to the scripted model were identical, after part 1 and after part 2.
- Step 4 was measured with `attempt` as a member of `EditorSession`, and used as the template below in part 2.
- The layer check failed when `planner/scene.hpp` was made to include the agent.
- **Not checked:** nobody looked at the window. The runs with a display (next point) were made before part 2 only.
- With `QT_QPA_PLATFORM=cocoa`, `Window.EditsWithTheMouseAndKeys` failed **before and after part 1**. `Window.TalksWithTheAgent` failed in 2 of 3 runs before. Neither comes from this plan, and fixing them is not part of it.

## 3. Alternatives

### Critique items left out because they cost something

| Critique | Cost |
|---|---|
| S1 second video player | Its measurements are not finished, and plan 13 keeps it so they can be repeated. It also found a real bug |
| S2 params checking, JSON writers | They define what the model sees. reflect-cpp's writer is not a replacement: it writes `\u001F` where ours writes `\u001f`, and throws on invalid UTF-8 (both tried) |
| S3 shared menu actions and keys | The menus would show keys they don't show today, and typing would disable menu items |
| S4 fewer operation files | Breaks the rule "one module per operation" |
| S5 Qt in the core | Breaks the rule that the core is plain C++, and [D-005](../../../DECISIONS.md) |
| S6 one `edit(op, params)` for QML | Named commands become strings, so a typo is found only when it runs. Only the error helper is kept (step 4) |
| S8 proposal replay | Loses the check that a proposal leads to the document the user reviewed |
| S9 one tool type | An operation and a perception tool get different inputs, so a shared type would have fields that only one of them uses. Only the JSON part is kept (step 2) |
| S11 one background-work helper | The five stop in different ways: cancel, wait, drop what is queued, keep the loaded model. Joining them risks hangs for few lines |
| S13 field descriptions, schema check | Loses the check that shows format changes in review (plan 12, D11) |
| S14 media columns | Existing project files would need a migration |
| S15 speech download | Makes the app larger |

### Tried and dropped

**S12, a shared FFmpeg decode loop.** It worked and passed the tests, but saved only 4 lines, because the three decoders use different thread settings. Not worth touching playback for.

### Modules: left out

| Idea | Why not |
|---|---|
| Split the large QML files (`TimelinePanel`, `AgentPanel`) | Later, when one of these screens is changed anyway (the user agreed, 15-e). Nothing tests a moved binding except the window |
| Group the folders under `core/`, `media/`, `app/` | Changes every include for a nicer tree. The layer check gives the same protection |
| `session.seek()` forwarding to `Playback`, so QML stays the same | Every member would exist twice |
| Pass a clock and a list of files around instead of two `QObject`s | QML needs properties and signals |
| Plugins, or a public interface per folder | One app, one user of each. Static libraries and the check are enough |
| Split `params`, `transcript`, `retakes`, `frame_drawer`, `video_decoder` or operations | Each is long but has one job |

## 4. Detailed implementation

Paths are relative to `desktop/`. Line numbers are left out because the files are still changing: find code by name. The trial was made before [plan 16](16-subfolders.md) moved files into subfolders; the paths here are the new ones.

### 4.1 Before starting

1. **Start from committed work.** If `git status --short src tests CMakeLists.txt` isn't empty, stop and ask the user: don't commit or stash their work yourself.
2. Build and test with the preset `app`, and keep the list of failures as the baseline:

   ```
   export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
   cmake --preset app && cmake --build --preset app && ctest --preset app
   ```
3. Record the model's text (§4.4).

If a file no longer matches what a step describes, keep the step's rule and adapt the edit. If the rule no longer fits, skip that place and say so.

### 4.2 Steps

#### Step 1. List models

Files: `src/app/editor/row_model.hpp`, `models.hpp`, `models.cpp`, `src/app/conversation/agent_controller.hpp`, `agent_controller.cpp`.

In `row_model.hpp`, include `<QVariant>` and add before `RowModel`:

```cpp
/// What QML reads from a row, by name.
template <class Row>
struct Role {
  const char* name;
  QVariant (*read)(const Row&);
};

/// Reads one field: `{"startMs", field<&ItemRow::start_ms>}`.
template <auto Member, class Row>
QVariant field(const Row& row) {
  return QVariant::fromValue(row.*Member);
}
```

Add to the public part of `RowModel`:

```cpp
  QVariant data(const QModelIndex& index, int role) const override {
    const auto& roles = Row::roles();
    const int i = role - Qt::UserRole;
    if (!index.isValid() || index.row() >= rowCount()) return {};
    if (i < 0 || i >= static_cast<int>(roles.size())) return {};
    return roles[static_cast<std::size_t>(i)].read(at(index.row()));
  }

  QHash<int, QByteArray> roleNames() const override {
    QHash<int, QByteArray> names;
    for (const auto& role : Row::roles()) {
      names[Qt::UserRole + static_cast<int>(names.size())] = role.name;
    }
    return names;
  }
```

Replace `row_at` with a private `const Row& at(int i) const { return rows_[static_cast<std::size_t>(i)]; }` next to the existing `at`. Extend the class comment: a `Row` also lists its roles in `Row::roles()`.

Then:

- Delete the `data` and `roleNames` declarations and definitions of `ItemModel`, `TrackModel`, `MediaModel`, `HistoryModel` and `TurnModel`, and the namespaces `item_role`, `track_role`, `media_role` and `history_role`.
- Declare `static const std::vector<Role<ItemRow>>& roles();` in `ItemRow`, and the same in `TrackRow`, `MediaRow`, `HistoryRow` and `TurnRow` (in its public part).
- Define each one in the `.cpp` file where the old functions were:

```cpp
const std::vector<Role<HistoryRow>>& HistoryRow::roles() {
  static const std::vector<Role<HistoryRow>> all = {
      {"byAgent", field<&HistoryRow::by_agent>},
      {"text", field<&HistoryRow::text>},
      {"time", field<&HistoryRow::time>},
      {"undone", field<&HistoryRow::undone>},
  };
  return all;
}
```

The other tables, as `role: member`, with the names QML uses today. **Copy them exactly:** a wrong name shows up only as an empty value in the window.

| Row | Roles |
|---|---|
| `ItemRow` | `itemId`: id, `isText`: is_text, `startMs`: start_ms, `durationMs`: duration_ms, `label`, `detail`, `hue`, `missing`, `ghost` |
| `TrackRow` | `trackId`: id, `name`, `kind`, `locked`, `syncLock`: sync_lock, `hidden`, `muted`, `solo`, `isMain`: is_main, `canDelete`: can_delete, `canMoveUp`: can_move_up, `canMoveDown`: can_move_down, `empty`, `items` |
| `MediaRow` | `assetId`: id, `name`, `detail`, `hasVideo`: has_video, `silent`, `missing`, `indexState`: index_state, `indexLabel`: index_label, `indexDetail`: index_detail |
| `TurnRow` | One role with the whole row: `{"turn", [](const TurnRow& row) { return QVariant::fromValue(row); }}` |

`HistoryRow::id` stays without a role, as today.

#### Step 2. Agent JSON

Files: `src/agent/llm.cpp`, `agent_loop.cpp`, `tools/tools.cpp`, `tools/perception.cpp`. Include `operations/apply_group.hpp`, which declares `object`, where it is missing.

**Rule:** where an object is built with a fixed set of fields, build it in one `object({...})` call. **Keep the order of the fields: it is the order the model reads.** Where a field is added only sometimes, keep the `Object` variable.

Example, `success` in `agent_loop.cpp`:

```cpp
return object({{"ok", true}, {key, std::move(value)}});
```

| File | Change | Leave |
|---|---|---|
| `tools.cpp` | `definition` | |
| `llm.cpp` | `text_message`, `text_part`, `image_part`, `parts_message`, `tool_message`, and each call in `assistant_message` | The message in `assistant_message`: `tool_calls` is optional |
| `agent_loop.cpp` | `success`, `failure`, the end of `changes_view`, `looked` in `look` | `done` in `edit` |
| `perception.cpp` | Both `span`, `place` and `item` in `search_footage_tool`, `frame` and `data` in `view_frames` | Every `data` that gets `note`, `pending` or `truncated_at_ms` only sometimes |

- In `search_footage_tool`, build the array `shown` first, because `on_timeline` is the last field of the match.
- In `failure`, an error without a field still has `"field": null`: `{"field", error.field ? Generic(*error.field) : Generic()}`.
- Counts of type `std::size_t` need `static_cast<std::int64_t>`, as today.

#### Step 3. QML

New file `src/app/qml/controls/Divider.qml`. CMake finds it by itself.

```qml
import QtQuick
import QtQuick.Layouts

// A thin line between two parts of a column.
Rectangle {
    Layout.fillWidth: true
    Layout.preferredHeight: 1
    color: Theme.border
}
```

Replace the `Rectangle`s that have exactly these three properties with `Divider {}`: 10 places, 2 each in `AgentPanel`, `EditorView` and `LibraryPanel`, 1 each in `HistoryPopup`, `PreviewPanel`, `SettingsDialog` and `TimelinePanel`. Two have one more property, which stays: `visible: offer.visible` in `LibraryPanel`, `Layout.topMargin: 12` in `SettingsDialog`. Leave lines that are placed without a layout (`width`, `height: 1`), lines with `Theme.input`, and `PlaybackTest.qml`.

In `Main.qml`, add this before the three project dialogs:

```qml
    component ProjectDialog: FileDialog {
        nameFilters: [qsTr("Video projects") + " (*." + window.app.projectExtension + ")"]
    }
```

Make `createDialog`, `openDialog` and `duplicateDialog` a `ProjectDialog` and delete their `nameFilters`. `defaultSuffix` stays in the two dialogs that save: `openDialog` has none today.

#### Step 4. `attempt`

Files: new `src/app/editor/attempt.hpp`, `src/app/editor/editor_session.hpp`, `editor_session.cpp`. It is a template and not a member because step 11 needs it in three classes. Remove `report`.

```cpp
/// Runs something that may throw. If it does, `owner` emits its signal `message` with the reason,
/// and this returns false.
template <class Owner, class Action>
bool attempt(Owner* owner, const Action& action) {
  try {
    action();
    return true;
  } catch (const OperationError& refused) {
    emit owner->message(QString::fromStdString(plain_message(refused)));
  } catch (const std::exception& error) {
    emit owner->message(QString::fromUtf8(error.what()));
  }
  return false;
}
```

Use it, as `attempt(this, [&] {...})`, in all functions that call `report`. **What happens after a failure must stay as it is:**

| Function | After a failure |
|---|---|
| `togglePlaying` | Returns: `if (!attempt(this, [&] { preview_->play(); })) return;` |
| `refresh_preview` | Stops the timer and emits `playingChanged`, then goes on to update the view. The message now comes just before these two instead of after; nothing depends on that order |
| `edit` | Still calls `refresh()` and returns the empty `applied` |
| `apply_proposal` | Returns false **without** `refresh()`, as when the project has changed: `bool applied = false; attempt(this, [&] { applied = project_.apply_proposal(...); }); if (applied) refresh(); return applied;` |
| `undo`, `redo` | Still call `refresh()` |
| `addFiles`, `locate` | Nothing more. The whole old `try` block goes into the call, with `refresh()` and `mediaAdded` |
| `checkMedia` | Nothing more |
| `setBrief` | Still emits `briefChanged` |
| `put_footage` | Still calls `refresh_lists()` |

#### Step 5. CMake

In `CMakeLists.txt`, add `add_compile_options(-Wall -Wextra)` after `set(CMAKE_EXPORT_COMPILE_COMMANDS ON)`, and delete every `target_compile_options(<target> PRIVATE -Wall -Wextra)` (17 lines, some inside `if` blocks and in the function `add_suite`). Keep the `COMPILE_OPTIONS -fobjc-arc` of the two `.mm` files. The flags now also reach the targets Qt generates; the trial showed no new warnings.

#### Step 6. `State::last`

In `src/project/project_file.hpp`, delete `int last = 0;` from `State`. In `ProjectFile::load`, select only `head, version` and read them with `row.number(0)` and `row.integer(1)`. The file format doesn't change. Don't touch `modified_ns`: it is a column of existing files.

### 4.3 Part 2: modules

**Rules for every step**

- Move code, don't rewrite it. Function bodies stay as they are unless a step says otherwise.
- One commit per step, with the `AGENTS.md` changes of §4.5. After each step everything in §4.4 passes.
- New files go into `CMakeLists.txt` in the library named in the step. Comments for a class or function go in the header.

The interfaces below are the ones that compiled in the trial. Includes and `namespace editor` are left out.

#### Step 7. `document/generic`: helpers for JSON values

New `src/document/generic.hpp/.cpp`, library `document`. Move there:

- `raw()` from `src/operations/support/params.hpp`
- `Fields` and `object()` from `src/operations/apply_group.hpp/.cpp`

`params.hpp` and `apply_group.hpp` include the new header, so their users keep working. Files that included one of them **only** for these helpers include `document/generic.hpp` instead: `planner/scene`, `planner/audio_plan`, `planner/text_layout`, `engine/drawing/frame_drawer.mm`, `engine/drawing/text_painter`, `engine/preview`, `export/export_video`, `app/editor/models`, `app/editor/editor_session`. `raw` is needed by files that used it through another header too: the compiler names them.

In CMake, `planner` links `document` instead of `operations`, and `timeline` links `operations planner`.

`object()` has to move together with `raw()`: step 2 uses it in `llm.cpp`, and step 8 puts that file in a folder that may not include `operations/`.

#### Step 8. `src/model/`: talking to a language model

Move `llm.hpp/.cpp`, `chat_client.hpp/.cpp` and `stop.hpp` from `src/agent/` to `src/model/`, unchanged except for the includes. In CMake:

```cmake
add_library(model STATIC src/model/chat_client.cpp src/model/llm.cpp)
target_link_libraries(model PUBLIC document PRIVATE curl)
```

| Target | Links now |
|---|---|
| `agent` | `footage model operations`, no longer `curl` (move its comment about macOS's libcurl along) |
| `analysis` | `media model whisper`, **no longer `agent`** |
| `editor-cli`, `editor_ui`, `add_suite` | also `agent`, which they used to get through `analysis` |

#### Step 9. The layer check

New `tests/layers_test.cpp`, added with `add_suite(layers_tests tests/layers_test.cpp)`. `add_suite` also defines `SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src"`.

```cpp
// Which folder of src/ may include which. A new dependency belongs here only after a decision.
using Folders = std::set<std::string>;

const std::map<std::string, Folders> kMayInclude = {
    {"document", {}},
    {"footage", {"document"}},
    {"model", {"document"}},
    {"operations", {"document"}},
    {"planner", {"document"}},
    {"media", {"document", "footage"}},
    {"timeline", {"document", "operations", "planner"}},
    {"agent", {"document", "footage", "model", "operations"}},
    {"project", {"document", "footage", "media", "operations"}},
    {"analysis", {"document", "footage", "media", "model"}},
    {"engine", {"document", "media", "planner"}},
    {"export", {"document", "engine", "media", "planner"}},
    {"cli", {"agent", "analysis", "document", "footage", "media", "model", "operations"}},
    {"app",
     {"agent", "analysis", "document", "engine", "export", "media", "model", "operations",
      "project", "timeline"}},
};

TEST(Layers, IncludeOnlyWhatTheyMay) {
  const std::regex include("^#include \"([a-z]+)/");
  for (const auto& entry : fs::recursive_directory_iterator(SOURCE_DIR)) {
    const std::string kind = entry.path().extension();
    if (kind != ".cpp" && kind != ".hpp" && kind != ".mm") continue;
    const std::string file = entry.path().lexically_relative(SOURCE_DIR);
    const std::string folder = file.substr(0, file.find('/'));
    ASSERT_TRUE(kMayInclude.contains(folder)) << "add " << folder << " to the table";
    std::ifstream lines(entry.path());
    for (std::string line; std::getline(lines, line);) {
      std::smatch found;
      if (!std::regex_search(line, found, include) || found[1] == folder) continue;
      EXPECT_TRUE(kMayInclude.at(folder).contains(found[1])) << file << ": " << line;
    }
  }
}
```

Check once that it fails: add `#include "agent/agent_loop.hpp"` to `planner/scene.hpp`, run it, and take the line out again.

#### Step 10. `timeline/layout`: where things are on the timeline

New `src/timeline/layout.hpp/.cpp`, library `timeline`. Positions are pixels: x from time 0, y from the top of the zone for new video tracks.

```cpp
inline constexpr int kRowHeight = 64;
inline constexpr int kZoneHeight = 28;

/// In the order they are shown: video and overlay tracks from top to bottom, then audio. Without
/// tracks that only a preview has.
std::vector<const Track*> displayed_tracks(const ProjectDocument& document);

Destination destination_at(const ProjectDocument& document, double y);

/// A clip or text under the pointer, and what dragging it there would do.
struct Hit {
  std::string id;
  bool is_text = false;
  DragKind kind = DragKind::move;
};
std::optional<Hit> hit_test(const ProjectDocument& document, double x, double y,
                            double px_per_second);
```

`displayed_tracks` comes from `src/app/editor/models`, the rest from `TimelineController`, which now calls these functions. Tests use `editor::kRowHeight` and `editor::kZoneHeight`. `TimelineController::actionAt` must still return its empty answer when there is no session, so check that before calling `hit_test`.

#### Step 11. `Playback` and `MediaLibrary` out of `EditorSession`

`EditorSession` keeps the document, the selection, solo, proposals and all edit commands. **It stays the only caller of `Project::commit`.** Its two new parts are objects QML can reach.

New `src/app/editor/playback.hpp/.cpp`:

```cpp
/// Playing the open project: the playhead, the preview, and what is wrong with the picture.
class Playback : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
  Q_PROPERTY(qint64 playheadMs READ playhead_ms NOTIFY playheadChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
  /// What is wrong with the picture, or empty.
  Q_PROPERTY(QString note READ note NOTIFY noteChanged)
 public:
  explicit Playback(QObject* parent = nullptr);
  ~Playback() override;  // pauses, and takes the preview from the view

  Q_INVOKABLE void setView(editor::PreviewItem* view);
  Q_INVOKABLE void seek(qint64 ms);
  Q_INVOKABLE void step(int frames);
  Q_INVOKABLE void togglePlaying();
  Q_INVOKABLE void pause();

  /// What to play. With solo tracks only those are seen and heard, but the length stays that of
  /// the whole document.
  void show(const ProjectDocument& document, const std::set<std::string>& solo,
            const std::vector<MediaEntry>& media);
  /// After `show`: moves the playhead back if it is behind the end.
  void stay_inside();

  qint64 playhead_ms() const;
  bool playing() const;
  QString note() const;
 signals:
  void playheadChanged();
  void playingChanged();
  void noteChanged();
  void message(const QString& text);
};

/// Where the files are that are not missing.
MediaFiles files_of(const std::vector<MediaEntry>& media);
```

It takes `preview_`, `view_`, `timer_`, `playhead_` and `note_` from the session, with `set_playhead`, `update_note` and `tick`. `show` is the old `refresh_preview`. It keeps copies of the document and the media list.

New `src/app/editor/media_library.hpp/.cpp`:

```cpp
/// The files of the open project: adding them, finding them again, and the state of their index.
class MediaLibrary : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
  Q_PROPERTY(editor::MediaModel* media READ media CONSTANT)
  Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)
 public:
  /// `project` must outlive it.
  explicit MediaLibrary(Project* project, QObject* parent = nullptr);

  Q_INVOKABLE void addFiles(const QList<QUrl>& files);
  Q_INVOKABLE void locate(const QString& asset_id, const QUrl& file);
  Q_INVOKABLE void checkMedia();

  MediaModel* media();
  bool importing() const;

  void put_footage(const std::string& asset_id, FootageLayers layers);
  void show_indexing(const std::string& asset_id, const QString& step);
  /// Shows the project's files as they are now.
  void refresh();
 signals:
  void importingChanged();
  /// Files were added, found again or lost.
  void changed();
  /// After `changed`: this file can be used now.
  void mediaAdded(const QString& asset_id);
  void message(const QString& text);
};
```

It takes `media_`, `importer_`, `indexing_` and `indexing_step_`. Where the old functions called the session's `refresh()`, they emit `changed`; where they called `refresh_lists()`, they call their own `refresh()`.

In `EditorSession`:

- Add the `CONSTANT` properties `library` and `playback`, with getters that return pointers. Remove the moved properties, invokables and signals. `durationMs` stays.
- Declare the members in this order: `project_` first and `library_`, `playback_` last. Members are destroyed in reverse, and `library_` points to `project_`.
- In the constructor, before the first `refresh()`, connect the `message` signals of both to the session's `message`, and `MediaLibrary::changed` to `refresh`.
- `files()` returns `files_of(project_.media())`.

```cpp
void EditorSession::refresh() {
  std::erase_if(solo_, [&](const std::string& id) { return !find_track(document(), id); });
  if (!selected_.empty() && !selected_clip() && !selected_text()) selected_.clear();
  refresh_lists();  // the tracks, and library_.refresh()
  playback_.show(document(), solo_, project_.media());
  history_.show(project_);
  emit documentChanged();
  emit selectionChanged();
  playback_.stay_inside();
}
```

**Three traps:**

1. `with_solo` *removes* the other tracks. `Playback` gives its result only to `Preview::set_project`. Length and notes come from the whole document, or soloing a short track would move the playhead.
2. `stay_inside()` comes after `documentChanged` and `selectionChanged`, and `changed` before `mediaAdded`, as today. The indexer relies on the second.
3. A wrong name in QML shows up only when the window runs. Rename all of these:

| Before, on the session | After |
|---|---|
| `seek`, `step`, `togglePlaying`, `pause`, `setView`, `playheadMs`, `playing` | `playback.` + the same name |
| `previewNote` | `playback.note` |
| `media`, `importing`, `addFiles`, `locate`, `checkMedia` | `library.` + the same name |

They are in `EditorView`, `IssueList`, `LibraryPanel`, `Main`, `PreviewPanel` and `TimelinePanel`. In `TimelinePanel`, the target of the `Connections` with `onPlayheadChanged` becomes `panel.session.playback`. In `Main`, `window.session?.playing` becomes `window.session?.playback.playing`. The C++ callers are `indexer`, `agent_controller`, `timeline_controller` and the app tests: `session_->playback()->seek(...)`, `session_->library()->put_footage(...)`.

#### Step 12. `Conversation` out of `AgentController`

New `src/app/conversation/conversation.hpp/.cpp`: requests, results, and which proposal is under review. A plain class without threads and signals that never changes the project.

```cpp
class Conversation {
 public:
  struct Revision {
    int of = 0;  // the turn with the proposal
    ReviseRequest request;
    std::int64_t base_version = 0;  // of that proposal
  };
  /// Where the history has the agent's edit.
  struct Commit {
    int seq = 0;
    std::int64_t at_ms = 0;
    std::int64_t version = 0;
  };
  /// One request and what came of it.
  struct Turn {
    int id = 0;
    std::string prompt;  // or the feedback, for a revision
    bool plan = false;
    std::optional<Revision> revision;
    /// The review it was started from; 0 if none.
    int from_review = 0;
    enum class State { running, failed, done } state = State::running;
    std::string error;
    std::int64_t base_version = 0;
    ProjectDocument before;
    AgentResult result;
    std::optional<Commit> commit;
    bool broken = false;
  };
  /// `current` can be applied. `out_of_date` and `broken` are proposals that can't.
  enum class Status { none, undone, applied, current, out_of_date, broken };

  const std::vector<Turn>& turns() const;  // oldest first
  const Turn* find(int id) const;
  /// The turn whose proposal is under review, or null.
  const Turn* opened() const;
  bool is_open(const Turn& turn) const;
  /// A revision or a new run of this turn is under way.
  bool followed_up(const Turn& turn) const;
  Status status(const Turn& turn, const Project& project) const;
  /// It is the project's newest edit.
  bool can_undo(const Turn& turn, const Project& project) const;
  /// The request that asks to change the open proposal. Null if none is open.
  std::optional<Revision> revise(const std::string& wish) const;

  void begin(Turn turn);  // adds a running turn and gives it its id
  void fail(std::string error);     // the newest turn ended
  void finish(AgentResult result);  // the newest turn ended
  /// The newest turn has a proposal that opens by itself.
  bool opens_by_itself() const;
  void saved(int id, const Commit& commit);
  void broke(int id);

  bool open(int id);  // false if the turn has no proposal
  void discard();
  void close_applied();

  /// Something that has not been saved, but could be reviewed.
  static bool is_proposal(const Turn& turn);
};
```

`open_` and `owner_` (the newest Plan request) move here with their rules, unchanged:

| Call | `open_` | `owner_` |
|---|---|---|
| `begin` | – | the new turn if it is a Plan request |
| `open(id)` | `id` | `id` |
| `discard` | 0 | 0 if it is the open turn, or was started from the open review |
| `close_applied` | 0 | 0 if it is the open turn |

`opens_by_itself()` is true if the newest turn is a proposal, a Plan request, and `owner_`.

`AgentController` keeps the thread, the clock, all texts with `tr`, the rows for QML, `showProposed`, and the calls to `EditorSession`. Row states keep their names in QML through one `switch` over `Status`: `""`, `undone`, `applied`, `current`, `outOfDate`, `broken`.

**The order in `finish` matters:** join the thread, `conversation_.finish(result)`, then commit. Committing emits `documentChanged`, which builds the rows again and must see the finished turn.

```cpp
void AgentController::finish(AgentResult result) {
  end_run();
  conversation_.finish(std::move(result));
  const Turn& turn = conversation_.turns().back();
  // If the project was edited meanwhile, the result stays as a proposal that is out of date.
  if (!turn.plan && Conversation::is_proposal(turn)) commit(turn);
  if (conversation_.opens_by_itself()) openReview(turn.id);
  refresh();
  emit busyChanged();
}
```

#### Step 13. `agent_loop.cpp`

| New file in `src/agent/` | Holds |
|---|---|
| `agent_result.hpp` | `struct AgentResult` from `agent_loop.hpp` |
| `edit_review.hpp/.cpp` | `std::string review_request(const std::vector<EditIssue>&)`, `bool is_worse(const AgentResult& reviewed, const AgentResult& before, const ProjectDocument& original)`, and their constants `kMaxListedIssues` and `kReviewSlack` |
| `tool_runner.hpp/.cpp` | `ToolRunner`, and the JSON helpers that only it uses |

```cpp
/// Runs the tool calls of one agent run on its working document.
class ToolRunner {
 public:
  /// `perception` must outlive it.
  ToolRunner(const ProjectDocument& document, EditContext context, PerceptionContext& perception);
  /// Runs one tool call and returns its result for the model. A refused call is a result too.
  rfl::Generic run(const ToolCall& call);
  bool has_images() const;
  /// This turn's frames, each with its label. Tool messages can't carry images, so they follow
  /// the tool results as a user message.
  Message take_images();
  /// The working document, and what has been done to it so far.
  AgentResult result;
 private:
  rfl::Generic dispatch(const ToolCall& call);
  rfl::Generic look(const PerceptionTool& tool, const std::string& call_id,
                    const rfl::Generic& arguments);
  rfl::Generic edit(const OperationSpec& operation, const rfl::Generic& arguments);
};
```

`agent_loop.cpp` keeps `run_agent`: the calls to the model, the limits, the review round and the errors. `agent_loop.hpp` doesn't change for its users.

#### Step 14. `perception.cpp`

| New file in `src/agent/tools/` | Holds |
|---|---|
| `transcript_tools.cpp` | `get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers` |
| `library_tools.cpp` | `search_footage`, `get_asset_footage` |
| `frame_tools.cpp` | `view_frames` |
| `perception_common.hpp` | What at least two of these use: the types `Time`, `TrackId`, `Start`, `End`, and `inspect_track`, `to_array`, both `span`, and the template `tool<Params>`. Only these files include it, because it pulls in `rfl/json.hpp` |
| `perception_specs.hpp` | One declaration per tool: `PerceptionTool get_transcript_spec();` and so on, named `<tool>_spec` |

`perception.cpp` keeps only the registry. **The tools stay in the same order:** the model gets them in that order.

#### Step 15. `project/`

| New file in `src/project/` | Holds |
|---|---|
| `project_file_error.hpp` | `ProjectFileError` from `project_file.hpp` |
| `media_entry.hpp` | `MediaEntry` from `project_file.hpp` |
| `sqlite.hpp/.cpp` | In the namespace `editor::sqlite`: `[[noreturn]] void fail(int result, Code otherwise)`, `class Statement`, `run`, `transaction`, `pragma`. No other file in the folder calls `sqlite3_step` or `sqlite3_exec` |
| `media_files.hpp/.cpp` | From `project.cpp`: `absolute_path(path)`, `relative_to_project(media, project)`, `find_file(MediaEntry&, project)`, `set_file(MediaEntry&, path, project)`. `FileState` and `look_at` go along and stay private |

`project_file.hpp` and `project.hpp` include the first two, so their users don't change. The tables, the format number and the lock stay in `project_file.cpp`.

### 4.4 Checking

After each step: build, `ctest --preset app`, and compare with the baseline. New failures or warnings mean the step isn't done. The C++ hook formats and lints; by hand, see [desktop/AGENTS.md](../../AGENTS.md#style).

**Steps 2, 7, 8, 13 and 14 also need the byte comparison,** because most agent tests compare parsed JSON and don't see a changed order. Temporarily change `tests/agent_test.cpp`:

1. Include `<fstream>`, and add this before `struct FakeLlm`:

   ```cpp
   void record(const rfl::Generic& sent) {
     if (const char* path = std::getenv("AGENT_DUMP")) {
       std::ofstream(path, std::ios::app) << editor::json_text(sent) << "\n";
     }
   }
   ```
2. In `FakeLlm::complete`, after `requests.push_back(messages);`, call `record` for every message and every tool.
3. In `LibraryTools::use`, call `record` on the `data` of the result before it is converted.

Then run it once before the step and once after, each time after a build, and compare:

```
rm -f /tmp/before.txt; AGENT_DUMP=/tmp/before.txt build/app/agent_tests
rm -f /tmp/after.txt;  AGENT_DUMP=/tmp/after.txt  build/app/agent_tests
cmp /tmp/before.txt /tmp/after.txt
```

Make sure the first run really uses the old source. `cmp` must print nothing. Undo the change to the test; don't commit it.

**After steps 10, 11 and 12, run `qmllint` too:** `cmake --build build/app --target all_qmllint`. It reports four warnings today, all in `Main.qml`: `cursorPosition`, `displayName`, `undo` and `redo`.

**After steps 1, 3, 11 and 12, look at the window.** Open a project with a clip and a text with `build/app/editor.app` and check: names, durations and colours on the timeline, the track switches, the library with its index badges, the history, an agent turn, the thin lines between the panels, and the three project dialogs. For step 11 also: play, pause, step, scrub, solo a short track (the length must stay), add a file, move it away and locate it. For step 12: Plan, revise, discard, apply, undo. Say so if you can't do this.

### 4.5 Docs to update with the code

- Part 2, with each step:
  - Step 7: `src/document/` lists `generic`; `src/operations/` no longer lists what moved.
  - Step 8: new `src/model/AGENTS.md` and its shim `CLAUDE.md` with only `@AGENTS.md`. Move the lines about `stop`, `llm` and `chat_client` there from `src/agent/`, with the two gotchas about `ChatClient` (stopping, the token). `src/analysis/` and [desktop/AGENTS.md](../../AGENTS.md) name the new folder.
  - Step 9: `tests/AGENTS.md` lists the test. [desktop/AGENTS.md](../../AGENTS.md) says under Gotchas that the table in `tests/layers_test.cpp` decides which folder may include which.
  - Steps 10 to 15: the `AGENTS.md` of `timeline`, `app`, `agent` and `project` list the new files. In `src/app/`, `editor_session` no longer has the playhead.
- `src/app/AGENTS.md`: `row_model.hpp` also gives QML the fields that a row lists in `roles()`.
- [critiques/code-size.md](../critiques/code-size.md): status "partly answered by plan 15", with a link.
- This file and [README.md](../README.md): tracking. When all steps are in, record the line counts and test results in `results/15-simplify-code.md` and move this plan to `completed/`.
- `DECISIONS.md`: one entry with step 9, for the layer check and the folder `model` (15-d, 15-f). Part 1 needs none.

## 5. Decisions

| # | Topic | Decision | Status |
|---|---|---|---|
| 15-a | Scope | Only cuts that cost nothing | the user, 2026-12-25 |
| 15-b | What counts as a cost | Anything in the table in §3: a lost check, tool, rule, decision or compile-time name, a visible change, a migration, a larger app | proposed |
| 15-c | Roles | A table of names and members, not `Q_PROPERTY`. It needs one entry per field either way, and the rows stay plain structs | proposed |
| 15-d | Modules | Steps 7 to 15. New files in the existing folders, and one new folder, `model` | the user, 2026-12-25 |
| 15-e | Left for later | The QML files, when they are changed anyway. Folders are not regrouped | the user, 2026-12-25 |
| 15-f | Layers | A test with a table, not only documentation: today's two wrong dependencies got in although plan 13 describes the layers | the user, 2026-12-25 |
| 15-g | QML names | `session.playback.seek()` and `session.library.media`, without forwarding | the user, 2026-12-25 |
| 15-h | Second video player (S1 of the critique) | Stays. Removing it saves about 1,000 lines but ends its measurements | **open:** the user |

## 6. Risks

- **Plan 14 and [plan 15, long videos](../15-long-videos.md), change the same agent files.** Don't do steps 2, 8, 13 or 14 while someone is working on them. If part 2 comes first, their file names need an update: the tools of `perception.cpp` are in the files of step 14.
- **Two plans have the number 15.** Decisions 15-a to 15-e exist in both, so name the file when you refer to one.
- **Role names are checked only when the window runs.** The window tests cover the main ones; the look at the window covers the rest.
