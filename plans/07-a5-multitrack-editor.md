# 07-A5 Multi-track editor and compositor export

Status: **spec, decisions confirmed by the user (2026-12-05), goldfish rounds 1-4 done (2026-12-05), gaps fixed; round 4 found no blocking items.** Step A5 of [07-execution.md](07-execution.md), the last step of phase A. Architecture: [07-foundations.md](07-foundations.md) (G7, G9, G17, G24, G25). Builds on A2 (renderer), A4.0 (proxy facts), A4 (compositor preview), 08 (accepted formats) and 09 (agent plan mode). The design discussion that produced it is recorded in §6; nothing outside this file and the AGENTS.md hierarchy is needed to implement it.

Read first: root [AGENTS.md](../AGENTS.md); [backend/AGENTS.md](../backend/AGENTS.md); `backend/app/{domain,operations,agent,jobs,render,api,services}/AGENTS.md`; [frontend/AGENTS.md](../frontend/AGENTS.md); `frontend/src/features/{timeline,editor,preview,library,inspector,agent,export}/AGENTS.md`, `frontend/src/shared/AGENTS.md`, `frontend/e2e/AGENTS.md`; [compositor/AGENTS.md](../compositor/AGENTS.md), `compositor/src/media/AGENTS.md`; [renderer/AGENTS.md](../renderer/AGENTS.md); `backend/scripts/AGENTS.md`.

## 0. Implementation base

A4, 08 and 09 exist only in the isolated workspace `.a4-implementation/` (a git repository with no commits) and the loose `.a4-implementation.patch`. Before any A5 code:

1. In the main checkout, create a worktree on a new branch from `user/mseelige/a4-0` (commit `9e04687`, A2 + A4.0), e.g. `git worktree add ../a4-impl -b user/mseelige/a4-impl user/mseelige/a4-0`. Copy the workspace's tracked content over it (everything except `.git/`, `node_modules/`, build output, `.env`, and local data directories), check that `git status` shows only A4, 08 and 09 changes, and commit. One commit is acceptable; split into A4 / 08 / 09 commits only where the files separate cleanly. **Do not push** (user, 2026-12-05: commit locally only). Record the commit id in this section.
2. Run the baseline checks on that commit (backend `make lint typecheck` + `pytest -q` in Docker with MySQL; `npm run check` for frontend, compositor and renderer; Playwright e2e without `E2E_AGENT`). Record pass counts in the A5 results file as the comparison point.

A5 is implemented on a new branch from that commit. This replaces the earlier instruction to apply the patch to `9e04687`.

## 1. Problem

The document can already hold several video, audio and overlay tracks, and the A4 preview and the compositor export draw all of them. But:

- the timeline shows only the main video track and the default overlay track (`shared/api/types.ts` `videoClips` / `textItems`), so users cannot see, create or edit the other tracks;
- tracks have no way to be hidden or muted;
- the agent's track operations are hidden (`agent=False`), its project view shows only the main and default overlay tracks, and its footage reads look only at the main track;
- ordinary exports still use the legacy FFmpeg compiler (`EXPORT_RENDERER=ffmpeg` by default), which handles only the main track and text, and the renderer loads each media file whole into the page.

**Goal:** every track is visible and editable on the timeline, with independent picture and sound controls; the agent can place B-roll and music on their own tracks; every export goes through the compositor with ranged media reads, and the legacy compiler is removed.

## 2. Technical plan

### 2.1 Track output controls (P-A5-a)

- Video tracks gain `hidden: bool = False` (picture not drawn) and `muted: bool = False` (source audio not mixed). Audio tracks gain `muted: bool = False`. Overlay tracks gain `hidden: bool = False`. These are additive fields whose defaults keep today's behavior (G17): no migration, no `schema_version` bump.
- Hide and mute change output only. They never move, trim, or remove clips, and the timeline duration is unchanged. Hidden and muted tracks still take part in ripple and sync-lock exactly as before; lock and sync-lock remain separate controls.
- The compositor applies them for both preview and export: `sceneAt` skips hidden video and overlay tracks; `audioPlan` skips muted video and audio tracks.
- **Solo** is editor view state, never in the document (G24), and affects the preview only. When any track is soloed, the preview draws and plays only soloed tracks, and still honors their `hidden`/`muted` (a soloed muted track stays silent). Clearing all solos restores the normal preview. Solo resets when the editor is reopened.
- Per-track volume is **not** in A5; it belongs with audio effects (G22).

