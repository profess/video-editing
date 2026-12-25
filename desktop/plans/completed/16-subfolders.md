# 16: Subfolders for the large source folders

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | needs-retest |
| reviewed_revision | `868aee8`, before the fixes for round 1 and the changed order |
| review_evidence | [round 1](../critiques/16-subfolders-goldfish-round-1.md): changes needed, no blockers. The findings were fixed. The user asked for the implementation right after that, without a second round |
| blocked_by | none |
| next_action | none |

**Implemented 2026-12-25:** [results](../results/16-subfolders.md).

## 1. Problem

The user finds the desktop code hard to navigate: some folders hold so many files that it isn't clear what belongs together. These are the largest, without `AGENTS.md`, `CLAUDE.md` and icons:

| Folder in `desktop/src/` | Files now | After this plan, at the top | Largest subfolder |
|---|---|---|---|
| `app/` | 30 | 3 | 11 |
| `app/qml/` | 35 | 4 | 13 |
| `operations/` | 33 | 12 | 12 |
| `engine/` | 32 | 4 | 11 |
| `agent/` | 22 | 9 | 9 |

All other folders have at most 11 files and stay as they are.

**Done when** the files are where §2.1 says, every test that passed before passes, and the docs in §4.4 name the new places. Nothing the user or the model sees changes, and no code changes except paths and the order of `#include` lines.

**Not included:** splitting large files, moving the folders of `src/` themselves, `tests/`, `app/icons/`, and anything outside `desktop/`.

## 2. Technical plan

### 2.1 Layout

Names without extension stand for all files with that name.

```
src/agent/               agent_loop llm chat_client stop json_text
  prompts/               system_prompt system_prompt_text footage_log library_summary
                         revise_prompt, and system_v3.md, which is there already
  tools/                 tools perception

src/app/                 main app_controller        (icons/ stays)
  background/            indexer export_controller speech_model
  conversation/          agent_controller
  editor/                editor_session media_importer timeline_controller models
                         row_model
  playback_test/         player_controller measure
  settings/              model_settings key_store environment
  qml/                   Main StartWindow EditorView PlaybackTest
    controls/            Theme Icon Badge Caption Toast Segmented ConfirmDialog
                         AppButton AppDialog AppMenu AppSwitch AppTextArea AppTextField
    conversation/        AgentPanel AgentTurn ReviewCard IssueList OperationList
    dialogs/             ExportDialog NewProjectDialog SettingsDialog ShortcutsDialog
    panels/              LibraryPanel InspectorPanel PreviewPanel HistoryPopup SpeechModelCard
                         TimeField
    timeline/            TimelinePanel TrackHeader ClipBlock

src/engine/              preview preview_item
  drawing/               frame_drawer text_painter offscreen colour, and shaders/
  playback_test/         player video_item
  sound/                 sound_output mixer ring_buffer
  video/                 picture picture_store video_decoder video_source source_pool
                         frame_times

src/operations/          operation registry specs apply_group describe compare ids
  edits/                 add_clip move_clip trim_clip split_clip delete_clip remove_ranges
                         add_text update_text delete_text tracks read_tools
  support/               params make_spec common placement text_common
```

### 2.2 Rules

These decide where a file goes that isn't listed, now and later:

1. The top of a folder holds what other folders mostly use, or what ties the parts together. A subfolder holds one part of the job.
2. What a subfolder is for:

   | Subfolder | For |
   |---|---|
   | `agent/prompts` | text the model reads |
   | `agent/tools` | what the model can call |
   | `app/background` | long jobs with progress: indexing, export, downloads |
   | `app/conversation` | the window's side of the agent: requests, review, applying. The agent itself is `src/agent/` |
   | `app/editor` | the open project: its commands, lists, playback, and adding files |
   | `app/settings` | settings, key, environment |
   | `app/playback_test`, `engine/playback_test` | only the playback test window (plan 13 §4.1) |
   | `app/qml/controls` | building blocks without knowledge of projects |
   | `app/qml/conversation`, `dialogs`, `panels`, `timeline` | parts of the window |
   | `engine/video`, `sound`, `drawing` | decoding pictures, playing sound, drawing with the GPU |
   | `operations/edits` | one module per operation, and the read tools |
   | `operations/support` | what several operations share |

3. When a folder grows past about 15 files, look for a part to split off. Don't make a subfolder for a single class, unless a plan already adds to it: `app/conversation` gets a second one from plan 15 (simplify), step 12.
4. An `#include` names the whole path from `src/`: `#include "engine/sound/mixer.hpp"`.
5. C++ namespaces, CMake targets and class names don't follow the folders. They stay as they are.
6. Subfolders get no `AGENTS.md` of their own. The parent's lists the files, grouped by subfolder. The root [AGENTS.md](../../../AGENTS.md) asks for one in every *significant* source directory; these are parts of one that has it.
7. No subfolder of `app/` or `engine/` is named like a folder of `src/`. `src/app` comes before `src` on the include path of `editor_ui`, so `app/agent/x.hpp` would hide `agent/x.hpp`.

