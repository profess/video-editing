# src/project/

## Purpose
The open project and its file (plan 13 §2.2 and §2.3, D-010).

## Contents
- `project.hpp/.cpp`: `Project`: document, version, undo history, media and footage indexes. The only way to change any of them.
- `project_file.hpp/.cpp`: the same things in one SQLite file: format number, lock, and the tables.
- `sqlite.hpp/.cpp`: a thin layer over SQLite that turns its errors into `ProjectFileError`. Nothing else here steps statements.
- `media_entry.hpp`, `media_files.hpp/.cpp`: a media file of the project, and finding it again after it or the project was moved.
- `project_file_error.hpp`: why a file can't be read or written, in words for the user.

## How it fits in
Edits go through `src/operations/apply_group`. `EditorSession` in `src/app/` is the only caller of `commit` and `apply_proposal`.

## Gotchas
- UI thread only. Other threads get copies of the document.
- A change is written first and counts afterwards, so a failed write changes nothing.
- The file is locked while it is open; a second opener gets `in_use`.
- Every undo step stores its whole document. The current one is that of the newest step that isn't undone.
- A proposal is replayed with the ids it used and must lead to the document that was reviewed, or it throws `ProposalMismatch`.
- A higher format number than ours is refused. Raise it when the tables change, and upgrade older files in `ProjectFile::open`, in the same transaction as the new number.
- Format 3 has the columns `is_still` and `transparent_permille` (plan 24). Finding a still again checks its size, as its length says nothing.
- `set_can_smooth_motion` says what this Mac can make, for new edits. It isn't saved, and repeating a proposal doesn't ask.
- The brief is not part of the document: undo doesn't touch it, and it doesn't raise the version.
