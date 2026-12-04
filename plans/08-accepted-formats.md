# 08: Make accepted upload formats clear

Status: **draft spec, not goldfish-tested** (2026-12-01). Requested by the user on 2026-12-01; built **after A2** (user, 2026-12-01), because A2 adds audio-only uploads and A3 makes every accepted format previewable, so the messages below are accurate the first time. Rows marked *(rec.)* in §6 are recommendations the user has not confirmed.

Read first: root [AGENTS.md](../AGENTS.md); [backend/AGENTS.md](../backend/AGENTS.md); `backend/app/media/AGENTS.md`, `app/api/AGENTS.md`; [frontend/AGENTS.md](../frontend/AGENTS.md), `frontend/src/features/library/AGENTS.md`, `frontend/src/shared/AGENTS.md`; [07-a2-compositor-renderer.md](completed/07-a2-compositor-renderer.md) §2.1 (audio-only assets), §2.5 (`/capabilities`).

## 1. Problem

The backend accepts any file FFmpeg can read that has a video stream (after A2: or an audio stream), up to 2 GB. Users can't tell:

- The library's empty state says only "Drop video files here or click to upload": no formats, no size limit.
- The file picker filters on `video/*`, which some systems don't map to `.mkv`, `.mts`, `.mxf`; drag-and-drop accepts anything.
- Nothing is checked before uploading, so a 3 GB file or a PDF uploads completely before it is rejected.
- A rejection says "is not a video the server can read", without the reason the server knows (no video stream, unreadable, empty).
- The 2 GB limit is hard-coded in the frontend's message.

## 2. Technical plan

1. **One source of truth.** The backend publishes the upload rules in `GET /capabilities` under `upload`: `{max_bytes, kinds: ["video", "audio"], extensions: [...], label}`. `extensions` is a **list of common examples** used for the picker filter and the help text, not a whitelist (the server still decides by probing). `label` is the short human text, e.g. "MP4, MOV, MKV, WebM, AVI, MP3, WAV, M4A and most camera formats".
2. **Say it where people upload.** The library's drop zone (empty state) and the Upload button's tooltip show `label` and "up to 2 GB" (from `max_bytes`).
3. **A wider picker filter.** `accept` = `video/*,audio/*` plus every extension in the list.
4. **Check before uploading.** Files over `max_bytes`, and files whose extension is in a small **known-not-media** list (`.pdf .doc .docx .txt .zip .jpg .jpeg .png .gif .heic`), are rejected in the browser with a toast naming what is accepted; nothing is uploaded. Unknown extensions are uploaded and the server decides. *(Images are rejected until still images exist; roadmap.)*
5. **Specific rejection reasons.** `UnsupportedMedia` carries a `reason` code in `details`: `empty`, `unreadable`, `no_media_stream`, `no_dimensions`, `no_frame_rate`, `no_duration`. The frontend maps each to a sentence ("has no video or audio track", "couldn't be read — is it damaged?", …).

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| A strict extension whitelist on the server | FFmpeg reads far more than any list; probing is the real test. |
| Hard-code the list in the frontend | Drifts from the backend; `/capabilities` already exists for this (07 G10). |
| A help dialog only | People don't open help before dropping a file; the drop zone is where they look. |

## 4. Detailed implementation

To be completed after A2 lands (it fixes the `/capabilities` shape and audio-only probing). Expected changes:

| Where | Change |
|---|---|
| `backend/app/api/capabilities.py`, `schemas.CapabilitiesOut` | `upload` section from `Settings.max_upload_bytes` and a module constant `UPLOAD_EXAMPLES` in `app/media/probe.py`. |
| `backend/app/media/probe.py`, `services/assets.py` | `UnsupportedMedia(message, {"reason": code})` for every rejection path. |
| `frontend/src/features/library/` | `uploadRules.ts` (pure: `checkFile(file, rules) -> ok \| {reason}`, `acceptAttribute(rules)`), `LibraryPanel.tsx` (drop-zone text, tooltip, `accept`), `useUploads.ts` (pre-check, reason → message). |
| `frontend/src/features/editor/model/` | `useCapabilities()` (fetched once, cached forever). |
| Tests | Backend: each probe rejection carries its reason (table). Frontend: `checkFile` table (size, known-not-media, unknown extension passes, case-insensitive), `LibraryPanel` shows the label, a rejected drop shows the toast and uploads nothing, each server reason maps to its sentence. |

## 5. Acceptance criteria

- The empty library and the Upload tooltip name the accepted formats and the size limit.
- `.mkv` and `.mts` files appear in the picker.
- A PDF or a 3 GB file is refused without uploading.
- A server rejection names its reason.

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| F8-a | Own spec, after A2 | Yes | user, 2026-12-01 |
| F8-b | Where the rules live | `GET /capabilities` `upload` section | *(rec.)* |
| F8-c | Client pre-check | Size + known-not-media list; unknown extensions go to the server | *(rec.)* |
| F8-d | Images | Rejected with a clear message until still images exist | *(rec.)* |
