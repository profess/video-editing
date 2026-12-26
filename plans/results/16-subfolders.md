# Plan 16: moving the files, 2026-12-25

The move of [16-subfolders.md](../completed/16-subfolders.md), made on commit `868aee8`.

| Folder in `desktop/src/` | Files before | At the top now | Largest subfolder |
|---|---|---|---|
| `app/` | 30 | 3 | 11 |
| `app/qml/` | 35 | 4 | 13 |
| `operations/` | 33 | 12 | 12 |
| `engine/` | 32 | 4 | 11 |
| `agent/` | 22 | 9 | 9 |

124 files moved, and git sees all of them as renames. In `src/` and `tests/` only `#include` lines changed.

| Check | Before | After |
|---|---|---|
| Tests, preset `app` | 526, none failed, 1 skipped | the same |
| Tests, preset `debug` (without Qt) | not run | 477, none failed |
| Compiler and linker warnings | 7 | 7 |
| `qmllint` warnings | 4 | 4 |
| Generated file with the agent's prompt | | identical |

- **The window:** the five window tests passed with a real display, `Window.DrawsNewPicturesWhilePlaying` included. Four of their screenshots were looked at: start window, settings, a project with a clip and a text, and a proposal under review. Icons, colours, panels and the preview were right. The other three dialogs were not opened by hand.
- **Packaging** was checked in the trial copy, so as not to replace the app that was running: the packaged app starts. `package_app.sh` failed there at the disk image with "No space left on device", because it wrote the image into the folder the image was made from. The move didn't cause this. The script now writes it next to that folder and moves it in, and it finishes.
