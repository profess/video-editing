# 07-A4.0: Frame-exact preview proxies and preview facts

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | Record P3 dev-database restart/backfill checks still open in the legacy status. |

Status: **implemented 2026-12-04** except P3 (restart on the dev database) and the dev-database backfill timing, which need the main checkout's data ([results](../results/07-a4-0-preview-proxy-v2-2026-12-04.md)). Implementation notes: proxy audio is padded to source time 0 (A40-e, added after the first implementation pass; test `test_audio_that_starts_late_is_padded_to_source_time_zero[proxy]`); the frontend test builder `asset()` defaults `preview_facts: null` (the regenerated type makes it required). Goldfish-tested 2026-12-04 (READY after mechanical fixes: `preview_facts` lives in `api/schemas.py` and the routes load ready proxies with a new `ready_proxies()`; `has_video`/`has_audio` come from the asset row; the existing backfill test must pass versions; `make_clip` takes a rational `fps`; P2 is checked by a media test against `render_payload`; DECISIONS 023-025 = A40-a/b/c; the compositor's `schema.d.ts` is regenerated too; v1-vs-v2 measured with a one-off command). Decisions in §6 confirmed by the user (2026-12-04). A backend step before [A4](07-a4-compositor-preview.md) in [07-execution.md](../07-execution.md); it ships and is verified on its own. Found by the A4 readiness goldfish test (2026-12-04): A4's "the shown frame is exact" cannot hold with the A3 proxy, and the browser has no asset facts for the compositor. Moved to `plans/completed/` on 2026-12-05 at the user's request; **open:** P3 (dev-database restart/backfill and its timing), on hold by the user.

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/media/AGENTS.md`, `app/services/AGENTS.md`, `app/api/AGENTS.md`, `app/domain/AGENTS.md`, `backend/tests/AGENTS.md`, `backend/tests/support/AGENTS.md`; `compositor/AGENTS.md`; [07-a3-media-layers.md](07-a3-media-layers.md) §2.1 (alignment contract), A3-c; [07-a2-compositor-renderer.md](07-a2-compositor-renderer.md) §2.4 (`AssetFacts`), §2.5 (the page's `Reader`), DECISIONS 018.

## 1. Problem

The A4 preview draws every frame with the compositor (`sceneAt(doc, n, facts)` then `draw`), and when paused or scrubbing it decodes the **proxy** with WebCodecs so the shown frame is exact (07-foundations §6). Two things stop that today:

1. **The proxy isn't frame-addressable.** `proxy_args` (`app/media/transcode.py`) encodes with libx264 `main`, B-frames on (the default), and **no `fps` filter**: the proxy keeps the source's own, possibly variable, frame timing, and its first frame need not be at time 0. The A2 page reader (`renderer/page/reader.ts`) assumes what the **intermediate** guarantees (A3 §2.1): constant frame rate, frame `i` at source time `i / rate` from 0, no B-frames (decode order = presentation order). On the proxy, its keyframe search and half-a-frame matching fail, so "frame `n` of the proxy" means nothing.
2. **The browser has no facts.** `sceneAt` and `audioPlan` need `AssetFacts {rate_num, rate_den, frame_count, width, height, has_video, has_audio}` per asset (`compositor/src/types.ts`) and throw `CompositorError` without them. `AssetOut` only has a rounded float `fps`, the display size and `duration_ms`. The export gets these facts from the **intermediate**, which can be ready many minutes after the proxy (about 19 min for a 60 s 4K60 worst case, A3 results), so the preview cannot wait for it.

## 2. Technical plan

1. **Proxy v2 follows the intermediate's alignment contract, at preview size.** Same rate (`intermediate_rate`), `fps=N/D:start_time=0` before scaling, `-fps_mode cfr`, `-bf 0`. Everything else stays (shorter side ≤ 540, `veryfast`, CRF 23, `main` profile, 0.5 s GOP, AAC). Proxy frame `i` and intermediate frame `i` then show the same source instant, and the A2 reader works on proxies unchanged. **Audio is aligned the same way:** the proxy's AAC (and the audio-only `.m4a`) uses the WAV's `aresample=async=1:first_pts=0`, so audio that starts late in the source is padded with silence and proxy audio sample 0 is source time 0 (the A4 preview plays sound from the proxy, A4 D14). `PROXY_VERSION = 2`.
2. **The proxy records its facts.** `ProxyData` gains `fps_num`, `fps_den`, `frame_count` (counted with the existing `count_frames`, exactly as for the intermediate). Defaults of 0 keep v1 rows valid (additive, 07 G17).
3. **The API serves preview facts.** `AssetOut.preview_facts: PreviewFacts | None`, with exactly the fields of the compositor's `AssetFacts`. Present only when the proxy is `ready` **and** at version ≥ 2. `width`/`height` are the **intermediate's** size (the display size rounded down to even, computed from the asset row), not the proxy's, so preview layout equals export layout exactly; the 540p proxy image is scaled into the same rectangle by `draw`. Rate and frame count are the proxy's, which equal the intermediate's (item 5).
4. **Outdated layers are rebuilt at startup.** The startup backfill also queues any layer that is `ready` with `version < VERSIONS[layer]`. This supersedes A3-c ("a version bump never rebuilds"). Proxies build at about 5× real time (A3 results), so rebuilding all of them is cheap; an `INTERMEDIATE_VERSION` bump would now also rebuild intermediates, which is slow for 4K, so bump it only deliberately. While a proxy rebuilds, its status is `pending`: the current preview falls back to the original (A3 §4.5), and `preview_facts` is `null`.
5. **Proxy and intermediate agree, by test.** For the same source, both have the same rate and the same frame count, and both start at 0 with no B-frames. A media test checks this on constant-rate, 29.97 fps, variable-rate and above-120-fps sources.

Audio-only assets: the proxy stays an `.m4a` (A2 §2.2) and its facts are `{rate_num: 0, rate_den: 0, frame_count: 0, width: 0, height: 0, has_video: false, has_audio: true}`, matching the export's audio-only intermediate facts.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| A reader that handles B-frames, edit lists and variable timing | More decoder logic, in two hosts; frame numbers still wouldn't match the intermediate's, so preview and export would number frames differently. |
| Paused frames by seeking a `<video>` (no WebCodecs) | The browser picks which frame is shown; "exact" can't be guaranteed or tested. |
| Facts from the intermediate | Blocks the preview for minutes on large uploads (4K). |
| Facts estimated from `fps` and `duration_ms` | Wrong for 29.97 fps (rounded float) and for variable-rate sources. |
| Keep A3-c (no automatic rebuild) | Every existing project would keep v1 proxies and have no preview facts until each asset is re-uploaded. |

## 4. Detailed implementation

| Where | Change |
|---|---|
| `app/media/transcode.py` | `PROXY_VERSION = 2`. Module docstring updated (proxy: aligned with the intermediate). `proxy_args`: `-vf fps={num}/{den}:start_time=0,scale={w}:{h},format=yuv420p` with `num, den = intermediate_rate(...)`, plus `-fps_mode cfr` and `-bf 0`; new constant `ALIGN_AUDIO` (the WAV's `aresample=async=1:first_pts=0`) as `-af` for the proxy's audio, the audio-only `.m4a` and the WAV. New pure `intermediate_size(width, height) -> (w, h)` = each rounded down to even (the same rule as the intermediate's `scale=trunc(iw/2)*2:trunc(ih/2)*2`). `build_layer("proxy")` for video assets: after the encode, inside the `new_local_file` block (as for the intermediate), `frames = await count_frames(dst, ffprobe_bin)` (its error message no longer says "intermediate") and return `ProxyData(..., fps_num=num, fps_den=den, frame_count=frames)`; audio-only unchanged (zeros). |
| `app/domain/media.py` | `ProxyData.fps_num: int = 0`, `fps_den: int = 0`, `frame_count: int = 0`, docstrings "0 for v1 proxies and audio-only assets". |
| `app/services/media.py` | `assets_needing_media`: a layer also needs building when its row is `ready` and `row.version < VERSIONS[layer]`. Failed rows stay as they are. Docstring and `queue_missing_media` comment updated. A small pure helper `layer_outdated(status, version, layer) -> bool` (`status == "ready" and version < VERSIONS[layer]`) keeps this table-testable. New `ready_proxies(session, asset_ids) -> dict[str, tuple[ProxyData, int]]`: the ready proxy rows' data and version (assets without a ready proxy are absent). |
| `app/api/schemas.py` | `PreviewFacts(rate_num, rate_den, frame_count, width, height: int; has_video, has_audio: bool)`, docstring "The compositor's AssetFacts for the editor preview (plans/07-a4-0)". `AssetOut.preview_facts: PreviewFacts \| None` with description "Present once the preview proxy is ready (v2); null before." `AssetOut.of(row, analysis, media, proxy: tuple[ProxyData, int] \| None = None)`. Pure `preview_facts(row: AssetRow, proxy: ProxyData \| None, version: int) -> PreviewFacts \| None` lives here too (services must not import API schemas): `None` unless `proxy` is given and `version >= 2`; audio-only (`row.has_video` false) → all zeros with `has_audio: true`; video → `rate_num/rate_den/frame_count` from `proxy`, `width/height = intermediate_size(row.width, row.height)`, `has_video = row.has_video`, `has_audio = row.has_audio` (the intermediate has a WAV exactly when the asset has audio, so this equals `render_payload`'s flags). |
| `app/api/projects.py` | `list_assets` and `get_asset` load `media_service.ready_proxies(session, ids)` next to `media_statuses` and pass `proxies.get(id)` to `AssetOut.of`. The upload route passes nothing (both layers are `pending`, so `preview_facts` is null). (`services/assets.py` is unchanged: it only ingests uploads.) |
| Frontend, compositor | `npm run gen:api -w frontend` and `npm run gen:types -w @editor/compositor` (both generated files contain `AssetOut`; types only, nothing reads `preview_facts` until A4). |
| Tests: unit | `proxy_args` contains the `fps=…:start_time=0` filter, `-fps_mode cfr`, `-bf 0` (table over 30, 30000/1001, 240 → 60 fps); `intermediate_size` table (odd sizes, rotated display size); `layer_outdated` table (ready v1 → true, ready v2 → false, failed v1 → false, pending → false); `preview_facts` table (no ready proxy, ready v1, ready v2 video with odd size, ready v2 video without audio, ready v2 audio-only; "pending" is the same input as "no ready proxy"). |
| Tests: media (FFmpeg) | `tests/media/test_media_layers.py`: for a 30 fps clip, a 29.97 fps clip, a variable-rate clip (new `make_vfr_clip` in `tests/support/media.py`, irregular timestamps via `setpts`) and a 240 fps clip: build proxy and intermediate; assert equal `(fps_num, fps_den)`, equal `frame_count`, first video packet at pts 0, and `has_b_frames == 0` in the proxy (`make_clip`'s `fps` widens to `int \| str` so the 29.97 clip is `fps="30000/1001"`; the inline VFR source of the existing VFR test moves into `make_vfr_clip`). **P2:** for a video clip with audio and an audio-only file, build both layers, then `preview_facts(row, proxy, PROXY_VERSION)` equals `render_payload(...)["assets"][id]` without `video_url`/`audio_url`. |
| Tests: integration | The existing `test_assets_needing_media_skips_finished_layers` writes its ready rows with `version=VERSIONS[layer]` (a ready row without a version is now outdated). Startup backfill queues a ready v1 proxy and not a ready v2 one; `GET /projects/{id}/assets` shows `preview_facts` null for a v1 proxy and filled for v2. |
| Docs | `backend/app/media/AGENTS.md` (proxy recipe v2, alignment shared with the intermediate), `app/services/AGENTS.md` (version-mismatch rebuild), `app/api/AGENTS.md` and `backend/AGENTS.md` (`preview_facts`), `app/domain/AGENTS.md` (`ProxyData` fields), `07-foundations.md` §5 proxy line (already updated by this spec; check only), `backend/AGENTS.md` Preview section (proxy recipe), `DECISIONS.md` 023 (A40-a), 024 (A40-b), 025 (A40-c), `07-execution.md` tracker. |
| Results | `plans/results/07-a4-0-preview-proxy-v2-<date>.md`: proxy build time and size, v1 vs v2, for the real uploads (incl. the 122 s 3456×2234 screen recording), and the backfill rebuild time for the dev database. v1 is measured with the previous recipe run by a one-off command (not committed). Measurements that need the dev database are marked as to do if they could not be made. |

## 5. Acceptance criteria

- **P1.** For each test source, proxy and intermediate have the same rate and frame count, start at 0, and the proxy has no B-frames.
- **P2.** `preview_facts` equals the facts the export sends to the renderer for the same asset (`render/payload.py`), for a video asset and an audio-only asset.
- **P3.** After a restart on the dev database, every ready v1 proxy is rebuilt to v2 and gets `preview_facts`; no intermediate is rebuilt.
- **P4.** Backend `make lint typecheck test` and the frontend `check` are green; proxy size and build time recorded.

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| A40-a | Make the proxy frame-exact | Proxy v2 follows the intermediate's alignment contract (constant rate from 0, no B-frames) at preview size | user, 2026-12-04 |
| A40-b | Asset facts for the editor | `AssetOut.preview_facts` from the v2 proxy; size = the intermediate's size | user, 2026-12-04 |
| A40-c | Rebuilding outdated layers | Startup backfill rebuilds any ready layer older than its current version (supersedes A3-c) | user, 2026-12-04 |
| A40-d | Order | A separate backend step before A4, verified on its own | user, 2026-12-04 |
| A40-e | Proxy audio alignment | Pad the proxy's audio to source time 0 like the WAV (`ALIGN_AUDIO`); found during implementation | user, 2026-12-04 |
