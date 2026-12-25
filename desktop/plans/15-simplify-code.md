# 15: Less code, same app

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | The app's uncommitted work must be committed first (§4.1) |
| next_action | Run the goldfish test in a fresh session, then implement step 1 |

## 1. Problem

The critique [code-size.md](critiques/code-size.md) lists code in the desktop app that could go. The user wants the cuts that **cost nothing**: no feature, safety check, logged decision, tool or test lost, and nothing the user or the model sees changed.

**Done when** the six steps in §4 are in, every test that passed before passes, and the text sent to the model is the same byte for byte (§4.3).

**Expect about 245 fewer lines, 1.2 % of `src/`.** The critique estimated 2,800, but most of that has a cost (§3). This plan doesn't come near the 5× the user first asked for.

## 2. Technical plan

| Step | What | Lines, measured |
|---|---|---|
| 1 | List models: one table per row type instead of an enum, a name table and a switch | −119 |
| 2 | Agent JSON: build it with the existing `object({...})` | −49 |
| 3 | QML: one `Divider`, one `ProjectDialog` | −28 |
| 4 | `EditorSession`: one `attempt()` instead of 11 `try`/`catch` blocks | −27 |
| 5 | CMake: warning flags set once | −16 |
| 6 | Remove `ProjectFile::State::last`, which nothing reads | −6 |

The steps don't depend on each other. Each is one commit.

**These numbers come from a trial on 2026-12-25:** all six steps were made in a copy outside the repo, on the working tree of that day (`473d7df` plus uncommitted changes, 20,633 lines of C++ and QML). Preset `app`, before and after:

- All 526 tests ran without a failure. `Window.DrawsNewPicturesWhilePlaying` is skipped without a display.
- No new compiler warnings.
- The 4,181,761 bytes that the agent tests send to the scripted model were identical.
- With `QT_QPA_PLATFORM=cocoa`, `Window.EditsWithTheMouseAndKeys` failed **before and after**. `Window.TalksWithTheAgent` failed in 2 of 3 runs before. Neither comes from this plan, and fixing them is not part of it.

## 3. Alternatives

### Critique items left out because they cost something

| Critique | Cost |
|---|---|
| S1 second video player | Its measurements are not finished, and plan 13 keeps it so they can be repeated. It also found a real bug |
| S2 params checking, JSON writers | They define what the model sees. reflect-cpp's writer is not a replacement: it writes `\u001F` where ours writes `\u001f`, and throws on invalid UTF-8 (both tried) |
| S3 shared menu actions and keys | The menus would show keys they don't show today, and typing would disable menu items |
| S4 fewer operation files | Breaks the rule "one module per operation" |
| S5 Qt in the core | Breaks the rule that the core is plain C++, and [D-005](../../DECISIONS.md) |
| S6 one `edit(op, params)` for QML | Named commands become strings, so a typo is found only when it runs. Only the error helper is kept (step 4) |
| S8 proposal replay | Loses the check that a proposal leads to the document the user reviewed |
| S9 one tool type | An operation and a perception tool get different inputs, so a shared type would have fields that only one of them uses. Only the JSON part is kept (step 2) |
| S11 one background-work helper | The five stop in different ways: cancel, wait, drop what is queued, keep the loaded model. Joining them risks hangs for few lines |
| S13 field descriptions, schema check | Loses the check that shows format changes in review (plan 12, D11) |
| S14 media columns | Existing project files would need a migration |
| S15 speech download | Makes the app larger |

### Tried and dropped

**S12, a shared FFmpeg decode loop.** It worked and passed the tests, but saved only 4 lines, because the three decoders use different thread settings. Not worth touching playback for.

## 4. Detailed implementation

Paths are relative to `desktop/`. Line numbers are left out because the files are still changing: find code by name.

### 4.1 Before starting

1. **The existing work must be committed.** Most of the app was uncommitted when this was written. If `git status --short src tests CMakeLists.txt` isn't empty, stop and ask the user: don't commit or stash their work yourself.
2. Build and test with the preset `app`, and keep the list of failures as the baseline:

   ```
   export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
   cmake --preset app && cmake --build --preset app && ctest --preset app
   ```
3. Record the model's text (§4.3).

If a file no longer matches what a step describes, keep the step's rule and adapt the edit. If the rule no longer fits, skip that place and say so.

### 4.2 Steps

#### Step 1. List models

Files: `src/app/row_model.hpp`, `models.hpp`, `models.cpp`, `agent_controller.hpp`, `agent_controller.cpp`.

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

Files: `src/agent/tools.cpp`, `llm.cpp`, `agent_loop.cpp`, `perception.cpp`. Include `operations/apply_group.hpp`, which declares `object`, where it is missing.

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

