# 04: Make room when dropping clips (squeeze-in drag)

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

Status: **implemented** (2026-11-12); see §7. Decisions come from a grill-me session on 2026-11-12. Rows marked *(rec.)* in §6 are recommendations the user has not explicitly confirmed.

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/operations/AGENTS.md`; [frontend/AGENTS.md](../../frontend/AGENTS.md); `frontend/src/features/timeline/AGENTS.md`; `frontend/src/features/library/AGENTS.md`; `frontend/src/features/editor/AGENTS.md`.

## 1. Problem

Dropping a clip where there isn't room fails:
- **A library drop** (`add_clip`) that overlaps a clip is rejected with a toast, and nothing is placed.
- **A plain move** (`move_clip`) that overlaps is rejected the same way.
- **Reordering** works only with Alt held (`move_clip insert=true`), only at clip boundaries, and with a confusing "measured after lifting" coordinate.

"Rejected, nothing happened" is the worst outcome of a drag. Every drop should succeed by making room.

## 2. Technical plan

### 2.1 The rule ("make room")

This applies to every clip drop, both library drops and moves of existing clips. Let `t` be the requested start, as the user sees it during the drag (before anything moves), and `d` the dropped clip's duration.

1. **Onto a clip.** `t` is inside another clip `X`, meaning `X.start ≤ t < X.end`. This is an *insert*:
   - Snap to `X`'s nearest edge: `X.start` if `t − X.start ≤ X.end − t`, else `X.end`. A tie goes to the start.
   - For a **move**, this is a *reorder*: the moved clip is lifted out first, and its old slot closes (later items move left by `d`).
   - Everything starting at or after the insert point moves right by `d`. Clips are never cut.
2. **Into empty space.** `t` is in a gap, or after the last clip.
   - The clip lands **exactly at `t`**.
   - If the next clip starts before `t + d`, that clip and everything after it move right by the **shortfall** `t + d − next.start`.
   - For a **move**, the old slot stays as a gap.
3. **Text** follows the existing simple sync-lock. Text starting at or after a point where items move left or right moves by the same amount. Text starting inside the moved clip's old range stays where it is.
4. **One drop is one operation**, so it is one undo step.
5. **No modifier keys.** Alt-insert is removed, and so is its toolbar hint. Shift on clip edges stays "ripple trim".

### 2.2 Where it lives

- **Backend (authoritative).** A pure `make_room()` in `backend/app/operations/placement.py`, used by a new `make_room: bool` param on `add_clip` and `move_clip`. It replaces `move_clip.insert`. The agent gets the same behavior through the same operations (root AGENTS.md rule 2).
- **Frontend (preview only).** A pure mirror, `makeRoom()` in `frontend/src/features/timeline/geometry.ts`, used only to draw other clips sliding aside during a drag. The server's result always replaces the preview.
- **Shared cases.** The table in §4.1 is the shared source of truth: each side implements **every row** as a table-driven test with the same case names. Scenario data stays local to each test, per the testing philosophy.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Squeeze-in only for library drops; moves unchanged | Inconsistent drag behavior; moves would keep failing on overlap (Q1). |
| Squeeze-in behind a modifier | The default drag would still fail (Q1). |
| Split the clip under the drop point (insert edit) | Destroys clips by accident as a default (Q2). Could return later as a modifier. |
| Push by the full clip length even into a gap | Grows gaps the user made on purpose (Q3). |
| Close the gap and insert | Silently deletes gaps (Q3). |
| Frontend-only (client composes `move_clip`s) | The agent wouldn't get the behavior, and the rule would exist only in TypeScript (Q4). |
| Backend-only, no live preview | Clips would jump on release with no warning (Q4). |
| Moves never close their old slot | Every reorder leaves a hole, and there is no "close gap" tool (Q5). |
| Moves always close their old slot | A small nudge into free space would shift everything after it (Q5). |
| Alt = exact placement / Alt = overwrite | Exact placement protects a case nobody asked for. Overwrite is its own feature, recorded as D8 (Q6). |

## 4. Detailed implementation

### 4.1 Canonical cases (implemented on both sides)

The timeline is **A 0–5 s, B 5–10 s, C 10–15 s** unless a case says otherwise. "New" is the dropped asset. Times are in seconds, results are clip ranges.

| # | Case | Drop | Result |
|---|---|---|---|
| R1 | Library drop onto B, nearer its start | new (3 s) at 6 | A 0–5, **new 5–8**, B 8–13, C 13–18 |
| R2 | Library drop onto B, nearer its end | new (3 s) at 9 | A 0–5, B 5–10, **new 10–13**, C 13–18 |
| R3 | Tie goes to the start | new (3 s) at 7.5 | A 0–5, **new 5–8**, B 8–13, C 13–18 |
| R4 | Exactly on a boundary counts as inside the clip that starts there | new (3 s) at 5 | A 0–5, **new 5–8**, B 8–13, C 13–18 |
| R5 | After the end | new (3 s) at 20 | A, B, C unchanged, **new 20–23** |
| R6 | Gap that fits (timeline A 0–5, C 10–15) | new (3 s) at 6 | A 0–5, **new 6–9**, C 10–15 |
| R7 | Gap too small, push by the shortfall (A 0–5, C 10–15) | new (3 s) at 8 | A 0–5, **new 8–11**, C 11–16 |
| R8 | Text follows sync-lock (R1, plus text T1 at 4–6 and T2 at 12–13) | new (3 s) at 6 | as R1; T1 stays at 4–6 (starts before 5); T2 moves to 15–16 |
| R9 | Move C onto A, nearer its start (reorder to the front) | C at 1 | **C 0–5**, A 5–10, B 10–15 |
| R10 | Move A onto C, nearer its end (reorder to the end) | A at 14 | B 0–5, C 5–10, **A 10–15** |
| R11 | Move A onto C, nearer its start | A at 11 | B 0–5, **A 5–10**, C 10–15 |
| R12 | Move into free space after the end (the old slot stays) | A at 20 | B 5–10, C 10–15, **A 20–25** (gap 0–5) |
| R13 | Move into a gap too small (timeline A 0–5, C 10–15, B 20–25) | B at 7 | A 0–5, **B 7–12**, C 12–17 |
| R14 | Nudge into its own space (empty space, shortfall push) | B at 6 | A 0–5, **B 6–11**, C 11–16 |
| R15 | Reorder that changes nothing | B at 4 (onto A, nearer its end) | unchanged; the frontend sends no operation |
| R16 | Negative start | any at −1 | rejected, rule `negative_time` (unchanged) |

Note on R13: B's old slot (20–25) stays empty, because this is a move into free space. C is pushed by the shortfall 7 + 5 − 10 = 2, so C becomes 12–17. Nothing else moves.

### 4.2 Backend

**New `backend/app/operations/placement.py`** (pure, no I/O, mypy strict):

```python
def make_room(doc: ProjectDocument, drop_ms: Ms, duration_ms: Ms,
              moving: VideoClip | None = None) -> Ms:
    """Apply the make-room rule (plan 04 §2.1) to `doc` in place and return where the
    placed clip starts. `moving` is the clip being moved (still on the track, at its old
    position), or None for a new clip. It is removed from the track here; the caller
    sets its start and appends it again. Raises OperationError(negative_time)."""
