# 16: Subfolders for the large source folders

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | [15-simplify-code.md](15-simplify-code.md), both parts: it adds and moves files in the same folders (§2.3). A goldfish test is possible before that |
| next_action | Run the goldfish test in a fresh session |

## 1. Problem

The user finds the desktop code hard to navigate: some folders hold so many files that it isn't clear what belongs together. After plan 15 (simplify) these are the largest, without `AGENTS.md`, `CLAUDE.md` and icons:

| Folder in `desktop/src/` | Files now | After this plan, at the top | Largest subfolder |
|---|---|---|---|
| `app/` | 37 | 3 | 14 |
| `app/qml/` | 36 | 4 | 15 |
| `operations/` | 33 | 10 | 12 |
| `engine/` | 32 | 4 | 11 |
| `agent/` | 27 | 9 | 9 |

All other folders have at most 13 files and stay as they are.

**Done when** the files are where §2.1 says, every test that passed before passes, and the docs in §4.4 name the new places. Nothing the user or the model sees changes, and no code changes except paths and the order of `#include` lines.

**Not included:** splitting large files, moving the folders of `src/` themselves, `tests/`, `app/icons/`, and anything outside `desktop/`.

## 2. Technical plan

### 2.1 Layout

Names without extension stand for all files with that name.

```
src/agent/               agent_loop agent_result edit_review tool_runner json_text
  prompts/               system_prompt system_prompt_text footage_log library_summary
                         revise_prompt, and system_v3.md, which is there already
  tools/                 tools perception perception_common perception_specs
                         transcript_tools library_tools frame_tools

src/app/                 main app_controller        (icons/ stays)
  agent/                 agent_controller conversation
  background/            indexer export_controller speech_model
  editor/                editor_session playback media_library media_importer
                         timeline_controller models row_model attempt
  playback_test/         player_controller measure
  settings/              model_settings key_store environment
  qml/                   Main StartWindow EditorView PlaybackTest
    agent/               AgentPanel AgentTurn ReviewCard IssueList OperationList
    controls/            Theme Icon Badge Caption Divider Toast Segmented TimeField
                         ConfirmDialog AppButton AppDialog AppMenu AppSwitch AppTextArea
                         AppTextField
    dialogs/             ExportDialog NewProjectDialog SettingsDialog ShortcutsDialog
    panels/              LibraryPanel InspectorPanel PreviewPanel HistoryPopup SpeechModelCard
    timeline/            TimelinePanel TrackHeader ClipBlock

src/engine/              preview preview_item
  drawing/               frame_drawer text_painter offscreen colour, and shaders/
  playback_test/         player video_item
  sound/                 sound_output mixer ring_buffer
  video/                 picture picture_store video_decoder video_source source_pool
                         frame_times

src/operations/          operation registry specs apply_group describe compare
  edits/                 add_clip move_clip trim_clip split_clip delete_clip remove_ranges
                         add_text update_text delete_text tracks read_tools
  support/               params make_spec common placement text_common ids
```

### 2.2 Rules

These decide where a file goes that isn't listed, now and later:

1. The top of a folder holds what other folders mostly use, or what ties the parts together. A subfolder holds one part of the job.
2. What a subfolder is for:

   | Subfolder | For |
   |---|---|
   | `agent/prompts` | text the model reads |
   | `agent/tools` | what the model can call |
   | `app/agent` | the conversation with the agent |
   | `app/background` | long work on threads |
   | `app/editor` | the open project and its lists |
   | `app/settings` | settings, key, environment |
   | `app/playback_test`, `engine/playback_test` | only the playback test window (plan 13 §4.1) |
   | `app/qml/controls` | building blocks without knowledge of projects |
   | `app/qml/agent`, `dialogs`, `panels`, `timeline` | parts of the window |
   | `engine/video`, `sound`, `drawing` | decoding pictures, playing sound, drawing with the GPU |
   | `operations/edits` | one module per operation, and the read tools |
   | `operations/support` | what several operations share |

3. Split a folder at about 15 files, and never for fewer than three.
4. An `#include` names the whole path from `src/`: `#include "engine/sound/mixer.hpp"`.
5. C++ namespaces, CMake targets and class names don't follow the folders. They stay as they are.
6. Subfolders get no `AGENTS.md` of their own. The parent's lists the files, grouped by subfolder.

### 2.3 Order with other plans