### 2.2 Track management (P-A5-b)

- Users can add, rename, reorder, and delete tracks, and toggle hide, mute, lock and sync-lock, all through the existing `add_track`, `update_track`, `move_track`, `delete_track` operations (`update_track` gains `hidden` and `muted`).
- Deleting a track that has items asks for confirmation, then sends `delete_track` with `force: true` (one undo group). Deleting an empty track needs no confirmation. The last video track cannot be deleted (the existing rule; its delete control is disabled).

### 2.3 Timeline rows (P-A5-c)

- Rows are shown **top layer first**: overlay and video tracks in reverse document order (the last track in the list is drawn on top, so it is the top row), then a divider, then audio tracks in document order. Track list order stays the compositing order, bottom to top (domain rule); the timeline only reverses it for display.
- Each row has a header: name (inline rename), kind icon, a "Main" badge on the main track (the first video track in the list), and the controls that apply to its kind (hide, mute, solo, lock, sync-lock), plus a menu with move up / move down / delete.
- Moving a track up or down in the UI swaps it with its visual neighbour: `move_track` to the document index of the neighbouring track of the same group (non-audio tracks among non-audio, audio among audio), skipping tracks of the other group. Reordering never crosses the audio divider.
- Every row kind has a solo control.

### 2.4 Drag and placement (P-A5-d)