```

Algorithm. `others` is the video clips except `moving`.
1. `check_not_negative(op, drop_ms, "timeline_start_ms")`.
2. `target` = the clip in `others` with `start ≤ drop_ms < end` (at most one exists, because clips never overlap).
3. If `moving` is given, remove it from `doc.video_track.clips`.
4. **If `target` exists (insert/reorder):**
   - `at = target.start if drop_ms − target.start <= target.end − drop_ms else target.end`.
   - If `moving`: `ripple(doc, moving.timeline_end_ms, −moving.duration_ms)` to close the old slot, and if `at ≥ moving.timeline_end_ms` then `at −= moving.duration_ms`. Read `moving`'s old end before the ripple, because `moving` is no longer on the track and won't be shifted.
   - `ripple(doc, at, +duration_ms)`.
   - Return `at`.
5. **Else (empty space):**
   - `next` = the first clip in `others` with `start ≥ drop_ms`, by start.
   - If `next` and `drop_ms + duration_ms > next.start`: `ripple(doc, next.start, drop_ms + duration_ms − next.start)`.
   - Return `drop_ms`.

`ripple()` is the existing helper in `operations/common.py`. It moves clips and text starting at or after a point, which is what makes text follow sync-lock (§2.1 rule 3).

**`backend/app/operations/add_clip.py`**
- `AddClipParams` gains `make_room: bool = Field(default=False, description=...)`. The docstring says: "With make_room=true the clip never fails on overlap: dropped inside a clip it is inserted at that clip's nearest edge and later clips move right; dropped in a gap that is too small, later clips move right just enough."
- In the function, when `make_room` is true and `timeline_start_ms` is not None, `start = make_room(doc, start, duration)` replaces `check_overlap`. Appending (no start) is unchanged.

**`backend/app/operations/move_clip.py`**
- **Remove** `insert`, and **add** `make_room: bool = False`. The docstring is rewritten to explain plain moves (reject on overlap) and `make_room` (reorder when dropped onto a clip, exact placement plus shortfall push in free space), and that `timeline_start_ms` is measured on the timeline **as it is now** (no "after lifting").
- Function: when `make_room` is true, `clip.timeline_start_ms = make_room(doc, p.timeline_start_ms, clip.duration_ms, moving=clip)`, then `doc.video_track.clips.append(clip)`. The old insert branch and its `inside_clip` rule are deleted.

**Tests**
- New `backend/tests/unit/test_make_room.py`: table-driven over R1–R16, using `project()` and `assert_timeline`, running through `apply_operation` with `add_clip` / `move_clip` and `make_room=True`.
- `tests/unit/test_operations.py`: delete the three `move_clip insert` happy cases and the `inside_clip` rejection (R9–R11 now cover them). Plain-move and `add_clip` overlap rejections stay; they still apply when `make_room` is false.

**Agent**
- `backend/app/agent/prompts/system_v2.md`, edited in place because v2 is unreleased:
  - "move_clip with insert=true" becomes "move_clip with make_room=true" (two lines).
  - Add a rule: "To place or reorder clips, use add_clip/move_clip with make_room=true: it never fails on overlap."
- Re-run `scripts/eval_agent.py` with `qwen3-small`. The pass bar is unchanged. Case 4 ("Move the last clip to the beginning") is the one most affected.

### 4.3 Frontend

**`frontend/src/features/timeline/geometry.ts`**
- New pure function and type:
  ```ts
  export interface RoomPlan {
    /** Start of the placed clip in the resulting timeline. */
    start: Ms
    /** True when dropped onto a clip (inserted at its nearest edge; a move closes its old slot). */
    reorder: boolean
    /** Resulting start of every *other* clip whose start changes (clip id → ms). */
    moved: Record<string, Ms>
  }
  export function makeRoom(clips: VideoClip[], dropMs: Ms, durationMs: Ms, movingId?: string): RoomPlan
  ```
  This is the same algorithm as §4.2, without text.
- `DragModifiers`: remove `insert` (keep `ripple`).
- `clipDrag(kind === 'move')`:
  - Delete the Alt/insert branch.
  - The drop is `snapBlock(clip.start + deltaMs, duration, ctx)`, clamped at 0, then `plan = makeRoom(videoClips(doc), drop, duration, clip.id)`.
  - Preview: `{ ...base, timeline_start_ms: plan.start, others: plan.moved }`.
  - Operations: `[]` if `plan.start === clip.timeline_start_ms` and `plan.moved` is empty (R15). Otherwise `[op('move_clip', { clip_id, timeline_start_ms: drop, make_room: true })]`. The operation carries the **drop** time, not `plan.start`, so the server applies the same rule.
- `geometry.test.ts`: a new `it.each` over R1–R15 for `makeRoom`. Replace the two "insert-move" `clipDrag` cases with a move onto a clip (R9) and a move into free space (R12). Keep the plain-move snapping cases (now with `make_room: true` in the expected op).

**`frontend/src/features/editor/model/store.ts`**
- `DragPreview` clip variant: replace `insertAt?: Ms` with `others?: Record<string, Ms>`, the preview starts of other clips that move.
- New variant `{ kind: 'asset'; assetId: string; timeline_start_ms: Ms; duration_ms: Ms; others: Record<string, Ms> }`, the ghost of a library drop.
- New state `assetDrag: { assetId: string; durationMs: Ms } | null` with `setAssetDrag()`. Browsers hide `dataTransfer` data during `dragover` (only the types are readable), so the asset's duration must come from the store.

**`frontend/src/features/library/LibraryPanel.tsx`**
- `AssetRow` `onDragStart` also calls `setAssetDrag({ assetId, durationMs: asset.duration_ms })`. A new `onDragEnd` clears it.

**`frontend/src/features/timeline/Timeline.tsx`**
- Replace the `dropAt` state and its marker.
- `onDragOver`:
  - Read `assetDrag`; compute `drop = dropTime(event, durationMs)` (it now snaps with the real duration) and `makeRoom(clips, drop, durationMs)`.
  - Set `dragPreview` to the `asset` variant.
- `onDragLeave` / `onDrop` clear it.
- `onDrop` calls `actions.addClip(assetId, drop)`.
- Clip rendering: each `ClipBlock` gets `shiftedStartMs = (dragPreview?.kind === 'clip' || dragPreview?.kind === 'asset') ? dragPreview.others[clip.id] : undefined`.
- The `asset` preview renders as a dashed ghost block on the video track.
- Toolbar hint: `Drag to move · drop on a clip to insert · Shift ripple trim` (no Alt).

**`frontend/src/features/timeline/TimelineItems.tsx`**
- `ClipBlock` takes an optional `shiftedStartMs?: Ms`: if set, the block renders at that start, with a short CSS transition so pushed clips slide.
- Remove the `insertAt` marker.
- New small `GhostClip` component (dashed outline, asset name, `aria-hidden`).

**`frontend/src/features/timeline/useDragGesture.ts`**
- Stop reading `event.altKey`.

**`frontend/src/features/timeline/actions.ts`**
- `addClip(assetId, startMs)` sends `make_room: true` when `startMs` is given. Append (`+` button, no start) is unchanged.

**Generated types**
- `npm run gen:api` after the backend change: `move_clip` loses `insert` and both operations gain `make_room`.

**Tests (component)**
- `Timeline.test.tsx`: dragging an existing clip onto another commits `move_clip {make_room: true}` with the drop time.
- A library drop (simulate `dragstart` with the store set, `dragover`, then `drop` on the track) commits `add_clip {make_room: true}`.
- During `dragover`, the pushed clip's block renders at its shifted position (check its `style.left`).

**e2e (`frontend/e2e/editor.spec.ts`)**
- Extend the manual flow: add the fixture twice, then drop it again onto the first clip's start. Assert three clips, with the new one first.

### 4.4 Docs (same change)

- `backend/app/operations/AGENTS.md`: `placement.py` and the `make_room` gotcha (coordinates measured before the move; the old `insert` was removed).
- `backend/AGENTS.md` operation catalog: `add_clip` / `move_clip` rows mention `make_room`.
- `frontend/src/features/timeline/AGENTS.md`: the gesture → operation mapping (drag = `move_clip make_room`; no Alt), `makeRoom`, ghost preview.
- `frontend/src/features/library/AGENTS.md`: `assetDrag` on drag start/end.
- `frontend/src/features/editor/AGENTS.md`: the new store fields.
- `plans/open-decisions.md`: add **D8**, "Overwrite drop (replace what's under the dropped clip)". Default for now: none.

### 4.5 Steps

Each step is one session and ends green (`make lint typecheck test`, `npm run check`).

1. Backend: `placement.py`, `add_clip` / `move_clip` params, `test_make_room.py`, test cleanup, prompt edit, agent eval re-run.
2. Frontend model and geometry: regenerate the types, `makeRoom` + tests, `clipDrag` change, store types.
3. Frontend UI: library `assetDrag`, `Timeline` drag-over preview + ghost, `ClipBlock` shifted rendering, hint text, component tests, e2e, docs.

### 4.6 Acceptance criteria

- **A1.** Every row R1–R16 passes in both `test_make_room.py` and `geometry.test.ts`.
- **A2.** In the browser:
  - dropping an asset onto a clip inserts it at the nearer edge and slides later clips;
  - dropping into a gap that fits places it exactly;
  - a gap that's too small pushes later clips by just the shortfall;
  - other clips visibly slide during the drag, before release.
- **A3.** Moving a clip onto another reorders and closes its old slot. Moving into free space leaves its old slot as a gap.
- **A4.** Text after a push point moves with the clips (R8).
- **A5.** One drop is one undo step. Undo restores the exact previous timeline.
- **A6.** There is no Alt behavior or hint. Shift-trim is unchanged.
- **A7.** `scripts/eval_agent.py` with the configured model still passes (≥ 4/5 per case).
- **A8.** The e2e flow passes.

## 5. Risks

| Risk | Mitigation |
|---|---|
| The TS preview and the Python rule drift apart | One canonical table (§4.1) implemented on both sides with matching case names. The server result always replaces the preview. |
| Removing `insert` changes the agent's tool | The prompt is updated in the same step and the agent eval is re-run (A7). |
| `dragover` can't read which asset is dragged | `assetDrag` in the editor store, set on `dragstart` (§4.3). |
| Small nudges now push neighbours (R14) | It's the agreed rule (Q3). The live preview shows it before release. |

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| Q1 | Which drags make room | Every drag (library drops and moves), by default | user |
| Q2 | Drop inside a clip | Snap to its nearest edge; never split | user |
| Q3 | Gap too small | Land exactly; push later clips by the shortfall | user |
| Q4 | Where the rule lives | Backend operations (authoritative) + frontend mirror for the preview | user |
| Q5 | Moved clip's old slot | Closes on a reorder (dropped onto a clip); stays on a free-space move | user |
| Q6 | Alt key | Removed; overwrite recorded as D8 | user |
| R-a | Drop coordinates | Measured on the timeline as it is now (before lifting) | *(rec.)* |
| R-b | `make_room` default | `false` at the operation level (plain API calls keep exact placement); the UI always sends `true`; the agent prompt tells it to use `true` | *(rec.)* |
| R-c | Live preview scope | Clips only; text moves on commit | *(rec.)* |
| R-d | Prompt file | Edit `system_v2.md` in place (unreleased) | *(rec.)* |


## 7. Implementation notes (2026-11-12)

| # | Note |
|---|---|
| N1 | `make_room()` takes the operation name (`op`) as a parameter, so `negative_time` errors name `add_clip` or `move_clip`. |
| N2 | The frontend implements R1-R7 and R9-R15 for `makeRoom`. R8 (text) is backend-only, because the preview shows clips only (R-c). R16 cannot happen in the UI, which clamps drops at 0. |
| N3 | The old `insert` tests in `test_operations.py`, and the two callers using `insert=True` (`tests/media/test_export_end_to_end.py`, `scripts/demo_manual.py`), now use `make_room=True`. |
| N4 | The "rejected edit" component test drags right instead of left. Its old left drag now lands on the clip's own position (R15) and sends nothing. |
| N5 | `GhostClip` exposes `data-start-ms`. Tests assert timeline time, not pixels. jsdom has no `DragEvent`, so `clientX` is set by hand (`fireDrag`). |

Verification:
- **Backend:** 261 tests pass, lint and mypy are clean.
- **Frontend:** `npm run check` passes (127 tests, zero lint warnings), and both e2e tests pass, including the new make-room drop and its one-step undo.
- **Agent:** the evaluation with `qwen3-small` and the updated prompt scored 50/50 ([agent-eval-2026-11-12-qwen3-small.md](../results/agent-eval-2026-11-12-qwen3-small.md)). The run earlier the same day was renamed `...-sprint3.md`.
- **Browser:** checked in Chromium mid-drag: dragging the third clip onto the first draws the other two pushed to 0:06 and 0:12 before release, and the result after release matches.

Acceptance A1-A8: met.