- **After [15-simplify-code.md](15-simplify-code.md).** It adds 26 files, moves the model client to `src/model/`, and names today's paths in 15 steps. The layout above includes its new files. Moving first would mean rewriting that plan and moving again.
- **Before the steps of [15-long-videos.md](15-long-videos.md)**, if they haven't started. If they have, wait for the running step to be committed: never move files while someone else is changing them.
- Plan 14's step E adds one tool to `agent/`. The order doesn't matter.

### 2.4 The trial

**Tried on 2026-12-25** in a copy outside the repo, on the source with all 15 steps of plan 15 (simplify) from that plan's own trial. Preset `app`, before and after the move:

- All 527 tests ran without a failure, among them the layer check of plan 15 (simplify). `Window.DrawsNewPicturesWhilePlaying` is skipped without a display.
- No new warnings from the compiler or `qmllint` (4 before, 4 after).
- The generated file with the agent's prompt is identical.
- The script stops, and moves nothing, when there is a file it doesn't know and when it runs a second time. Going back as in §4.5 left nothing behind.
- **Not checked:** nobody looked at the window, and `scripts/package_app.sh` was not run. If plan 15 is implemented differently from its trial, the script names the files that don't match.

## 3. Alternatives

| Idea | Why not |
|---|---|
| Move first, then plan 15 | See §2.3 |
| Put the folders of `src/` under `core/`, `media/`, `app/` | The user decided against it (plan 15 simplify, 15-e). The problem is files per folder, not the number of folders. This plan keeps every folder of `src/` in its place |
| Subfolders everywhere | `document/`, `footage/`, `analysis/`, `media/` and `project/` fit on one screen. A second level would only add clicks |
| A CMake library per subfolder | The targets already separate Qt from plain C++. `engine/` is split over three of them, by what they need and not by topic |
| Shorter includes through more include paths | Two files with the same name would clash, and an include would no longer say where a file is |
| `agent/model/` for the model client | Plan 15 (simplify) already gives it a folder of its own, `src/model/` |
| Move by hand or in several commits | 139 files and their includes. The script does it in seconds, and checks first that no file is forgotten |

## 4. Detailed implementation

All commands run in `desktop/`.

### 4.1 Before starting

1. All steps of plan 15 (simplify) are committed: `src/model/`, `src/app/conversation.hpp` and `tests/layers_test.cpp` exist. If not, stop.
2. `git status --short src tests CMakeLists.txt` prints nothing. If not, stop and ask the user. Don't commit or stash their work.
3. Ask the user whether another agent or person is working in `src/`. If so, wait.
4. Build and test, and keep the results as the baseline:

   ```
   export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
   cmake --preset app && cmake --build --preset app && ctest --preset app
   cmake --build build/app --target all_qmllint
   ```

### 4.2 The move

Save this as a file **outside the repo** and run it once with `python3 <file>`. Don't commit it.

