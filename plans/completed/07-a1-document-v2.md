# 07-A1: Document v2, migration, track operations

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-run |
| reviewed_revision | not-recorded |
| review_evidence | Explicitly skipped in the implementation/status notes below. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

Status: **implemented 2026-11-16** ([results](../results/07-a1-document-v2-2026-11-16.md)); no goldfish test was run (the user asked to implement directly). Step A1 of [07-execution.md](../07-execution.md); architecture in [07-foundations.md](../07-foundations.md) (§3, §3.1, §4, decisions G4, G15, G17, G18). Rows marked *(rec.)* in §6 are recommendations the user has not confirmed.

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/domain/AGENTS.md`; `backend/app/operations/AGENTS.md`; `backend/alembic/` and `backend/tests/` AGENTS.md; [frontend/AGENTS.md](../../frontend/AGENTS.md); plan 04 §4.1 (make-room cases R1-R16).

## 1. Problem

The document holds exactly one video track and one text track, and every operation, the renderer, the agent view and the frontend assume that shape (`doc.video_track`, `doc.text_track`). Phase A needs several video tracks, overlay tracks, per-track locking and sync-lock ripple. A1 changes the **document and the operations only**. The renderer, preview, UI and agent behave exactly as today for every project that exists now.

## 2. Technical plan

1. **Document v2** (`schema_version: 2`): tracks become a list of **video** and **overlay** tracks with `name`, `locked`, `sync_lock`. The text track becomes an overlay track, and text items gain `kind: "text"` (G18). The first video track is the **main track**.
2. **Only what A1 can honor.** Under the additive-growth rule (G17), fields from 07 §3 that something must render (`hidden`, `muted`, audio tracks, clip properties, effects, transitions) are **not** added in A1. Each is added by the step that renders it, with no migration. A1 adds only fields with editing semantics.
3. **A pure migration** `upgrade_v1_to_v2` on raw JSON, applied once to stored data by an Alembic data migration. The runtime never sees v1.
4. **Track operations** (`add_track`, `delete_track`, `update_track`, `move_track`), and **track-aware existing operations**. Clip ids are unique document-wide, so operations on an existing clip find its track by id. Only placement operations gain an optional `track_id`.
5. **Sync-lock ripple** replaces the "simple sync-lock" (closes open decision B4). A ripple moves the edited track and every other unlocked track with `sync_lock` on. A ripple that would make clips overlap on another track is **rejected** (`ripple_blocked`), never resolved silently. `remove_ranges` without `track_id` cuts the ranges from every sync-locked video track, so cutting time from the whole timeline is never blocked.
6. **The agent doesn't see track operations yet.** They are registered with `agent=False` until A5 adds the agent tools, prompt and evals. The agent's view of a project is unchanged.
7. **The FFmpeg compiler** keeps rendering the main track and draws text from every overlay track. It rejects a document with clips on any other video track, because only the A2 renderer can composite.
8. **The frontend** regenerates its types and changes its accessors only. The UI is the same (main track + default overlay track).

## 3. Alternatives

| Considered | Why it lost |
|---|---|
| Add every 07 §3 field (speed, transform, volume, hidden, muted, audio tracks…) now, with defaults | Nothing would render them until later steps, which breaks the order rule (07 §9) and the no-dead-scaffolding rule. Adding them later is additive (G17). |
| Keep `kind: "text"` for the text track | G18: graphics, stickers and captions need a general overlay track. A1 migrates this track anyway. |
| Upgrade v1 documents when they are loaded, instead of migrating stored data | v1 handling would stay in the hot path forever, and history snapshots would mix versions. One data migration is simpler and table-tested. |
| Resolve ripple conflicts on other tracks automatically (trim or delete the clips that would overlap) | Silently destroys B-roll. Rejecting with a clear error lets the agent or user choose: `remove_ranges` across tracks, or turn sync-lock off. Premiere also blocks such ripples. |
| `track_id` on every clip operation | Clip ids are unique across the document, so it's redundant input and one more thing the agent can get wrong. |
| Expose track operations to the agent in A1 | Multi-track documents can't be exported until the renderer ships (A2 behind a setting, default in A5). The agent would build projects the user can't export. |
| Store an explicit `main_track_id` | One more invariant to keep consistent. "Main = bottom video track" is the stacking order users already see. |

## 4. Detailed implementation

### 4.1 Document models (`backend/app/domain/document.py`, `types.py`)

```python
class TrackBase(DocumentModel):
    id: TrackId
    name: str = Field(min_length=1, max_length=64)
    locked: bool = False      # no operation may change this track's items
    sync_lock: bool = True    # moves with ripple edits made on other tracks

