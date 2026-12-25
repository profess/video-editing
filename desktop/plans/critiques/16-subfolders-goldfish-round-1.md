# Goldfish test: `desktop/plans/16-subfolders.md`, round 1

| Field | Value |
|---|---|
| reviewed_revision | `868aee8` |
| scope | the whole plan |
| reviewer | a fresh subagent without the discussion |
| outcome | changes-needed |
| resolution | fixed in [the plan](../completed/16-subfolders.md); the order was changed afterwards by the user, so the plan's file counts differ from the ones here |

Reviewed at commit `868aee8`. The repo was not changed and nothing was built.

**How I checked the script.** I copied `src/`, `tests/` and `CMakeLists.txt` into a scratch git repo. There I added stubs for plan 15's new files and its main `CMakeLists.txt` edits. Then I ran the embedded script, the format command, the grep of §4.3 and the rollback of §4.5. The scratch copy is deleted. I did not repeat the build, the tests or `qmllint`; for those I only have the spec's trial.

## 1. Comprehension

**What:** Five folders in `desktop/src/` (`agent`, `app`, `app/qml`, `engine`, `operations`) are split into subfolders by job. A one-time Python script does four things:
- It checks that every file has a planned place.
- It moves the files with `git mv`.
- It rewrites `#include` paths and the paths in `CMakeLists.txt`.
- It makes four extra CMake edits: the generated prompt header, the shaders, the recursive QML search and the include paths for Qt's generated code.

**Why:** The user finds folders with 27 to 37 files hard to navigate. Behaviour, namespaces, targets and class names stay the same.

**Order:**
1. Plan 15 (simplify) is fully committed.
2. The tree is clean and nobody else is working in `src/`.
3. Build and test for a baseline.
4. Run the script, then clang-format.
5. Repeat the checks and look at the window.
6. Update the docs.
7. Make one commit, when the user asks for it.

It should land before `15-long-videos.md` starts, or between its steps. Its order relative to plan 14 step E doesn't matter.

**Excluded:** splitting large files, regrouping the folders of `src/` themselves, `tests/`, `app/icons/`, anything outside `desktop/`, one CMake library per subfolder, and `AGENTS.md` files in subfolders.

## 2. Critic

### What held up

- **All files are accounted for.** §2.1 and the script agree. Together they cover every file present today and every file plan 15 adds to, moves out of or creates in these folders.
- **The counts are right.** The "files now", "at the top" and "largest subfolder" columns, the 13-file maximum elsewhere and the 139 moves all match.
- **The script behaves as described.**
  - The four `CMAKE` replacements match 1, 5, 1 and 1 times after plan 15's step 5.
  - On today's tree it stops, naming the files that don't fit. A second run also stops.
- **The commands work in zsh on macOS.** After formatting, only `#include` lines had changed in the real files. The §4.3 grep printed nothing, and the rollback left a clean tree with no empty folders.

### Verified problems

**1. Should fix. §2.1 against §2.2: three placements break the plan's own rules.** The rules are meant to place future files, and they go into the `AGENTS.md` files.

| File | Placed in | Conflict |
|---|---|---|
| `TimeField.qml` | `qml/controls`, "without knowledge of projects" | It has `required property EditorSession session` |
| `ids` | `operations/support`, "what several operations share" | No operation includes it. Its users are `app/editor_session`, `cli/main` and `project/project`, so rule 1 puts it at the top |
| `media_importer` | `app/editor`, "the open project and its lists" | It uses a `QThreadPool`, and `src/app/AGENTS.md` describes it as working "on threads". That fits `app/background`, "long work on threads" |

*Fix:* move these files, or reword the purposes. For example, `controls` could be "small building blocks", and `background` "work that outlives a command". If files move, update §2.1, `LAYOUT`/`STAYS`, the §1 counts and the exclusion list in the §4.3 grep.

**2. Should fix. §2.2 rule 6 and 16-d: departs from a root rule without saying so.** The root `AGENTS.md` wants an `AGENTS.md` and shim in "every significant source directory" when it is created. The plan creates 17 new folders without them. Neither §3 nor 16-d mentions the root rule.
*Fix:* add a line to §3 and 16-d explaining why these subfolders don't count as significant. Say that the exception is recorded in `desktop/AGENTS.md`.

**3. Should fix. §4.1 step 4 and §4.3 step 1: the warning comparison isn't sound.** If `build/app` is up to date, the baseline build compiles nothing and shows no compiler warnings. After the move nearly everything recompiles, so old warnings look new.
*Fix:* use `cmake --build --preset app --clean-first` for the baseline.