New file `src/app/qml/Divider.qml`. CMake finds it by itself.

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

#### Step 4. `EditorSession::attempt`

Files: `src/app/editor_session.hpp`, `editor_session.cpp`. Replace `report` with this, and include `<functional>` in the header:

```cpp
/// Runs something that may throw. Tells the user and returns false if it does.
bool EditorSession::attempt(const std::function<void()>& action) {
  try {
    action();
    return true;
  } catch (const OperationError& refused) {
    emit message(text(plain_message(refused)));
  } catch (const std::exception& error) {
    emit message(QString::fromUtf8(error.what()));
  }
  return false;
}
```

The comment goes in the header, as elsewhere. Use it in all functions that call `report`. **What happens after a failure must stay as it is:**

| Function | After a failure |
|---|---|
| `togglePlaying` | Returns: `if (!attempt([&] { preview_->play(); })) return;` |
| `refresh_preview` | Stops the timer and emits `playingChanged`, then goes on to update the view. The message now comes just before these two instead of after; nothing depends on that order |
| `edit` | Still calls `refresh()` and returns the empty `applied` |
| `apply_proposal` | Returns false **without** `refresh()`, as when the project has changed: `bool applied = false; attempt([&] { applied = project_.apply_proposal(...); }); if (applied) refresh(); return applied;` |
| `undo`, `redo` | Still call `refresh()` |
| `addFiles`, `locate` | Nothing more. The whole old `try` block goes into the call, with `refresh()` and `mediaAdded` |
| `checkMedia` | Nothing more |
| `setBrief` | Still emits `briefChanged` |
| `put_footage` | Still calls `refresh_lists()` |

#### Step 5. CMake

In `CMakeLists.txt`, add `add_compile_options(-Wall -Wextra)` after `set(CMAKE_EXPORT_COMPILE_COMMANDS ON)`, and delete every `target_compile_options(<target> PRIVATE -Wall -Wextra)` (17 lines, some inside `if` blocks and in the function `add_suite`). Keep the `COMPILE_OPTIONS -fobjc-arc` of the two `.mm` files. The flags now also reach the targets Qt generates; the trial showed no new warnings.

#### Step 6. `State::last`

In `src/project/project_file.hpp`, delete `int last = 0;` from `State`. In `ProjectFile::load`, select only `head, version` and read them with `row.number(0)` and `row.integer(1)`. The file format doesn't change. Don't touch `modified_ns`: it is a column of existing files.

### 4.3 Checking

After each step: build, `ctest --preset app`, and compare with the baseline. New failures or warnings mean the step isn't done. The C++ hook formats and lints; by hand, see [desktop/AGENTS.md](../AGENTS.md#style).

**Step 2 also needs the byte comparison,** because most agent tests compare parsed JSON and don't see a changed order. Temporarily change `tests/agent_test.cpp`:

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

Then run it once before step 2 and once after, each time after a build, and compare:

```
rm -f /tmp/before.txt; AGENT_DUMP=/tmp/before.txt build/app/agent_tests
rm -f /tmp/after.txt;  AGENT_DUMP=/tmp/after.txt  build/app/agent_tests
cmp /tmp/before.txt /tmp/after.txt
```

Make sure the first run really uses the old source. `cmp` must print nothing. Undo the change to the test; don't commit it.

**After steps 1 and 3, look at the window.** Open a project with a clip and a text with `build/app/editor.app` and check: names, durations and colours on the timeline, the track switches, the library with its index badges, the history, an agent turn, the thin lines between the panels, and the three project dialogs. Say so if you can't do this.

### 4.4 Docs to update with the code

- `src/app/AGENTS.md`: `row_model.hpp` also gives QML the fields that a row lists in `roles()`.
- [critiques/code-size.md](critiques/code-size.md): status "partly answered by plan 15", with a link.
- This file and [README.md](README.md): tracking. When all steps are in, record the line counts and test results in `results/15-simplify-code.md` and move this plan to `completed/`.
- `DECISIONS.md`: nothing. No decision changes.

## 5. Decisions

| # | Topic | Decision | Status |
|---|---|---|---|
| 15-a | Scope | Only cuts that cost nothing | the user, 2026-12-25 |
| 15-b | What counts as a cost | Anything in the table in §3: a lost check, tool, rule, decision or compile-time name, a visible change, a migration, a larger app | proposed |
| 15-c | Roles | A table of names and members, not `Q_PROPERTY`. It needs one entry per field either way, and the rows stay plain structs | proposed |

## 6. Risks

- **Plan 14 changes the same agent files.** Don't do step 2 while someone is working on them.
- **Role names are checked only when the window runs.** The window tests cover the main ones; the look at the window covers the rest.