class VideoClip(DocumentModel):        # unchanged from v1
    id: ClipId; asset_id: AssetId; timeline_start_ms: Ms; source_in_ms: Ms; source_out_ms: Ms

class VideoTrack(TrackBase):
    kind: Literal["video"] = "video"
    clips: list[VideoClip] = []

class TextItem(DocumentModel):         # v1 fields plus the discriminator
    kind: Literal["text"] = "text"
    id: TextId; text: str; timeline_start_ms: Ms; duration_ms: Ms; style: TextStyle

class OverlayTrack(TrackBase):
    kind: Literal["overlay"] = "overlay"
    items: list[TextItem] = []         # becomes a union discriminated by `kind` when a 2nd item kind lands

Track = Annotated[VideoTrack | OverlayTrack, Field(discriminator="kind")]

class ProjectDocument(DocumentModel):
    schema_version: Literal[2] = 2
    settings: ProjectSettings
    tracks: list[Track]                # visual stacking order, bottom to top
```

- `TextTrack` is deleted. `doc.video_track` and `doc.text_track` are **removed**, so mypy finds every caller.
- New accessors on `ProjectDocument`:

| Accessor | Returns |
|---|---|
| `main_track` | The first `VideoTrack` in list order. Always exists (invariant). |
| `video_tracks` / `overlay_tracks` | The tracks of that kind, in list order. |
| `default_overlay_track` | The **last** overlay track (topmost), or `None` if there are none. |
| `track(track_id)` | The track, or `None`. |
| `clip_track(clip_id)` | `(VideoTrack, VideoClip)` or `None`. |
| `text_track_of(text_id)` | `(OverlayTrack, TextItem)` or `None`. |

- `duration_ms`: the maximum end over **all** clips and items on all tracks.
- `sort()`: sorts each track's clips or items by `(timeline_start_ms, id)`.
- `new_document(settings, main_track_id, overlay_track_id)` creates `[VideoTrack(name="Main"), OverlayTrack(name="Text")]`.

### 4.2 Invariants (`domain/invariants.py`)

`validate_document` (a bug guard: a failure means an operation is wrong, never the user):
- at least one video track;
- track ids unique, and all ids (tracks, clips, text items) unique across the document;
- per video track, the existing clip checks: sorted, no overlap, ≥ one frame, non-negative times, known asset, source range inside the asset;
- per overlay track, the existing text checks: sorted, ≥ one frame, non-negative start (text may overlap text).

### 4.3 Migration (`domain/migrations.py`, new; pure, no imports from `app` except types)

```python
def upgrade_v1_to_v2(raw: dict) -> dict      # returns a new dict; never mutates its input
def downgrade_v2_to_v1(raw: dict) -> dict    # lossy, for the Alembic downgrade only
def upgrade_document(raw: dict) -> dict      # v1 -> v2, v2 unchanged, anything else -> ValueError
```

`upgrade_v1_to_v2`:
- sets `schema_version` to 2;
- the video track gets `name: "Main"`, `locked: false`, `sync_lock: true`;
- the text track gets `kind: "overlay"`, `name: "Text"`, `locked: false`, `sync_lock: true`, and every item gets `kind: "text"`;
- keeps track ids, order and every other value. The output must validate as `ProjectDocument`.

`downgrade_v2_to_v1` keeps the main track and the default overlay track (as `kind: "text"`), drops all other tracks, and strips `name`, `locked`, `sync_lock` and item `kind`. If there is no overlay track, it adds an empty text track with a new UUID.

Canonical cases (`tests/unit/test_migrations.py`, one table):

| # | Input | Expected |
|---|---|---|
| M1 | v1, 2 clips + 1 text item | v2 as above; clip and text values identical |
| M2 | v1, empty tracks | v2 with empty `clips` / `items` |
| M3 | v1 with tracks listed text-first | Order kept (overlay first, then video); validates (main = the only video track) |
| M4 | v2 document into `upgrade_document` | Returned unchanged |
| M5 | `schema_version: 3` or missing | `ValueError` naming the version |
| M6 | Round trip: `downgrade(upgrade(v1)) == v1` for M1 and M2 | Equal |
| M7 | v2 with 2 video + 2 overlay tracks, downgraded | Main + topmost overlay only |

**Alembic `0003_document_v2.py`** (data migration; MySQL runs it inside one transaction because there's no DDL):
- `upgrade()`: for each row, read the JSON, apply `upgrade_document`, and write it back:
  - `projects.document`;
  - `project_history.document_before` and `document_after`;
  - `jobs.input` when it contains a `"document"` key (export jobs; the document sits at `input["document"]`).
  - Rows are read in batches of 100 by primary key. The migration imports only `app.domain.migrations`.
- `downgrade()`: the same, with `downgrade_v2_to_v1`.
- Integration test (real MySQL, `tests/integration/`): insert v1 rows into all three tables, run upgrade, check every stored document validates as v2, then downgrade and check equality with the inserted v1 JSON.

### 4.4 Errors (new `OperationError` rules)

| Rule | When |
|---|---|
| `track_not_found` | A `track_id` doesn't exist |
| `track_kind_mismatch` | E.g. `add_clip` to an overlay track, `add_text` to a video track, `move_clip` to an overlay track |
| `track_locked` | The operation would change items on a locked track, or delete one |
| `ripple_blocked` | A ripple would shift clips on another sync-locked video track into a clip that doesn't move. The message names the track (id and name) and the clip, and suggests `remove_ranges` (cuts the range on every sync-locked track) or `update_track(sync_lock=false)` |
| `last_video_track` | Deleting the only video track |
| `track_not_empty` | Deleting a track with clips or items, without `force` |
| `no_overlay_track` | `add_text` without `track_id` when no overlay track exists; the message says to call `add_track(kind="overlay")` |
| `index_out_of_range` | `add_track` / `move_track` index outside `0..len(tracks)` (add) or `0..len(tracks)-1` (move) |

### 4.5 Ripple (`operations/common.py`)

Replace `ripple(doc, at_ms, delta_ms)` with:

```python
def ripple(doc, op: str, edited: set[TrackId], at_ms: int, delta_ms: int) -> None
```

- **Moving tracks:** every track in `edited` (the edited track always moves, even with `sync_lock` off), plus every other track with `sync_lock` on and `locked` off. **Locked tracks never move.**
- On each moving track, every clip or item starting at or after `at_ms` shifts by `delta_ms`. Items starting before `at_ms` never move (the v1 rule).
- **Block check, before anything shifts, only when `delta_ms < 0`:** the closed range is `[at_ms + delta_ms, at_ms)`. On every moving **video** track not in `edited`, a clip that starts before `at_ms` and ends after `at_ms + delta_ms` raises `ripple_blocked`. Overlay tracks never block, because text may overlap. Positive ripples never block (moving items only move away).

`find_clip(doc, op, clip_id) -> tuple[VideoTrack, VideoClip]` and `find_text(...) -> tuple[OverlayTrack, TextItem]` search all tracks. `check_overlap` takes the track. A new `check_unlocked(op, track)` raises `track_locked`.

`placement.make_room(doc, op, track, drop_ms, duration_ms, moving=None)` works on the given track (rule R1-R16 unchanged) and ripples with `edited={track.id}`.

### 4.6 Operations

**Existing operations** (behavior for a v1-shaped document is unchanged; every existing test keeps passing once its expectations are updated mechanically):

| Operation | Change |
|---|---|
| `add_clip` | `track_id: TrackId \| None` (omit = main track). It must be a video track (`track_kind_mismatch`) and unlocked. "Append after the last clip" means the last clip **on that track**. |
| `move_clip` | `track_id: TrackId \| None` (omit = stay on the clip's current track). The target must be a video track. Source and target must be unlocked. Overlap and make-room checks run on the target track; a cross-track make-room ripple uses `edited={target}` after the clip is removed from its source track. A cross-track move without make-room leaves a gap on the source track. |
| `trim_clip`, `split_clip`, `delete_clip` | Act on the clip's own track, which must be unlocked. Ripples use `edited={that track}`. |
| `remove_ranges` | `track_id: TrackId \| None`. **Target tracks:** the given track; or, if omitted, the main track plus every other video track with `sync_lock` on and `locked` off. Snapping (`snap_to_clips`) looks at the clips of all target tracks and repeats until no edge moves. Ranges are cut left to right, and within one range the target tracks in list order (new ids follow that order). The ripple uses `edited = target tracks`. Overlay items are never cut (v1). `nothing_to_remove` uses the document duration. |
| `add_text` | `track_id: TrackId \| None` (omit = `default_overlay_track`, else `no_overlay_track`). Must be an overlay track, unlocked. |
| `update_text`, `delete_text` | Find the item on any overlay track; that track must be unlocked. |

Docstrings (they are the API docs, and later the agent's tool descriptions): add one sentence each, e.g. *"track_id: the video track to place it on; omit for the main track (the bottom video track)."* The existing ripple sentences change from "every clip and text item" to "everything on this track and on every sync-locked track".

**New track operations** (`operations/tracks.py`, all registered with `agent=False`):

| Operation | Params | Rules |
|---|---|---|
| `add_track` | `kind: Literal["video","overlay"]`, `name: str \| None`, `index: int \| None`, `sync_lock: bool = True` | Default name `"Video N"` / `"Overlay N"`, N = how many tracks of that kind exist after adding. Default index: video = directly above the topmost video track; overlay = top of the list. Returns the new track id. |
| `delete_track` | `track_id`, `force: bool = False` | `last_video_track`; `track_locked`; `track_not_empty` unless `force`. Deleting the main track makes the next video track the main track. |
| `update_track` | `track_id`, `name?`, `locked?`, `sync_lock?` | `nothing_to_change` if no field is given. Allowed on a locked track (it's how you unlock one). |
| `move_track` | `track_id`, `index` (final position) | `index_out_of_range`. May change which track is main; the docstring says so. |

**Registry:** `operation(name, params, mutates=True, agent=True)`. `OperationSpec.agent` is read only by `agent/tools.py` (`tool_definitions` skips `agent=False`) and by the agent loop's dispatch (a call to a hidden operation is answered like an unknown tool). The HTTP union includes every mutating operation.

**Canonical sync-lock cases** (`tests/unit/test_sync_lock.py`, one table using the DSL; tracks `video` (main), `text`, `v2`; times in seconds). Base main track for S1-S8 and S13: `[c1 0-10] [c2 10-20] [c3 20-30]`.

| # | Setup (besides the base) | Operation | Expected |
|---|---|---|---|
| S1 | v2 `[b1 25-28]` | `delete_clip c2 ripple` | main `[c1 0-10][c3 10-20]`; v2 `[b1 15-18]` |
| S2 | v2 `[b1 12-15]` | `delete_clip c2 ripple` | `ripple_blocked` (names v2, b1); document unchanged |
| S3 | as S2, v2 `sync_lock=false` | same | main closes; v2 `[b1 12-15]` unchanged |
| S4 | as S2, v2 `locked` (sync on) | same | main closes; v2 unchanged; no block |
| S5 | text `[t1 15-17] [t2 22-24]` | `delete_clip c2 ripple` | t1 stays 15-17; t2 → 12-14 (v1 behavior) |
| S6 | as S5, text `sync_lock=false` | same | t1, t2 unchanged |
| S7 | v2 `[b1 18-22] [b2 26-27]` | `trim_clip c2` +5 s out, ripple | c2 10-25, c3 25-35; b1 stays (starts before 20); b2 → 31-32 |
| S8 | v2 `[b1 10-15] [b2 20-22]` | `delete_clip b1 ripple` | `ripple_blocked` (main c2 intersects 10-15); with main `sync_lock=false`: v2 `[b2 15-17]`, main unchanged |
| S9 | v2 `[b1 10-15] [b2 20-22]`, v2 `sync_lock=false`, main `sync_lock=false` | `delete_clip b1 ripple` | v2 `[b2 15-17]` (the edited track always moves) |
| S10 | v2 `[b1 11-16]` | `remove_ranges [12-14]` | main `[c1 0-10][c2 10-12][n1 12-18][c3 18-28]`; v2 `[b1 11-12][n2 12-14]` |
| S11 | v2 `[b1 11-16]` | `remove_ranges [12-14] track_id=v2` | `ripple_blocked` (main c2); with `ripple=false`: v2 `[b1 11-12][n1 14-16]`, main unchanged |
| S12 | v2 `[b1 11-16]`, v2 `locked` | `remove_ranges [12-14]` | main as S10; v2 unchanged (not cut, not moved) |
| S13 | v2 `[b1 12-15]` | `move_clip c2 to 0 make_room` | `ripple_blocked` (closing c2's old slot 10-20 hits b1) |
| S14 | v2 `[b1 0-5]` | `add_clip` 4 s asset on v2 at 4 s, make_room | inserted at 5 (nearest edge): v2 `[b1 0-5][n1 5-9]`; main c1 stays, c2 → 14-24, c3 → 24-34 |
| S15 | v2 `[b1 0-5]`, v2 `locked` | `delete_clip b1` | `track_locked` |
| S16 | v2 `[b1 0-5]` | `move_clip b1 track_id=video to 40` | main gains b1 40-45; v2 empty |

Track-operation cases (`tests/unit/test_track_operations.py`, one table): default names and indexes (video inserted below the overlay track; overlay on top); explicit index; `index_out_of_range`; delete the last video track; delete non-empty with and without force; delete a locked track; delete main → next video track becomes main; `move_track` making v2 the main track; `update_track` with no fields; unlock a locked track; `add_text` with no overlay track; `add_clip` to an overlay track.

### 4.7 Notation (`domain/notation.py`)

- `format_track(track) -> str`: a video track formats like v1's `format_video`; an overlay track like v1's `format_text`.
- `format_timeline(doc)`: one line per track in list order, `"{track.id}: {format_track(track)}"`, each line right-stripped. The test DSL's default track ids are `video` and `text`, so existing assertion strings don't change.

### 4.8 Callers outside operations

| File | Change |
|---|---|
| `operations/read_tools.py` `project_view` | Unchanged output: `clips` from `main_track`; `texts` from `default_overlay_track` (empty if none); `timeline` = `"video: {format_track(main)}\ntext: {format_track(overlay)}"`. The agent sees what it sees today. (A5 redesigns the view.) |
| `domain/footage.py` `map_to_timeline`, `agent/perception.py` `clip_at`, `jobs/handlers.py` | `doc.video_track` → `doc.main_track`. The footage index stays main-track only in A1. |
| `render/compiler.py` | Main track as before. Text: items of every overlay track, in track order, then item order (drawn bottom to top). Raises `RenderError("multi-track export is not supported yet: track <name> has clips")` if any other video track has clips. |
| `services/projects.py` | `new_document(settings, new_uuid(), new_uuid())` (names come from `new_document`). |
| `scripts/eval_agent.py`, `scripts/eval_footage.py` | Accessor renames only. |
| `agent/prompts/system_v2.md` | No change in A1. |

### 4.9 Frontend (`frontend/`)

- Run `npm run gen:api` against the A1 backend. `TextTrack` disappears; `OverlayTrack` and `TextItem.kind` appear.
- `shared/api/types.ts`:
  - `videoClips(doc)` → clips of the **first** video track;
  - `textItems(doc)` → items of the **last** overlay track (matching the backend's `default_overlay_track`);
  - `documentDuration` → max end over all tracks' clips and items;
  - update the doc comment.
- `test/builders.ts`: `schema_version: 2`; tracks `{ id: 'video', kind: 'video', name: 'Main', locked: false, sync_lock: true, clips }` and `{ id: 'text', kind: 'overlay', name: 'Text', locked: false, sync_lock: true, items }`; items get `kind: 'text'`.
- Fix the type narrowings `kind === 'text'` on **tracks** in `geometry.test.ts` and similar. Selection kinds (`selection.kind === 'text'`) are UI state and stay.
- No UI change. `geometry.ts` make-room mirrors stay single-track (R1-R16 unchanged). Blocked ripples are server-side only until A5.

### 4.10 Test DSL (`backend/tests/support/dsl.py`)

- `project()` starts with tracks `video` (main, name "Main") and `text` (overlay, name "Text").
- `.video_track(id, *, name=None, locked=False, sync_lock=True)` and `.overlay_track(id, ...)` append a track and make it current for that kind. `.clip()` adds to the current video track and `.text()` to the current overlay track. `.at=` and gap placement work per track.
- `.track_flags(id, *, locked=None, sync_lock=None)` changes the defaults' flags (for S3, S6, S9).
- The DSL's own tests cover the new methods.

### 4.11 Docs (same change)

- `backend/app/domain/AGENTS.md`: contents (`migrations.py`, new accessors); gotchas (main = first video track; `default_overlay_track` = last overlay track; the additive-growth rule G17).
- `backend/app/operations/AGENTS.md`: `tracks.py`; the ripple rule and `ripple_blocked`; `agent=False`; `remove_ranges` target tracks.
- `backend/alembic/AGENTS.md`: 0003 is a data migration that imports `app.domain.migrations`.
- `backend/AGENTS.md` operation catalog: `add_track` / `delete_track` / `update_track` / `move_track` → status A1 (kind `video` / `overlay`).
- [open-decisions.md](../open-decisions.md): move **B4** to Decided ("per-track sync-lock with `ripple_blocked`; 07 G4, 07-a1 §4.5").
- [07-execution.md](../07-execution.md) tracker: A1 row.

## 5. Acceptance

1. `make test`, `make lint typecheck` (backend) and `npm test`, lint and typecheck (frontend) pass.
2. Tables M1-M7, S1-S16 and the track-operation table pass. Every existing operation test passes; where an expectation changed, it changed only mechanically (renamed accessors, tracks in notation).
3. The Alembic integration test passes (upgrade and downgrade on real MySQL).
4. On a dev database with existing projects, `alembic upgrade head` succeeds, projects open in the editor, undo/redo across the migration works, and an export of an existing project is byte-for-byte the same FFmpeg command as before (`compile` output compared in a test on a DSL project).
5. The agent eval (`qwen3-small`, 5 runs) still passes all 10 cases at ≥ 4/5. Tool definitions are unchanged except for the new optional `track_id` params.

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| A1-1 | Fields added in A1 | Only `name`, `locked`, `sync_lock`, overlay track kind, item `kind`; everything rendered comes later (G17) | *(rec.)*, implemented |
| A1-2 | Ripple conflicts on other tracks | Reject with `ripple_blocked`; no automatic trimming | *(rec.)*, implemented |
| A1-3 | `remove_ranges` without `track_id` | Cuts from main + every unlocked sync-locked video track | *(rec.)*, implemented |
| A1-4 | Default overlay track | The topmost (last) overlay track; `add_text` with none fails | *(rec.)*, implemented |
| A1-5 | Default index of a new video track | Directly above the topmost video track (below overlays) | *(rec.)*, implemented |
| A1-6 | Agent access in A1 | Track operations hidden (`agent=False`); agent view unchanged | *(rec.)*, implemented |
| A1-7 | Old compiler and multi-track | Rejects clips on non-main video tracks; draws all overlay tracks | *(rec.)*, implemented |
| A1-8 | Main track | The first video track in list order, so `move_track` / `delete_track` can change it | 07 §3 |