```python
"""Moves desktop source files into subfolders and rewrites every path. Run once, from desktop/."""

import re
import subprocess
from pathlib import Path

# Folder -> the files that go there, by name without extension.
LAYOUT = {
    "agent/prompts": "footage_log library_summary revise_prompt system_prompt system_prompt_text",
    "agent/tools": "frame_tools library_tools perception perception_common perception_specs tools"
    " transcript_tools",
    "app/agent": "agent_controller conversation",
    "app/background": "export_controller indexer speech_model",
    "app/editor": "attempt editor_session media_importer media_library models playback row_model"
    " timeline_controller",
    "app/playback_test": "measure player_controller",
    "app/settings": "environment key_store model_settings",
    "app/qml/agent": "AgentPanel AgentTurn IssueList OperationList ReviewCard",
    "app/qml/controls": "AppButton AppDialog AppMenu AppSwitch AppTextArea AppTextField Badge"
    " Caption ConfirmDialog Divider Icon Segmented Theme TimeField Toast",
    "app/qml/dialogs": "ExportDialog NewProjectDialog SettingsDialog ShortcutsDialog",
    "app/qml/panels": "HistoryPopup InspectorPanel LibraryPanel PreviewPanel SpeechModelCard",
    "app/qml/timeline": "ClipBlock TimelinePanel TrackHeader",
    "engine/drawing": "colour frame_drawer offscreen text_painter",
    "engine/playback_test": "player video_item",
    "engine/sound": "mixer ring_buffer sound_output",
    "engine/video": "frame_times picture picture_store source_pool video_decoder video_source",
    "operations/edits": "add_clip add_text delete_clip delete_text move_clip read_tools"
    " remove_ranges split_clip tracks trim_clip update_text",
    "operations/support": "common ids make_spec params placement text_common",
}
# What stays at the top of each folder that is split.
STAYS = {
    "agent": "agent_loop agent_result edit_review json_text tool_runner",
    "app": "app_controller main",
    "app/qml": "EditorView Main PlaybackTest StartWindow",
    "engine": "preview preview_item",
    "operations": "apply_group compare describe operation registry specs",
}
CMAKE = [  # what the renaming below doesn't cover: old, new, how often it occurs
    ("generated/agent/system_prompt_text", "generated/agent/prompts/system_prompt_text", 1),
    ("src/engine/shaders", "src/engine/drawing/shaders", 5),
    ("file(GLOB editor_qml ", "file(GLOB_RECURSE editor_qml ", 1),
    (
        "PUBLIC src/app src/engine)",
        "PUBLIC src/app src/app/agent src/app/background\n"
        "    src/app/editor src/app/playback_test src/app/settings src/engine\n"
        "    src/engine/playback_test)",
        1,
    ),
]

src = Path("src")
moves = {  # "engine/mixer" -> "engine/sound/mixer"
    f"{Path(folder).parent}/{name}": f"{folder}/{name}"
    for folder, names in LAYOUT.items()
    for name in names.split()
}
stays = {f"{folder}/{name}" for folder, names in STAYS.items() for name in names.split()}

# Check everything before anything moves.
found = {
    f"{folder}/{file.name.split('.')[0]}"
    for folder in STAYS
    for file in (src / folder).iterdir()
    if file.is_file() and file.suffix != ".md"
}
planned = moves.keys() | stays
if found != planned:
    raise SystemExit(f"No place for: {sorted(found - planned)}\nMissing: {sorted(planned - found)}")
cmake = Path("CMakeLists.txt")
for old, _, count in CMAKE:
    if cmake.read_text().count(old) != count:
        raise SystemExit(f"CMakeLists.txt: expected {count} times: {old}")

for old, new in moves.items():
    (src / new).parent.mkdir(exist_ok=True)
    for file in sorted(src.glob(f"{old}.*")):
        subprocess.run(["git", "mv", file, (src / new).parent / file.name], check=True)
subprocess.run(["git", "mv", "src/engine/shaders", "src/engine/drawing/shaders"], check=True)

names = "|".join(sorted(moves, key=len, reverse=True))
path = re.compile(rf"(?<![\w/])(src/)?({names})(?=\.(?:hpp|cpp|mm|qml)\b)")
code = [f for root in ("src", "tests") for f in Path(root).rglob("*")]
for file in [cmake, *(f for f in code if f.suffix in {".hpp", ".cpp", ".mm"})]:
    text = file.read_text()
    changed = path.sub(lambda match: (match[1] or "") + moves[match[2]], text)
    if file == cmake:
        for old, new, _ in CMAKE:
            changed = changed.replace(old, new)
    if changed != text:
        file.write_text(changed)
```

The script checks everything before it changes anything. If it stops:

| Message | Do this |
|---|---|
| `No place for: [...]` | A file was added since this plan. Put it into `LAYOUT` or `STAYS` by the rules in §2.2, and into §2.1 |
| `Missing: [...]` | A file was removed or renamed. Take it out of both. If nearly every file is listed, the script has already run |
| `CMakeLists.txt: expected ...` | The line changed. Read what `CMAKE` replaces, below, and adapt the text or the count |

What it changes in `CMakeLists.txt` besides the paths:

- The generated prompt header goes to `generated/agent/prompts/`, to match its include.
- QML files are found in subfolders too (`GLOB_RECURSE`). `QT_RESOURCE_ALIAS` already uses only the file name, so all QML files stay in one module: **no QML file needs an `import`**, and `loadFromModule("Editor", "Main")` works as before.
- `editor_ui` gets each folder that has a `QML_ELEMENT` class as an include path, because the code Qt generates includes those headers by their bare name.
- The shaders' `BASE` moves along. They keep their resource path `:/engine/shaders`.

Then format, because the new paths change the order of the includes:

```
git diff HEAD --name-only --relative --diff-filter=d -- src tests | grep -E '\.(cpp|hpp|mm)$' | xargs uvx clang-format@21.1.8 -i
```