### 2.3 Order with other plans

**Before [15-simplify-code.md](../15-simplify-code.md) and [15-long-videos.md](../15-long-videos.md)**, as the user decided on 2026-12-25. Neither had started. Both name paths in these folders, so this change updates them (§4.4). Plan 15 (simplify) also adds files:

| New file | Goes to |
|---|---|
| `agent_result`, `edit_review`, `tool_runner` | `src/agent/` |
| `perception_common`, `perception_specs`, `transcript_tools`, `library_tools`, `frame_tools` | `src/agent/tools/` |
| `attempt`, `playback`, `media_library` | `src/app/editor/` |
| `conversation` | `src/app/conversation/` |
| `Divider.qml` | `src/app/qml/controls/` |

Its step 8 still moves `llm`, `chat_client` and `stop` from `src/agent/` to `src/model/`.

### 2.4 The trial

Tried on 2026-12-25 in a copy outside the repo, on the source with all steps of plan 15 (simplify) from that plan's own trial: all 527 tests, the warnings and the agent's prompt were the same before and after the move. So the layout also fits what that plan leads to. What happened in the repo is in [results/16-subfolders.md](../results/16-subfolders.md).

## 3. Alternatives

| Idea | Why not |
|---|---|
| Plan 15 (simplify) first, then the move | The first version of this plan. No paths in that plan would change, but the move would wait for a much larger change that has had no goldfish test |
| Put the folders of `src/` under `core/`, `media/`, `app/` | The user decided against it (plan 15 simplify, 15-e). The problem is files per folder, not the number of folders. This plan keeps every folder of `src/` in its place |
| `app/agent/` and `app/qml/agent/` | Easily confused with `src/agent/` (the user asked what the difference was), and it could hide its headers (rule 7) |
| `AGENTS.md` in each subfolder | 17 more files and as many shims, for folders of 3 to 14 files. What a file is for would be split over two levels |
| Subfolders everywhere | `document/`, `footage/`, `analysis/`, `media/` and `project/` fit on one screen. A second level would only add clicks |
| A CMake library per subfolder | The targets already separate Qt from plain C++. `engine/` is split over three of them, by what they need and not by topic |
| Shorter includes through more include paths | Two files with the same name would clash, and an include would no longer say where a file is |
| `agent/model/` for the model client | Plan 15 (simplify) gives it a folder of its own, `src/model/`. Until then it stays at the top |
| Move by hand or in several commits | About 130 files and their includes. The script does it in seconds, and checks first that no file is forgotten |

## 4. Detailed implementation

All commands run in `desktop/`.

### 4.1 Before starting