- A clip can be dragged to another row of the same kind (video↔video, audio↔audio); a text item to another overlay row (`update_text` gains an optional destination `track_id`, overlay tracks only). Other rows reject the drop (no mutation, `not-allowed` cursor).
- The drop uses `move_clip` with `make_room=true` and the destination `track_id`. The **source track is excluded from the move's ripple** (it keeps a gap where the clip was, even when sync-locked); the destination's make-room push ripples the other unlocked sync-locked tracks exactly as a same-track move does today. Backend `placement.py` and frontend `makeRoom` change together, with new canonical cases R17+ for cross-track moves. The drag preview shows only the **destination row** (make-room result) and the **source row** (gap); it does not simulate the ripple on other rows (the frontend has no port of `ripple()`, and A5 does not add one). Other rows update when the server answers; if the server rejects the move (e.g. `ripple_blocked`), the existing edit-error toast appears and the preview snaps back. Locked destination rows reject the drop.
- Snapping during any drag uses clip and text edges on **all** rows plus the playhead (today's 8 px threshold and frame snapping).
- **Library drops** land on the row under the pointer: assets with video on video rows; audio-only assets on audio rows; a video asset with sound dropped on an audio row adds only its sound (`add_clip` already allows this); anything else is rejected (`not-allowed` cursor, and a toast naming the reason on drop).
- **Library "Add to timeline" button** (no drop position): an asset with video goes on the main track at the playhead, as today; an audio-only asset goes on the **first audio track** at the playhead, or, if there is none, on a new audio track (`add_clip {new_track: {kind: "audio"}}`). The special `asset_has_no_video` toast for audio-only files is removed (update `features/editor/AGENTS.md` and `features/library/AGENTS.md`).
- **New-track drop zones.** Two thin zones show "Drop to add a track": one above the top row (a new **video** track) and one below the last audio row (a new **audio** track). The zone decides the kind. The top zone accepts library assets with video and dragged **video clips**; the bottom zone accepts library assets with sound (a video asset there contributes only its sound, like any audio-track placement) and dragged **audio clips**. A dragged video clip is never converted into an audio clip, so it is rejected by the bottom zone; anything else incompatible is rejected too. The new track goes where `add_track` puts that kind by default: a video track directly above the topmost video track (so overlay/title tracks stay on top), an audio track at the end of the list.
- **One operation, no forward reference.** Groups cannot refer to items created earlier in the same group (open decision B3, unchanged). So `add_clip` and `move_clip` gain an optional `new_track: {kind: "video" | "audio", name?: str}` (mutually exclusive with `track_id`, `params_invalid` if both; without `name` the track gets `add_track`'s default name for its kind; `add_clip` checks the asset against the new track's kind with the usual `asset_has_no_video` / `asset_has_no_audio`; `move_clip` requires `new_track.kind` to equal the clip's kind, else `track_kind_mismatch`). The operation creates the track at its default index with `ctx.new_id`, then places the clip on it, as one operation and one undo step. Its `created_ids` are in that order (track id, then clip id); the frontend selects the **last** created id of the operation (the clip), and `actions.ts` changes from `created_ids[0]` accordingly (split and every other operation create at most one id, so they are unaffected). The agent can use the same parameter.
- **Add-track menu.** A "+ Track" button above the row headers opens Video / Audio / Overlay; each sends `add_track` with that kind at its default index (overlay: end of the list, i.e. top). This is the only way to create an overlay track.

### 2.5 Agent (P-A5-e)

- `add_track`, `update_track`, `move_track` and `delete_track` become agent tools (`agent=True`). For the agent, `delete_track` with `force: true` is rejected with rule `agent_force_delete_not_allowed`; the agent can delete only empty tracks. (The HTTP API keeps `force`.)
- The agent's project view shows every track with its id, kind, name and flags (`format_timeline`), replacing the main-track-only view.
- Footage read tools (`get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers`) take an optional `track_id` (a video or audio track) and default to the main track, as today (for an audio track, `map_to_timeline` leaves out shot data, because nothing on that track is seen); `view_frames` takes an optional video `track_id` (audio or overlay → `track_kind_mismatch`). The footage log in the prompt stays **main track only** and says so in its heading; other tracks are read with the tools. A track's footage is mapped through that track's clips. Seeing the **composited** frame stays a phase-B tool (G25).
- Prompt conventions, stated as assumptions in the reply: B-roll goes on the first video track above the main track, created if none exists, and that track is **muted** (`update_track muted: true`, using the track id from the tool result) unless the user asks to hear the B-roll; a music bed goes on a new audio track with `sync_lock: false`, using the music asset's full length. The agent never asks clarifying questions (it is stateless, B5); Plan mode (plan 09) is how users review such choices, so its review must show track changes (§4.3).

### 2.6 Export cutover (P-A5-f)

- The compositor renderer becomes the **only** export path. `EXPORT_RENDERER`, `Settings.export_renderer`, `backend/app/render/compiler.py` and the FFmpeg-compiler branch of `run_export_job` are removed after the parity check (§4.4) passes on the ordinary route.
- Already true today and kept: an unreachable renderer at job start fails with `renderer_unavailable`, and polling tolerates 5 failed polls (`jobs/handlers.py`). New in A5: the `too_long` rename and the request-time checks.
- The renderer page switches **video** reads from `demuxWhole` to the shared ranged reader (`compositor/src/media/demux.ts` faststart byte-range reads) against the backend's intermediate endpoints and the renderer's media relay. Audio stays a whole-file WAV fetch (`renderer/page/main.ts`); peak memory is the container total, as today.
- **Readiness is checked at request time:** `POST /projects/{id}/exports` answers **409 `media_failed`** (details: only the failed asset ids) when any used intermediate failed, otherwise **409 `media_not_ready`** (details: the pending asset ids) when any is still pending. "Used" means every asset referenced by any clip, including clips on hidden or muted tracks (the renderer receives them). No job is created. The export dialog lists the assets. The in-job checks stay as a safety net.
- Failures inside the job: if the renderer cannot be reached when the job starts, the job fails at once with `renderer_unavailable` (no retry). While polling, the existing tolerance of 5 consecutive failed polls stays; after it, the job fails with `renderer_unavailable`. The busy-wait for a *busy* renderer (`render_busy_wait_s`) is unchanged. Media read errors in the page keep today's envelope: the job fails with `render_failed` and `details.code` from the page's `MediaReadError` (`media_unavailable` for HTTP/range errors, `decode_failed` for demux/decode errors). No new code is added for them.
- Limits carried forward unchanged: the settings pixel-rate cap, `RENDER_MIN_FREE_BYTES`, and `render_max_duration_ms` (code `too_long_for_compositor` is renamed `too_long`, and it is also checked at request time). Request-time check order: project version (409 `version_conflict`), empty project (stays **422 `project_empty`**, as today), `too_long` (409), then media readiness (409 `media_failed` before 409 `media_not_ready`). None of them creates a job. Peak memory is measured on the A2 test set with the ranged reader and recorded; raising the duration limit is a later decision based on those numbers.
- The A4 limitations that remain (browser fallback beyond Chromium, exhaustive buffering/EOF coverage, same-facts proxy rebuild) are preview-only and **do not block** the cutover.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| One output toggle per track (picture and sound together) | Hiding interview footage while keeping its dialogue would need the sound duplicated onto an audio track. Independent controls cost one extra button per video row. |
| Whole-track disable plus separate mute | Two overlapping concepts for the same result; independent hide/mute covers both. |
| Solo as an audition (overrides mute/hide) | The preview could play material the export omits, which breaks "preview = export" (G7). |
| Add tracks only through a button, no drop zone | Slower for the main use case (B-roll, music beds); the drop zone is one operation (`new_track`) and one undo step. |
| Cross-track move closes the gap on the source | Surprising ripple on a track the user did not drop onto; NLEs lift by default. |
| Agent may force-delete occupied tracks | Too destructive for an untrusted planner; deleting clips stays an explicit user action. |
| Export waits for pending intermediates | Adds a waiting state and timeout to the job runner; rejecting up front with the asset list is clearer. |
| Keep the legacy compiler as a fallback | Two render contracts and two behaviors for layered projects; kept only until parity passes. |
| Composited frame inspection for the agent now | Needs renderer round trips from the agent loop; G25 puts it in phase B. |

## 4. Detailed implementation

Slices are built and verified in order; each can be its own implementation session.

### 4.1 A5.1 Track fields and composition

| Where | Change |
|---|---|
| `backend/app/domain/document.py` | `VideoTrack.hidden`, `VideoTrack.muted`, `AudioTrack.muted`, `OverlayTrack.hidden`, all `bool = False` with descriptions. |
| `backend/app/operations/tracks.py` | `UpdateTrackParams.hidden: bool \| None`, `muted: bool \| None`; reject a flag the track kind does not have with rule `track_kind_mismatch`. Works on locked tracks (like the other `update_track` fields). |
| Generated types | New flags are generated as required response fields, so add them to existing compositor case rows (`cases/*.json`), MSW fixtures and test-DSL documents. Regenerate `frontend/src/shared/api/schema.d.ts` and `compositor/src/schema.d.ts`; if `/capabilities` changes, `compositor/src/capabilities.json`. |
| `compositor/src/scene.ts`, `audio.ts` | Skip hidden video/overlay tracks in `sceneAt`; skip muted video/audio tracks in `audioPlan`. New rows in `cases/scene_at.json` and `cases/audio_plan.json`. |
| `frontend/src/features/editor/model/store.ts` | `soloTrackIds: string[]` (UI state); reset on editor mount; readers filter it to tracks that exist in the displayed document, so a deleted track or a switch to Proposed view never leaves the preview empty by accident. |
| `frontend/src/features/preview/` | Filter the document passed to the compositor by solo (drop non-soloed tracks' items from scene and audio inputs) without changing transport duration. |
| `backend/app/render/payload.py` | Nothing beyond the regenerated types: the renderer gets the full document and the compositor applies hide/mute. |
| Tests | Operation table for `update_track` flags (per kind, locked track, wrong kind); compositor case rows; preview solo test (soloed muted track silent; clearing solo restores). Old documents load with all flags false. |

### 4.2 A5.2 Timeline UI and cross-track editing

| Where | Change |
|---|---|
| `frontend/src/shared/api/types.ts` | `timelineRows(doc)`: rows in display order (§2.3) with kind and track. **Remove** `isTrackShownOnTimeline` (plan 09): every track is now on the timeline. Rewrite `videoClips` / `textItems` directly as the main track (first video) and the default overlay track (**last** overlay), and remove plan 09's "not shown on timeline" tag and hidden-track count from `diffDocuments` and the review card (update plan 09's §7 and the agent/editor AGENTS.md). |
| `features/timeline/Timeline.tsx` | Render one row per `timelineRows` entry with a header (name, kind, Main badge, controls per §2.1/§2.2), the audio divider, the "+ Track" menu, and the two new-track drop zones. On a locked row only **delete** is disabled and drops onto the row are rejected; rename, all toggles (including unlock), solo and move up/down stay enabled (none of them changes items). |
| `features/timeline/geometry.ts` | `clipDrag` / `textDrag` take a destination row; `makeRoom` runs on the destination row; `snapTargets` collects edges across all rows. New `rowAt(y)` for pointer → row. Keep `makeRoom` mirrored with `operations/placement.py` (R1-R16). |
| `features/timeline/useDragGesture.ts` | Track the row under the pointer; reject incompatible or locked rows; commit `move_clip {make_room: true, track_id}` (text: `update_text {track_id, timeline_start_ms}`); drop-zone drops commit `move_clip {make_room: true, new_track}`. |
| `features/timeline/actions.ts`, library drop | Library drops pass the destination `track_id`; drop zones commit `add_clip {make_room: true, new_track}`. |
| `backend/app/operations/add_clip.py`, `move_clip.py`, `update_text.py`, `placement.py` | `new_track` param (§2.4); `update_text.track_id` (overlay → overlay); cross-track moves exclude the source track from the ripple; new canonical cases in both `placement` tests and `geometry` tests: R17 drop into empty space on the destination, R18 drop inside a destination clip (insert at nearest edge), R19 sync-locked source keeps its gap, R20 push on the destination blocked by a clip on another sync-locked track (`ripple_blocked`, no edit). |
| Track header actions | Rename (`update_track name`), toggles (`update_track`), move up/down (`move_track`), delete (`delete_track`, confirm dialog when non-empty, `force: true`). All through `useEditProject().commit()`; view-only in plan 09's Proposed view like every other edit. |
| Tests | Geometry tables (row hit-testing, cross-row snapping, destination make-room); `timelineRows` order table; component tests for each header control, cross-track drag (same kind accepted, other kind and locked rejected with the toast, source gap kept), drop zones (one operation, one undo step; kind decided by the zone; incompatible drops rejected), "+ Track" menu for each kind, delete confirmation, moving text between overlay rows; Playwright: build a video bed + upper video + audio + text, verify every row; mute the audio track and hide the upper video; check preview and export agree before and after (acceptance 1 and 2, method in §4.5). Solo stays enabled in Proposed view (it is a view control). |

### 4.3 A5.3 Agent track editing

| Where | Change |
|---|---|
| `backend/app/operations/tracks.py` | `agent=True` on all four track operations. `delete_track` rejects `force: true` when called by the agent with `agent_force_delete_not_allowed` (new `EditContext.actor: Literal["user", "agent"] = "user"`; `run_agent` works on `dataclasses.replace(ctx, actor="agent")` and never mutates the caller's context, so every caller, fake-LLM tests included, gets it). For agent callers, `track_not_empty` says "delete or move its items first" instead of suggesting `force`. |
| `backend/app/operations/read_tools.py` | `project_view` uses `format_timeline`; lists every track's id, kind, name, `locked`, `sync_lock`, `hidden`, `muted`, with the main track marked `main: true`; its `clips` and `texts` lists cover **every** track and each entry carries its `track_id`. |
| `backend/app/domain/footage.py`, `agent/perception.py`, `agent/footage_log.py` | `map_to_timeline(doc, indexes, track_id=None)` (`domain/footage.py`) and `clip_at(..., track_id=None)` (`agent/perception.py`, return type widened to `VideoClip | AudioClip | None`) use the given track, defaulting to `doc.main_track`; the four footage tools take a video/audio `track_id`, `view_frames` a video one (others → `track_kind_mismatch`); `format_footage_log` stays main-track only, with "(main track)" in its heading. |
| `backend/app/agent/prompts/system_v2.md` | Rewrite the lines that say the project has one video track and that audio tracks are unsupported; add the track conventions (§2.5): B-roll via `add_clip {new_track: {kind: "video"}}` or an existing upper track, then `update_track {muted: true}` on that track unless the user wants its sound; a music bed via `add_track {kind: "audio", sync_lock: false}` then `add_clip` (since `new_track` has no `sync_lock`); "state your track choice as an assumption". Re-run both evals after the prompt change. |
| Plan 09 | **No** `PROPOSAL_FORMAT` bump: every A5 document and operation change is additive, so stored proposals still replay. `diffDocuments` also reports **tracks**: added, removed, renamed, moved, and flag changes. A track counts as **moved** only when its order relative to the other tracks present in both documents changes (an index shift caused by another track being added or removed is not a move) (`locked`, `sync_lock`, `hidden`, `muted`), and every row label uses the track's **name** plus kind (e.g. "Music (audio)") instead of a kind index. Rename its existing "not shown on timeline" field (also called `hidden`) away when removing it (§4.2), so it never clashes with `Track.hidden`. `describeOperation` gains text for `add_track`, `update_track`, `move_track`, `delete_track`, and for `add_clip` / `move_clip` with `new_track` ("…on a new video track"). Proposals replayed by `apply_proposal` run with `actor="user"`; that is safe because a force-delete was already rejected during the agent run. |
| Evals | `eval_agent.py`: "put B-roll over 0:05-0:10" passes when a clip on a video track above the main one starts within one frame of 5000 ms and ends within one frame of 10000 ms, that track is `muted: true`, and the main track is unchanged; "add music underneath" passes when a new audio track with `sync_lock: false` holds the music asset starting at 0. Both cases live in **`eval_agent.py`** (in-memory projects built with the test DSL): the project gets DSL assets for a B-roll video and a 60 s music file (audio only). No new real media and no change to `make_eval_fixtures.py`. Fake-LLM unit tests cover grouping, validation, and the force-delete rejection. |

### 4.4 A5.4 Export cutover

| Where | Change |
|---|---|
| `renderer/page/main.ts` | Replace `demuxWhole` with the ranged demux (`demuxRanged`) from `@editor/compositor/media` for video; audio stays a whole WAV fetch. Read errors keep their `MediaReadError` codes (`media_unavailable`, `decode_failed`). |
| `backend/app/api/jobs.py` `start_export`, a service function | Before creating the job, check every used asset's intermediate: pending (status `pending` or `running`, or no row yet) → 409 `media_not_ready`, failed → 409 `media_failed`, details `{assets: [...]}`. |
| `backend/app/jobs/handlers.py` | `run_export_job` always uses the compositor path; a connection failure at start, or 5 consecutive failed polls → `renderer_unavailable`; rename `too_long_for_compositor` → `too_long`. |
| Removal (after parity passes) | `render/compiler.py` and its tests, `Settings.export_renderer`, `EXPORT_RENDERER` in `.env.example` and Compose, the frontend's handling of the old path if any. |
| Existing export tests | `backend/tests/conftest.py`: remove the pin to the FFmpeg export path. `backend/tests/media/test_export_end_to_end.py`: rewrite to export through the real renderer and mark it `renderer` (run with `-m renderer`, like the render-service tests). Export integration tests that use the fake renderer: their fixtures seed **ready** intermediate rows, except tests that assert the new 409s. |
| `frontend/e2e/editor.spec.ts` | Flow 1 waits until the uploaded asset's intermediate is ready (poll the asset's media status through the API, or the library's ready badge) before exporting, so the new 409 `media_not_ready` cannot make it flaky. The e2e media generator gains the 440 Hz / 880 Hz tone clips and the coloured video clips used by acceptance 1 (generated with FFmpeg `lavfi` `sine` and `color` sources). |
| `frontend/src/features/export/` | Show the asset list for 409 `media_not_ready` / `media_failed`; messages for `too_long` (409), job error `renderer_unavailable`, and job error `render_failed` with `details.code` `media_unavailable` / `decode_failed`. |
| Tests | Renderer: ranged reads (faststart byte ranges, partial responses, a failed range → `media_unavailable`). Backend: export 409s in check order with no job created; `renderer_unavailable` on a refused connection and after 5 failed polls. **Parity, then goldens:** while the compiler still exists, run `backend/tests/render_service/test_parity.py` as it is (it sets `settings.export_renderer` per export, comparing compositor vs FFmpeg compiler on cases 1, 2 and 5: single-track main track, text, and text with a background box) and record the **FFmpeg compiler's** measured values for those cases (frame colours at times, durations, audio levels), after checking the compositor matches them within the test's tolerances. Its compositor-only cases 3 (upper video track) and 4 (audio track) become expected-by-construction rows. Then replace it with `test_export_golden.py`, which asserts those FFmpeg-side values plus **expected-by-construction** values for a layered project built from synthetic fixtures (solid-colour video bed, a differently coloured upper video over part of its range, a sine-tone audio track, a text overlay): the expected colour at sampled points and times, the expected tone peaks, and the duration, with the parity test's tolerances. Values are never copied from the compositor's own output. Then delete the compiler. |
| Results | `plans/results/07-a5-<date>.md`: baseline rerun, parity, peak memory per A2 test file with the ranged reader vs the whole-file numbers, export times. |

### 4.5 Acceptance criteria

1. With a video bed, an upper video clip, an audio track and a text overlay, the timeline shows every row in §2.3 order, and the paused preview frame and the downloaded MP4 agree on visible layers and audible tracks. Picture: the paused preview canvas and the MP4 frame at the same time show the same layer colours (existing A4 parity checks). Sound: each source has its own sine tone (e.g. 440 Hz on the bed's sound, 880 Hz on the audio track). In the MP4 (backend render test) a source is audible when its tone's spectral peak is present, and the peak disappears when its track is muted. In the editor, the Playwright test fetches the saved document from the API and computes `audioPlan(doc, facts)` with `@editor/compositor` in the test, asserting an entry per audible clip and none for a muted track (the preview plays exactly `audioPlan`).
2. A cross-track drop onto an occupied interval follows make-room on the destination and leaves a gap on the source; undo restores both tracks, redo the result. A locked or incompatible destination produces no edit.
3. Hide removes a track's picture and mute its sound in preview and export alike; solo affects only the preview and honors hide/mute; ripple and sync-lock are unchanged by hide/mute.
4. The agent places B-roll over 0:05-0:10 on an upper video track and adds a music bed on a new audio track with sync-lock off, each as one undo group; it cannot force-delete an occupied track.
5. Every export goes through the compositor with ranged reads, keeps the job/download contracts, and rejects pending or failed media with 409 before a job exists. Existing single-track projects export as before. Parity, errors and peak memory are recorded in `plans/results/`.
6. No reference to `EXPORT_RENDERER` or the legacy compiler remains in code, config, or AGENTS.md.

### 4.6 Feed the elephant

Update the AGENTS.md of every changed directory (notably domain, operations, agent, render, jobs, renderer, compositor, timeline, preview, export), the root AGENTS.md stack and rule-4 text (one export path), `DECISIONS.md` entries for P-A5-a to P-A5-g, the timeline AGENTS.md make-room case range (R1-R16, plus R17+), the A5 row in `07-execution.md`, and `07-foundations.md` where phase A is marked done.

## 5. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| P-A5-a | Track output controls | Independent: video hide + mute, audio mute, overlay hide; solo preview-only and honors hide/mute; no per-track volume | user, 2026-12-05 |
| P-A5-b | Track management | Add, rename, reorder, delete; confirm deleting a non-empty track; last video track protected | user, 2026-12-05 |
| P-A5-c | Row order | Top layer first, audio below a divider | *(rec., accepted without objection 2026-12-05)* |
| P-A5-d | Drag and placement | Same-kind cross-track moves with destination make-room, gap on source, cross-row snapping, row-under-pointer library drops, new-track drop zones | user (drop zone), rest *(rec.)*, 2026-12-05 |
| P-A5-e | Agent | All four track operations, delete only empty tracks; full-track project view; footage reads default to main track with optional `track_id`; B-roll and music conventions as stated assumptions; composited frames stay phase B | user (operations), rest *(rec.)*, 2026-12-05 |
| P-A5-f | Export cutover | Compositor only, legacy compiler removed after parity; ranged reads; 409 `media_not_ready` / `media_failed` at request time; `renderer_unavailable` fails fast; limits carried forward; A4 preview limitations don't block | user (409), rest *(rec.)*, 2026-12-05 |
| P-A5-g | Drop-zone mechanism | `new_track` param on `add_clip` / `move_clip` (one operation) instead of group forward references; B3 unchanged; zone decides kind | goldfish round 1 fix *(rec.)*, 2026-12-05 |

## 6. Design discussion record (2026-12-05)

The previous draft (main checkout, `plans/07-a5-multitrack-editor.md`) listed open questions on track controls, drag and placement, agent perception, export cutover, and cutover prerequisites. The user chose the recommended option for track controls, the new-track drop zone, agent track operations, and pending-media export behavior, and accepted the remaining recommendations above without objection. Each is recorded in §5.