### 4.3 Checking

1. Run the commands of §4.1 step 4 again. No new failures, compiler warnings or `qmllint` warnings.
2. This prints nothing (no old path is left):

   ```
   grep -rnE '#include "(agent|app|engine|operations)/[a-z_]+\.hpp"' src tests | grep -vE '/(agent_loop|agent_result|edit_review|json_text|tool_runner|app_controller|preview|preview_item|apply_group|compare|describe|operation|registry|specs)\.hpp"'
   ```
3. `git diff HEAD -M --stat -- src` shows the moved files as renames, so `git log --follow` keeps working. In `src` and `tests` only `#include` lines change (in the trial: 139 renames, and no other changed line).
4. `scripts/package_app.sh` needs no change: `src/app/qml` and `src/app/icons` stay. The lint hook accepts subfolders too.
5. **Look at the window** with `build/app/editor.app`: start window, a project with a clip and a text, the four dialogs, icons on buttons. Say so if you can't.

### 4.4 Docs, in the same commit

| File | Change |
|---|---|
| `src/agent/AGENTS.md`, `src/app/AGENTS.md`, `src/engine/AGENTS.md`, `src/operations/AGENTS.md` | Group **Contents** under one line per subfolder, with its purpose from §2.2. The description of each file stays |
| `src/agent/AGENTS.md` | `src/app/model_settings` → `src/app/settings/model_settings` |
| `src/operations/AGENTS.md` | "Adding an operation": the module goes into `edits/` |
| `src/document/AGENTS.md` | `src/operations/params.cpp` → `src/operations/support/params.cpp` |
| [desktop/AGENTS.md](../AGENTS.md) | Rules 1, 3, 4 and 6 of §2.2, shortened, under Style |
| [15-long-videos.md](15-long-videos.md) | Its table of files and its text, as below |
| [14-agent-perception.md](14-agent-perception.md) | Only step E, if it is still open: its tool goes into `src/agent/tools/` |
| `DECISIONS.md` | One entry with the next free number `D-…`: 16-a to 16-d |
| This file, [README.md](README.md) | Tracking. Results in `results/16-subfolders.md`, then move this plan to `completed/` and update the links to it |

New paths for `15-long-videos.md`, unless that work is done by then:

| Before | After |
|---|---|
| `src/agent/library_summary.cpp`, `footage_log.cpp`, `system_prompt.cpp`, `outline.*` (new) | `src/agent/prompts/` |
| `src/agent/perception.cpp`, `tools.cpp`, `bulk_cuts.*` (new) | `src/agent/tools/`. Plan 15 (simplify) has moved the tools out of `perception.cpp`; name the file that has them now |
| `src/app/indexer.*` | `src/app/background/` |
| `src/app/models.cpp`, `editor_session.*`, `timeline_controller.*` | `src/app/editor/` |
| `src/app/measure.*` | `src/app/playback_test/` |
| `qml/TimelinePanel.qml` | `qml/timeline/` |

**Don't change** finished plans, critiques, results and old decisions: they describe the code of their time.

### 4.5 Commit

One commit for all of it, only when the user asks for one. To go back before that: `git restore --staged --worktree src tests CMakeLists.txt`, which was tried. This is safe only because §4.1 made sure that nothing else was uncommitted there.

## 5. Decisions

| # | Topic | Decision | Status |
|---|---|---|---|
| 16-a | Subfolders | Split the five largest folders by job, without other changes | the user asked for it, 2026-12-25 |
| 16-b | Layout | §2.1 | shown to the user in an earlier form, 2026-12-25; the places of plan 15's new files are proposed |
| 16-c | Order | After plan 15 (simplify). The first proposal said before | proposed |
| 16-d | `AGENTS.md` | One per folder of `src/`, none in subfolders | proposed |

16-a doesn't reverse 15-e in plan 15 (simplify), "Folders are not regrouped": that was about the folders of `src/`, which stay.

## 6. Risks

- **Work on open branches conflicts.** Git follows renames when merging, but new files land in the old folders. Merge other desktop branches first.
- **`agent_loop` and `prompts/` include each other**, as today: the loop builds the prompt, and the prompt needs `AgentOptions`. Subfolders make this more visible but don't solve it. The layer check looks only at the folders of `src/`.
- **Old paths in old documents** no longer open. `git log --follow` or a search by file name finds the file.