1. No step of the two plans 15 is under way.
2. `git status --short src tests CMakeLists.txt` prints nothing. If not, stop and ask the user. Don't commit or stash their work.
3. Ask the user whether another agent or person is working in `src/`. If so, wait.
4. Build and test, and keep the results as the baseline:

   ```
   export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
   cmake --preset app && cmake --build --preset app --clean-first && ctest --preset app
   cmake --build build/app --target all_qmllint
   ```

   `--clean-first` compiles everything, so that all old warnings are in the baseline.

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
    "agent/tools": "perception tools",
    "app/background": "export_controller indexer speech_model",
    "app/conversation": "agent_controller",
    "app/editor": "editor_session media_importer models row_model"
    " timeline_controller",
    "app/playback_test": "measure player_controller",
    "app/settings": "environment key_store model_settings",
    "app/qml/controls": "AppButton AppDialog AppMenu AppSwitch AppTextArea AppTextField Badge"
    " Caption ConfirmDialog Icon Segmented Theme Toast",
    "app/qml/conversation": "AgentPanel AgentTurn IssueList OperationList ReviewCard",
    "app/qml/dialogs": "ExportDialog NewProjectDialog SettingsDialog ShortcutsDialog",
    "app/qml/panels": "HistoryPopup InspectorPanel LibraryPanel PreviewPanel SpeechModelCard"
    " TimeField",
    "app/qml/timeline": "ClipBlock TimelinePanel TrackHeader",
    "engine/drawing": "colour frame_drawer offscreen text_painter",
    "engine/playback_test": "player video_item",
    "engine/sound": "mixer ring_buffer sound_output",
    "engine/video": "frame_times picture picture_store source_pool video_decoder video_source",
    "operations/edits": "add_clip add_text delete_clip delete_text move_clip read_tools"
    " remove_ranges split_clip tracks trim_clip update_text",
    "operations/support": "common make_spec params placement text_common",
}
# What stays at the top of each folder that is split.
STAYS = {
    "agent": "agent_loop chat_client json_text llm stop",
    "app": "app_controller main",
    "app/qml": "EditorView Main PlaybackTest StartWindow",
    "engine": "preview preview_item",
    "operations": "apply_group compare describe ids operation registry specs",
}
CMAKE = [  # what the renaming below doesn't cover: old, new, how often it occurs
    ("generated/agent/system_prompt_text", "generated/agent/prompts/system_prompt_text", 1),
    ("src/engine/shaders", "src/engine/drawing/shaders", 5),
    ("file(GLOB editor_qml ", "file(GLOB_RECURSE editor_qml ", 1),
    (
        "PUBLIC src/app src/engine)",
        "PUBLIC src/app src/app/background src/app/conversation\n"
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
    if file.is_file() and file.suffix != ".md" and not file.name.startswith(".")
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
   grep -rnE '#include "(agent|app|engine|operations)/[a-z_]+\.hpp"' src tests | grep -vE '/(agent_loop|chat_client|json_text|llm|stop|app_controller|preview|preview_item|apply_group|compare|describe|ids|operation|registry|specs)\.hpp"'
   ```
3. Only `#include` lines changed. This prints nothing:

   ```
   git diff HEAD -M -- src tests ':!*.md' | grep -E '^[+-]' | grep -vE '^(\+\+\+|---)|#include'
   ```

   `git diff HEAD -M --summary -- src | grep -c rename` counts the renames.
4. Run `scripts/package_app.sh`. It needs no change. The lint hook accepts subfolders too.
5. **Look at the window** with `build/app/editor.app`: start window, a project with a clip and a text, the four dialogs, icons on buttons. If you can't, say so, and leave this plan at `implementing` with this check as `next_action` until someone has looked.

### 4.4 Docs, in the same commit

| File | Change |
|---|---|
| `src/agent/AGENTS.md`, `src/app/AGENTS.md`, `src/engine/AGENTS.md`, `src/operations/AGENTS.md` | Group **Contents** under one line per subfolder, with its purpose from §2.2. The description of each file stays |
| `src/agent/AGENTS.md` | `src/app/model_settings` → `src/app/settings/model_settings` |
| `src/operations/AGENTS.md` | "Adding an operation": the module goes into `edits/` |
| `src/document/AGENTS.md` | `src/operations/params.cpp` → `src/operations/support/params.cpp` |
| [desktop/AGENTS.md](../../AGENTS.md) | Rules 1, 3, 4, 6 and 7 of §2.2, shortened, under Style |
| [15-long-videos.md](../15-long-videos.md) | Its table of files and its text, as below |
| [14-agent-perception.md](../14-agent-perception.md) | Only step E, if it is still open: its tool goes into `src/agent/tools/` |
| `DECISIONS.md` | One entry with the next free number `D-…`: 16-a to 16-d |
| This file, [README.md](../README.md) | Tracking. Results in `results/16-subfolders.md`. Once every check of §4.3 is done, move this plan to `completed/` and update the links to it and in it |

New paths for `15-long-videos.md`, unless that work is done by then:

| Before | After |
|---|---|
| `src/agent/library_summary.cpp`, `footage_log.cpp`, `system_prompt.cpp`, `outline.*` (new) | `src/agent/prompts/` |
| `src/agent/perception.cpp`, `tools.cpp`, `bulk_cuts.*` (new) | `src/agent/tools/`. Plan 15 (simplify) has moved the tools out of `perception.cpp`; name the file that has them now. The new `get_clips` gets its own, `project_tools.cpp` |
| `src/app/indexer.*` | `src/app/background/` |
| `src/app/models.cpp`, `editor_session.*`, `timeline_controller.*` | `src/app/editor/` |
| `src/app/measure.*` | `src/app/playback_test/` |
| `qml/TimelinePanel.qml` | `qml/timeline/` |

**Don't change** finished plans, critiques, results, old decisions, or [13-desktop-app.md](../13-desktop-app.md): its stages are built, and it describes the code of that time.

### 4.5 Commit

One commit for all of it, only when the user asks for one. To go back before you start on the docs (it would also undo changes to `AGENTS.md` files in `src/`): `git restore --staged --worktree src tests CMakeLists.txt`, which was tried. This is safe only because §4.1 made sure that nothing else was uncommitted there.

## 5. Decisions

| # | Topic | Decision | Status |
|---|---|---|---|
| 16-a | Subfolders | Split the five largest folders by job, without other changes | the user asked for it, 2026-12-25 |
| 16-b | Layout | §2.1 | shown to the user in an earlier form; the user asked to implement it, 2026-12-25. Changed since that form: `conversation` instead of `agent` in `app/` and `app/qml/`, `TimeField` with the panels, `ids` at the top, and the model client at the top of `agent/` |
| 16-c | Order | Before both plans 15 | the user, 2026-12-25 |
| 16-d | `AGENTS.md` | One per folder of `src/`, none in subfolders, as rule 6 says | proposed in the plan the user asked to implement |

16-a doesn't reverse 15-e in plan 15 (simplify), "Folders are not regrouped": that was about the folders of `src/`, which stay.

## 6. Risks

- **Work on open branches conflicts.** Git follows renames when merging, but new files land in the old folders. Merge other desktop branches first.
- **`agent_loop` and `prompts/` include each other**, as today: the loop builds the prompt, and the prompt needs `AgentOptions`. Subfolders make this more visible but don't solve it. The layer check looks only at the folders of `src/`.
- **Old paths in old documents** no longer open. `git log --follow` or a search by file name finds the file.
