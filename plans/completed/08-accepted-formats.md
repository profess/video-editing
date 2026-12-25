# 08: Make accepted upload formats clear

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

Status: **implemented on the isolated A4 workspace**. Automated checks passed. Native Chrome and Safari file chooser checks remain open. See [verification results](../results/08-accepted-formats-2026-12-04.md). **Precondition:** 07-a2 §2.2's frontend minimal step is merged (`frontend/src/shared/api/schema.d.ts` has `has_video`, and the library shows audio-only assets). Do not start before it. Requested by the user on 2026-12-01; built **after A2** (user, 2026-12-01). Moved to `plans/completed/` on 2026-12-05 at the user's request; **open:** manual native file-chooser checks in Chrome and Safari.

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/media/AGENTS.md`, `app/api/AGENTS.md`, `app/services/AGENTS.md`; [frontend/AGENTS.md](../../frontend/AGENTS.md), `frontend/src/features/library/AGENTS.md`, `frontend/src/features/editor/AGENTS.md`, `frontend/src/shared/AGENTS.md`, `frontend/src/test/AGENTS.md`, `frontend/e2e/AGENTS.md`; `backend/app/AGENTS.md`; [07-a2-compositor-renderer.md](07-a2-compositor-renderer.md) §2.2 (audio-only assets), §2.7 (`/capabilities` and the contract test, which this spec deliberately leaves untouched).

## 1. Problem

A2 has landed: the backend accepts any file ffprobe reads with a video **or** audio stream, up to `MAX_UPLOAD_BYTES` (default 2 GiB, `config.py`). Users can't tell:

- The library's empty state says only "Drop video files here or click to upload": no formats, no size limit.
- The file picker filters on `video/*`, which some systems don't map to `.mkv`, `.mts`, `.mxf`, and which hides audio files; drag-and-drop accepts anything.
- Nothing is checked before uploading, so a 3 GB file or a PDF uploads completely before it is rejected.
- A rejection says "is not a video the server can read", without the reason the server knows (no video or audio stream, unreadable, empty).
- The 2 GB limit is hard-coded in the frontend's message (`useUploads.ts`).

## 2. Technical plan

1. **One source of truth.** The backend publishes the upload rules as an `UploadRulesOut` object: `{max_bytes: int, extensions: list[str], label: str}`. `extensions` is a **list of common examples** used for the picker filter and the help text, not a whitelist (the server still decides by probing). `label` is the short human text. Both are constants in a new `app/media/formats.py` (§2.6); `max_bytes` comes from `Settings.max_upload_bytes`. It is served by its own endpoint, **`GET /upload-rules` → `UploadRulesOut`** (F8-e), not by `GET /capabilities`: that endpoint means "what documents can hold" and is a strict contract with the compositor (`tests/unit/test_capabilities.py` requires `compositor/src/capabilities.json` to equal it), so upload rules there would force a compositor regeneration on every label edit and make the contract test depend on `MAX_UPLOAD_BYTES`.
2. **Say it where people upload.** The library's drop zone (empty state) and a new tooltip on the Upload button show `label` and the size limit (§2.7).
3. **A wider picker filter.** `accept` = `video/*,audio/*` plus every extension in the list (§2.7).
4. **Check before uploading.** Files over `max_bytes`, and files whose extension is in a small **known-not-media** list, are rejected in the browser with the §2.7 pre-check toast (size limit, or accepted formats); nothing is uploaded. Unknown extensions, and files with no extension, are uploaded and the server decides. *(Images with the listed extensions are rejected in the browser until still images exist; roadmap. **Server-side image rejection is out of scope (F8-d):** an image that reaches the server, through an unlisted extension such as `.webp`/`.bmp`/`.tiff`/`.avif` or while the rules are still loading, is evaluated by the existing probe rules; an animated GIF may be accepted as a short video clip.)*
5. **Specific rejection reasons.** `UnsupportedMedia` carries a `reason` code in `details`: `empty`, `unreadable`, `no_media_stream`, `no_dimensions`, `no_frame_rate`, `no_duration`. The frontend maps each to a sentence (§2.7). `RejectReason = Literal["empty", "unreadable", "no_media_stream", "no_dimensions", "no_frame_rate", "no_duration"]` lives in `app/media/probe.py`. `UnsupportedMedia`'s constructor and every existing message stay unchanged (existing tests match on the messages); each raise site passes `details`:

   | Raise site (as of 2026-12-04) | Message (unchanged) | `details` |
   |---|---|---|
   | `services/assets.py:49` | "file is empty" | `{"reason": "empty"}` |
   | `media/probe.py:63` (also cover-art-only files) | "file has no video or audio stream" | `{"reason": "no_media_stream"}` |
   | `media/probe.py:68` | "video stream has no dimensions" | `{"reason": "no_dimensions"}` |
   | `media/probe.py:76` | "could not determine the frame rate" | `{"reason": "no_frame_rate"}` |
   | `media/probe.py:89` (video and audio-only) | "could not determine a positive duration" | `{"reason": "no_duration"}` |
   | `media/probe.py:108` (ffprobe exits non-zero) | unchanged | `{"reason": "unreadable", "stderr": ...}` (stderr kept, as today) |
   | `media/probe.py:114` (invalid JSON from ffprobe) | "ffprobe returned invalid output" | `{"reason": "unreadable"}` |

### 2.6 Accepted formats (researched 2026-12-04)

**What decides acceptance.** Only the backend's FFmpeg. The browser never plays an original: the preview plays the A3 proxy (H.264/AAC, or AAC `.m4a` for audio-only), and exports read the A3 intermediates; both are made by FFmpeg. Whisper reads a WAV that FFmpeg extracts. Ingest validates the metadata reported by ffprobe. The later FFmpeg jobs decode the file when preparing derived media.

**Checked in the backend image** (`video-editing-backend`, Debian FFmpeg 5.1.9): demuxers `mov,mp4,m4a,3gp`, `matroska,webm`, `avi`, `asf`, `flv`, `mpegts`, `mpeg`, `mxf`, `dv`, `ogg`, `mp3`, `wav`, `aac`, `flac`, `aiff`, `caf` are present; video decoders `h264`, `hevc`, `vp8`, `vp9`, `av1`, `prores`, `dnxhd`, `cfhd`, `mpeg2video`, `mpeg4`, `mjpeg`, `dvvideo`, `vc1`, `wmv3`, `theora`, and audio decoders `aac`, `mp3`, `flac`, `opus`, `vorbis`, `pcm_*`, `alac`, `ac3`, `eac3`, `wmav2` are present. Re-check when the image's FFmpeg changes.

| Group | Extensions (`UPLOAD_EXTENSIONS`) | Typical sources |
|---|---|---|
| Common video | `mp4`, `m4v`, `mov`, `mkv`, `webm`, `avi` | Phones (H.264/HEVC), screen recorders, web downloads, ProRes `.mov` |
| Camera / broadcast | `mts`, `m2ts`, `ts`, `mxf`, `dv` | AVCHD camcorders, XAVC/DNxHD `.mxf`, DV tape captures |
| Older / other video | `mpg`, `mpeg`, `vob`, `wmv`, `asf`, `flv`, `3gp`, `ogv` | DVD rips, Windows Media, old web video, old phones |
| Audio | `mp3`, `wav`, `m4a`, `aac`, `flac`, `ogg`, `opus`, `aif`, `aiff`, `caf`, `wma` | Music, voice-over, recorder apps, Logic/GarageBand exports |

- Stored lowercase without dots, in the table's order.
- **Not listed on purpose:** images (`.gif` and image sequences can be demuxed, but still images are not a feature yet; F8-d), and raw elementary streams (`.h264`, `.hevc`, `.ivf`, `.obu`), which carry no reliable timing.
- `UPLOAD_LABEL = "MP4, MOV, MKV, WebM, AVI, MTS, MXF, MP3, WAV, M4A and most other video or audio formats"`.
- A listed extension is a hint, not a promise: metadata validation can reject a listed file, and a later decode job can fail even after ingest accepts it.

### 2.7 User-facing text and helper contracts

**Text.** `{label}` is `UploadRulesOut.label`; `{size}` is `formatBytes(max_bytes)`; `{name}` is the file name.

| Where | Text |
|---|---|
| Drop zone (empty library), line 1 | "Drop video or audio files here or click to upload" |
| Drop zone, line 2 | "{label} · up to {size}" |
| Upload button tooltip | "Upload video or audio: {label}, up to {size}" |
| Pre-check toast, too large | "{name} is larger than the {size} limit" |
| Pre-check toast, not media | "{name} isn't a video or audio file. Accepted: {label}" |

Server rejections keep today's toast shape, `` `${file.name} ${message}` `` (`useUploads.ts`), so each `uploadErrorMessage` result is a predicate:

| Server error | Predicate |
|---|---|
| `file_too_large` | "is larger than the {size} limit", with `{size}` from `details.max_bytes` (both raise sites send it) when `typeof details.max_bytes === 'number'`; otherwise "is larger than the upload limit" |
| `unsupported_media`, `reason: empty` | "is empty" |
| `reason: unreadable` | "couldn't be read; is it damaged?" |
| `reason: no_media_stream` | "has no video or audio track" |
| `reason: no_dimensions` | "has a video track with no picture size" |
| `reason: no_frame_rate` | "has a video track with no frame rate" |
| `reason: no_duration` | "has no length" |
| `unsupported_media`, unknown or missing reason | "isn't a file the server can read" |
| any other `ApiError` | its `message` (unchanged) |
| anything else | "could not be uploaded" (unchanged) |

**Helpers** (pure, in `frontend/src/features/library/uploadRules.ts`):

- `UploadRules` comes from `shared/api/types.ts` (`export type UploadRules = Schemas['UploadRulesOut']`, following that file's convention); `uploadRules.ts` and `useUploadRules` import it from there.
- `KNOWN_NOT_MEDIA = ['pdf', 'doc', 'docx', 'txt', 'zip', 'jpg', 'jpeg', 'png', 'gif', 'heic']`.
- `extensionOf(name: string): string | null`: the text after the **last** dot, lowercased; `null` when there is no dot or the only dot is the first character (`.env`).
- `checkFile(file: File, rules: UploadRules): {ok: true} | {ok: false, reason: 'too_large' | 'not_media'}`:
  1. `file.size > rules.max_bytes` → `too_large` (a file of exactly `max_bytes` passes, matching the server's `size > max_bytes` check);
  2. `extensionOf(file.name)` in `KNOWN_NOT_MEDIA` → `not_media`;
  3. anything else, including no extension and unknown extensions → `ok`.
- `acceptAttribute(rules: UploadRules): string` = `['video/*', 'audio/*', ...rules.extensions.map((e) => '.' + e)].join(',')`, in that order.
- `formatBytes(n: number): string`: `n ≥ 1024³` → GiB shown as "GB"; `n ≥ 1024²` → MiB shown as "MB"; otherwise "KB" (n / 1024). Value = `Math.round((n / unit) * 10) / 10`, printed without a trailing `.0`: `2 * 1024**3` → "2 GB", `1.5 * 1024**3` → "1.5 GB", `1.96 * 1024**3` → "2 GB", `500 * 1024**2` → "500 MB"; below 1 KiB still in KB (`512` → "0.5 KB").

**Behavior of `useUploads`:** `useUploads(projectId)` calls `useUploadRules()` itself (its signature is unchanged). `add(files)` runs `checkFile` only when the rules are loaded (`rules.data` defined); otherwise every file is queued unchecked (§2.8). Each rejected file gets its own `toast.error(...)` with the §2.7 text and is never queued; the others upload as today. Mixed drops therefore upload the good files.

**Upload input:** the hidden file input keeps `aria-label="Upload video files"`: `frontend/e2e/editor.spec.ts` selects it by that label, and the e2e tests do not run in CI, so a rename would break them silently.

### 2.8 Loading and failure behavior

The rules come from `useUploadRules()` in `frontend/src/features/editor/model/` (`queryKeys.uploadRules = () => ['upload-rules'] as const`; `queryFn: () => unwrap(api.GET('/upload-rules'))`; `staleTime: Infinity`; `gcTime: Infinity`; exported from `editor/model/index.ts`), cached after success for the lifetime of the session QueryClient. Failed queries can retry on a later mount under the app defaults.

| State | Drop zone | Tooltip | Picker `accept` | Uploads |
|---|---|---|---|---|
| Loaded | Line 1 + line 2 (§2.7) | Full text | `acceptAttribute(rules)` | Pre-checked |
| Pending or failed | Line 1 only | "Upload video or audio" | `video/*,audio/*` | Allowed **without** a pre-check; the server still decides, and its rejections use the §2.7 predicates |

No error toast is shown for a failed rules request: upload still works, and the server enforces the same rules. The query follows the app's default retry rules.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| A strict extension whitelist on the server | FFmpeg reads far more than any list; probing is the real test. |
| Hard-code the list in the frontend | Drifts from the backend; the backend already publishes what it can do (07 G10). |
| A help dialog only | People don't open help before dropping a file; the drop zone is where they look. |
| Block uploads until the rules load | Turns a slow or failed metadata request into a broken upload button, for a check the server repeats anyway. |
| Upload rules as an `upload` section of `GET /capabilities` | `/capabilities` is the compositor contract ("what documents can hold"); the committed `capabilities.json` would carry data the compositor never reads, every label edit would need `gen:capabilities`, and the equality test would fail whenever `MAX_UPLOAD_BYTES` is overridden. Excluding `upload` from the test and the gen script instead needs a special case in two places. |
| A `kinds: ["video", "audio"]` field | Nothing would read it: the picker's MIME part is fixed. Dropped (no dead scaffolding). |

## 4. Detailed implementation

Precondition: 07-a2 §2.2's frontend minimal step is merged (see Status).

| Where | Change |
|---|---|
| `backend/app/media/formats.py` (new) | `UPLOAD_EXTENSIONS: tuple[str, ...]` and `UPLOAD_LABEL: str` exactly as §2.6. |
| `backend/app/api/schemas.py` | `UploadRulesOut(max_bytes: int, extensions: list[str], label: str)`, docstring "Upload rules shown to users (plans/08). Not part of the compositor contract." |
| `backend/app/api/upload_rules.py` (new), `app/main.py` | Pure `upload_rules(settings: Settings) -> UploadRulesOut` (`max_bytes=settings.max_upload_bytes`, `extensions=list(UPLOAD_EXTENSIONS)`, `label=UPLOAD_LABEL`); route `async def get_upload_rules(deps: AppDeps = Depends(get_deps)) -> UploadRulesOut: return upload_rules(deps.settings)` at `GET /upload-rules` (pattern from `api/projects.py`); router registered next to the capabilities router. `api` importing the constants from `app.media.formats` skips the services layer of `app/AGENTS.md`'s dependency direction; accepted because they are plain constants with no I/O. `/capabilities`, `capabilities.json` and both contract tests are **not** changed. |
| `backend/app/media/probe.py`, `services/assets.py` | `RejectReason`; `details` at every raise site exactly as the §2 item 5 table. |
| `frontend/src/shared/api/` | Regenerate both frontend and compositor OpenAPI declarations (`npm run gen:api -w frontend` with the updated backend); `UploadRules` in `types.ts`; `queryKeys.uploadRules()`. |
| `frontend/src/features/editor/model/` | `useUploadRules()` (§2.8). |
| `frontend/src/features/library/` | `uploadRules.ts` (§2.7 helpers); `LibraryPanel.tsx` (drop-zone text, Upload button wrapped in the existing `Tooltip`, `accept`, §2.8 states); `useUploads.ts` (pre-check and toasts, `uploadErrorMessage` per §2.7, `file_too_large` from `details.max_bytes`). |
| Tests | Frontend: `checkFile` table (exactly `max_bytes` passes, one byte over fails, each known-not-media extension, upper case, no extension, `.env`, two dots like `clip.final.MOV`); `acceptAttribute` output (starts `video/*,audio/*`, contains `.mkv` and `.mts`); `formatBytes` table (all five examples above); `uploadErrorMessage` table (every row of §2.7); `LibraryPanel` shows the label and size when loaded, and line 1 only while pending or failed; a drop of one PDF and one MP4 toasts the PDF and uploads only the MP4. `checkFile` tables use a small `max_bytes` (e.g. 10) instead of 2 GiB files. The test fake backend (`src/test/server.ts`) gets an `uploadRules` option, default `{max_bytes: 2 * 1024 ** 3, extensions: ['mp4', 'mov'], label: 'MP4, MOV'}`; the PDF+MP4 test adds a `POST /projects/:id/assets` handler (unhandled requests are errors) and asserts exactly one upload. The 413/415 rows of `useUploads.test.ts` are replaced by the §2.7 rows. Backend: `tests/unit/test_upload_rules.py`: `upload_rules(Settings(max_upload_bytes=...))` returns that limit and the `formats.py` constants (no DB); `tests/integration/test_api_upload_rules.py`: `GET /upload-rules` answers 200 with that shape (needs MySQL, like every harness test); `tests/unit/test_media_and_storage.py`'s `test_parse_probe_rejects` table gains the expected `details["reason"]` and a `no_dimensions` row; The real-file probe test covers nonzero exit; a mocked ffprobe response covers invalid JSON and an empty API upload covers `empty`. |
| Docs (same change) | `backend/AGENTS.md` (uploads need a video **or** audio stream; reason codes), `app/media/AGENTS.md` (`formats.py`; `parse_probe` accepts audio-only), `app/api/AGENTS.md` (`upload_rules.py`: `GET /upload-rules`, not part of the compositor contract), `features/library/AGENTS.md` (`uploadRules.ts`; uploads video or audio), `features/editor/AGENTS.md` (`useUploadRules`), `shared/AGENTS.md` (`queryKeys`; `types.ts` `UploadRules`), `frontend/src/test/AGENTS.md` (`fakeBackend` serves `/upload-rules`). |

## 5. Acceptance criteria

- The empty library and the Upload tooltip name the accepted formats and the size limit; while the rules are loading or unavailable, uploading still works.
- `acceptAttribute` includes `.mkv` and `.mts` (unit test); checked by hand in Chrome and Safari that such files are selectable.
- Once the rules have loaded, a PDF or a 3 GB file is refused without uploading.
- A server rejection names its reason.

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| F8-a | Own spec, after A2 | Yes | user, 2026-12-01 |
| F8-b | Where the rules come from | The backend publishes them; the frontend never hard-codes them | user, 2026-12-04 |
| F8-c | Client pre-check | Size + known-not-media list; unknown extensions go to the server | user, 2026-12-04 |
| F8-d | Images | Listed image extensions rejected in the browser until still images exist; server-side image rejection out of scope (§2 item 4) | user, 2026-12-04 |
| F8-e | Which endpoint serves the rules | Separate `GET /upload-rules`; `/capabilities` and its contract tests unchanged | user, 2026-12-04 |
| F8-f | Behavior while the rules load or fail | Upload allowed without a pre-check; generic text (§2.8) | user, 2026-12-04 (accepted recommendation) |
| F8-g | Size unit | Binary (GiB) shown as "GB" | user, 2026-12-04 (accepted recommendation) |
| F8-h | Text and helper contracts | As §2.7 | user, 2026-12-04 (accepted recommendation) |
| F8-i | Extension list and label | As §2.6, from the backend image's FFmpeg; no `kinds` field | user, 2026-12-04 (accepted research) |
| F8-j | Rejection reasons | `RejectReason` literal; mapping, kept messages and kept `stderr` as §2 item 5 | user, 2026-12-04 (accepted recommendation) |
| F8-k | How rules reach uploads | `useUploads` calls `useUploadRules()`; no pre-check until loaded; input `aria-label` unchanged | user, 2026-12-04 (accepted recommendation) |