**4. Should fix. §4.4: active plans outside the table are not covered.** `13-desktop-app.md` is `implementing` and names `app/model_settings`, `engine/frame_times.hpp` and `app/qml/`. It is in neither the change list nor the "don't change" list, which covers only finished plans, critiques, results and old decisions.
*Fix:* name plan 13 in one of the two lists.

**5. Should fix. §4.3 step 5 and §4.4: the plan could be completed with a required check open.** If nobody can look at the window, the spec only says "Say so". The same commit still moves the plan to `completed/`. The convention in `plans/README.md` forbids that with required checks unfinished.
*Fix:* say that the plan stays `implementing`, with the window check as `next_action`, until someone has looked.

**6. Minor. §4.2: `app/agent/` can hide `src/agent/`.** `src/app` comes before `src` on the include path of `editor_ui` (seen in `compile_commands.json`). Once `src/app/agent/` exists, `#include "agent/x.hpp"` finds `src/app/agent/x.hpp` first.
- No names collide today.
- An include that breaks rule 4 this way would still compile, and the layer check would count it as the folder `agent`.
- §3 rejects extra include paths for this same reason, yet the script adds six.

*Fix:* add a gotcha to `src/app/AGENTS.md`: no file in `app/agent/` may share a name with one in `src/agent/`.

**7. Minor. §4.3 step 3: the command doesn't show what it claims.** `--stat -- src` can't show that only `#include` lines changed, and it leaves out `tests`.
*Fix:* add this, which should print nothing:
```
git diff HEAD -M -- src tests | grep -E '^[+-]' | grep -vE '^(\+\+\+|---)|#include'
```

**8. Minor. §4.5: the rollback also discards doc edits.** It restores the `AGENTS.md` files under `src/` (tested), but not `DECISIONS.md`, `desktop/AGENTS.md` or the plans.
*Fix:* say that the command is for use before §4.4.

**9. Minor. §4.2: `.DS_Store` stops the script with a misleading message.** The result is `No place for: ['app/']`, and the table then says to add the file to the layout. None exists there today, but Finder can create one at any time.
*Fix:* skip names that start with a dot in `found`.

**10. Minor. §4.4: the target file for `get_clips` is left open.** "Name the file that has them now" has no answer for this new tool. After plan 15 (simplify), `perception.cpp` is only a registry, and none of the three tool files covers project clips.
*Fix:* name the file.

**11. Minor. Wording.**
- §2.3 says plan 15 adds 26 files. That is part 2 only; `Divider.qml` and `attempt.hpp` make 28.
- Rule 3, "never for fewer than three", doesn't say three of what. `app/agent` has two names and four files.
- `qml/controls` starts at 15, which is already the limit for splitting.
- When the plan moves to `completed/`, its own relative links break too. §4.4 mentions only links to it.

### Suspicions, not verified

- **Packaging.** "`package_app.sh` needs no change" is reasoned, not tested. The script passes `-qmldir=src/app/qml` to `macdeployqt`, which should search subfolders. Running it once in §4.3 would settle it.
- **Differences from plan 15's trial.** My stubs follow that plan's text. If its real `CMakeLists.txt` edits differ, the script's count check stops only for the four `CMAKE` entries. Other mismatches would show up in the build.

## 3. Readiness

**Nearly.** Once plan 15 is done, the move can be run as written. I found no error in the script that would stop it or damage anything.

**Questions an implementer would still have:**
1. Do `TimeField`, `ids` and `media_importer` stay where §2.1 puts them, and which wording of the rules goes into the `AGENTS.md` files?
2. What happens to the paths in plan 13?
3. Which file does `get_clips` go into?
4. What is the plan's status if nobody can look at the window?

**Decisions that need the user:**
- **16-b:** the final layout. The user saw only an earlier form.
- **16-c:** moving after plan 15. The first proposal said before.
- **16-d:** no `AGENTS.md` in subfolders, as an exception to the root rule.

The implementer must also ask whether anyone else is working in `src/`, and wait for the user before committing.

## 4. Outcome

**`changes-needed`**: the script, layout coverage and commands hold up with no blockers, but three placements contradict the rules the plan would make permanent, and the baseline, plan 13, the completion rule and the `AGENTS.md` exception need short text fixes. A scoped recheck of those edits is enough, plus a new dry run of the script if the layout changes.
