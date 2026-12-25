# 05: Drag the playhead (scrubbing)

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

Status: **implemented** (2026-11-12); see §7. Frontend only; no backend or API change. Rows marked *(rec.)* in §6 are recommendations the user has not confirmed yet.

Read first: [frontend/AGENTS.md](../../frontend/AGENTS.md); `frontend/src/features/timeline/AGENTS.md`; `frontend/src/features/preview/AGENTS.md`; `frontend/src/features/editor/AGENTS.md`.

## 1. Problem

The playhead (the red line with a diamond head) can only be moved with one click at a time: a press on the ruler or on an empty part of a track sets it once. Pressing and dragging does nothing:
- `Ruler` handles `onPointerDown` only.
- `Playhead` is `pointer-events-none`.

Users expect to hold the mouse or trackpad button and drag to scrub through the video, watching the preview update as they go.

## 2. Technical plan

**Scrub gesture.** Pressing on the ruler or on the playhead's head starts a scrub:
- The pointer is captured, so the drag keeps working outside the ruler.
- Every move sets the playhead, and the preview follows.
- Releasing ends the scrub.

Clicking without moving behaves exactly as today: one seek.

**Where you can grab:**
- **Anywhere on the ruler:** the playhead jumps to the pointer, then follows it.
- **The playhead's head (the diamond):** it follows the pointer **from where it is**, with no jump of up to half the head's width.
- **The line over the tracks stays click-through**, so it never steals clicks or drags meant for the clips under it.
- **Empty track space keeps click-to-seek only**, which leaves drag on empty space free for a future marquee selection.

**Behavior while scrubbing:**
- **Playback pauses** when a scrub starts and stays paused after release, as in most editors.
- **Snapping:**
  - The playhead always lands on a frame.
  - With the magnet (snapping) on, it also snaps to clip and text edges within the existing 8 px threshold, so you can land exactly on a cut before pressing **S**.
  - It does not snap to itself.
- **Range:** clamped to `[0, project duration]`. Clicking the ruler gets the same clamp, so the playhead can't be left in the empty tail past the end.
- **Smoothness:** pointer moves are coalesced to **one store update per animation frame**, so a 120 Hz trackpad doesn't trigger more video seeks than the screen can show. The preview engine already re-seeks while paused, with a 20 ms tolerance.

**Accessibility.** The head becomes a focusable `role="slider"` with `aria-valuemin`, `aria-valuemax`, `aria-valuenow` and `aria-valuetext` (e.g. "0:12.500"):
- **← / →** move one frame.
- **Shift + ← / →** move one second.
- **Home / End** jump to the start or the end.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Make the whole red line grabbable over the tracks | It sits on top of clips (z-30), so a hit area there would steal clip clicks and drags right under the playhead. Editors usually scrub from the ruler and head. |
| Drag-scrub on empty track space too | Takes the gesture a marquee selection would need later. Click-to-seek there still works. |
| Keep playing while scrubbing / resume on release | Fights the user's hand (the clock moves while they drag) and adds state. Pausing is the common editor behavior. |
| Update the store on every `pointermove` | Up to 120 updates/s on trackpads, each re-rendering readouts and asking the video to seek. Once per animation frame is enough. |
| Absolute positioning when grabbing the head | The playhead jumps by up to half the head's width (about 150 ms at the default zoom) on grab. A delta from the press point avoids it. |
| No clamp at the end (today's click behavior) | Leaves the playhead in the empty 10 s tail, where split/add-text act on nothing. |

## 4. Detailed implementation

### 4.1 Pure logic: `frontend/src/features/timeline/geometry.ts`

```ts
/** Playhead position for a scrub to `rawMs`: clamped to [0, durationMs], then snapped to a
 * snap target (when snapping is on) or else the nearest frame. */
export function scrubTime(rawMs: Ms, durationMs: Ms, ctx: SnapContext): Ms
```

It clamps first, then calls the existing `snapEdge(ms, ctx)`. Snap targets come from `snapTargets(doc, playheadMs)` with the playhead itself removed: the hook builds the context with `snapTargets(doc, -1)` and filters out `-1`. Equivalently, add an `includePlayhead = true` parameter to `snapTargets` and pass `false`.

`geometry.test.ts` gets an `it.each` table:

| Case | Raw | Duration | Targets | Expected |
|---|---|---|---|---|
| Below zero clamps to 0 | −500 | 10 000 | – | 0 |
| Past the end clamps to the end | 12 000 | 10 000 | – | 10 000 |
| Snaps to a nearby clip edge | 4 960 | 10 000 | [5 000] | 5 000 |
| Far from targets snaps to a frame (60 fps) | 5 009 | 10 000 | [9 000] | 5 017 |
| Snapping off (no targets) still snaps to frames (frame 299 at 60 fps) | 4 990 | 10 000 | [] | 4 983 |

### 4.2 Gesture hook: new `frontend/src/features/timeline/useScrub.ts`

```ts
export interface ScrubOptions {
  /** Timeline ms under a pointer x (Timeline's existing timeFromClientX). */
  timeAt: (clientX: number) => Ms
  /** Snap context and project duration at the moment of the move. */
  context: () => { ctx: SnapContext; durationMs: Ms }
}

export function useScrub(options: ScrubOptions): {
  /** Press on the ruler: jump to the pointer, then follow it. */
  onRulerPointerDown: (event: React.PointerEvent<HTMLElement>) => void
  /** Press on the head: follow the pointer from the current position (no jump). */
  onHeadPointerDown: (event: React.PointerEvent<HTMLElement>) => void
  onPointerMove: (event: React.PointerEvent<HTMLElement>) => void
  onPointerUp: (event: React.PointerEvent<HTMLElement>) => void
  onPointerCancel: (event: React.PointerEvent<HTMLElement>) => void
}
```

**Behavior:**
- **On press:**
  - Primary button only, and `stopPropagation`, so the track's click-to-seek doesn't also fire.
  - `setPointerCapture` on the pressed element.
  - `useEditorStore.getState().setPlaying(false)`.
  - Remember the scrub origin in a ref (`mode: 'ruler' | 'head'`, `startX`, `startMs`).
  - For the ruler: set the playhead to `scrubTime(timeAt(clientX))` immediately. This preserves today's click-to-seek.
- **Move:**
  - Compute the raw time: `ruler` uses `timeAt(clientX)`; `head` uses `startMs + pxToMs(clientX − startX, pxPerSecond)`.
  - Store it as the pending time, and schedule a single `requestAnimationFrame` (if none is pending).
  - That frame applies `setPlayhead(scrubTime(pending, durationMs, ctx))`.
- **Release / cancel:**
  - Flush any pending frame synchronously, so the final position is exact.
  - Clear the ref, then `cancelAnimationFrame`.
  - Pointer capture is released by the browser.
- **Unmount:** cancel any pending frame.
- **Refs:** the options are kept in a ref updated in `useLayoutEffect`, the same pattern as `useHotkeys`, because the lint rules forbid writing refs during render.

### 4.3 Components: `frontend/src/features/timeline/Timeline.tsx`

- Create `const scrub = useScrub({ timeAt: timeFromClientX, context: () => ({ ctx, durationMs: documentDuration(doc) }) })`, where `ctx` is built like the existing `dropTime` (`fps`, `pxPerSecond`, snap targets without the playhead when snapping is on).
- **`Ruler`:** replace the `onSeek` prop with `scrub`. Its interactive div gets `onPointerDown={scrub.onRulerPointerDown}`, `onPointerMove`, `onPointerUp`, and `onPointerCancel`, and its cursor changes from `cursor-pointer` to `cursor-ew-resize`.
- **`TrackRow` click-to-seek** (`seek`) is kept, but it now uses `scrubTime` for the same clamp and frame snapping, with targets that ignore the playhead.
- **`Playhead`** gets `scrub` and the project duration:
  - The **line** stays `pointer-events-none`.
  - The **head** becomes its own element: `pointer-events-auto`, `cursor-ew-resize`, a hit area at least 16 × 16 px (the visible diamond stays 12 px), positioned in the ruler row above the ruler (`z-40`).
  - The head gets `tabIndex={0}`, `role="slider"`, `aria-label="Playhead"`, `aria-valuemin={0}`, `aria-valuemax={durationMs}`, `aria-valuenow={playheadMs}`, `aria-valuetext={formatTime(playheadMs)}`.
  - Head pointer handlers come from `scrub.onHeadPointerDown` and friends.
  - `onKeyDown`: ←/→ = ±1 frame (`frameTime(1, fps)`), Shift = ±1000 ms, Home = 0, End = duration, each through `scrubTime` (without edge snapping, so arrow keys always move one frame). Handled keys `preventDefault`, so the timeline doesn't scroll.
- **Collision with the editor's existing ←/→ hotkeys** (`ArrowLeft` / `ArrowRight` → `stepFrames(±1)` in `features/editor/EditorPage.tsx`): `useHotkeys`'s `isTyping()` already ignores inputs, textareas, selects, contenteditable, and dialogs. Add `target.closest('[role="slider"]') !== null` there, so a focused head doesn't move twice. This also fixes an existing bug: arrow keys on the inspector's font-size slider (Radix, also `role="slider"`) currently step the playhead too. It is one condition in `frontend/src/shared/hooks/useHotkeys.ts`, and needs a unit test.

No store changes. `playheadMs`, `setPlayhead` and `setPlaying` already exist. `setPlayhead` already rounds and clamps at 0.

### 4.4 Tests

| Where | Test |
|---|---|
| `geometry.test.ts` | The `scrubTime` table (§4.1). |
| `Timeline.test.tsx` | Press on the ruler at 2 s, move to 5 s, release. The playhead is 5000, there was a store update during the drag (assert after the move, before release, with fake rAF or `await` a frame), and nothing was committed. |
| `Timeline.test.tsx` | Grabbing the head and moving +100 px at 100 px/s moves the playhead by +1 s from where it was, not to the pointer position. |
| `Timeline.test.tsx` | Scrubbing while `playing: true` sets `playing` to false. |
| `Timeline.test.tsx` | With snapping on, a scrub that ends 3 px from a clip edge lands exactly on the edge. |
| `Timeline.test.tsx` | Keyboard on the focused head: → = +1 frame (17 ms at 60 fps), Shift+→ = +1000, End = duration. The global frame-step hotkey does not also fire. |
| `useHotkeys` test | Events from a `role="slider"` target are ignored. |
| `e2e/editor.spec.ts` | In the existing manual flow, drag the playhead head with `page.mouse.down/move/up` to about 3 s. Assert the transport time readout shows `0:03.` and the `Playhead` slider's `aria-valuenow` is between 2900 and 3100. |

jsdom has no `requestAnimationFrame` timing guarantees: the tests use `vi.useFakeTimers({ toFake: ['requestAnimationFrame'] })` and advance one frame, or flush on pointer up (which §4.2 guarantees).

### 4.5 Docs (same change)

- `frontend/src/features/timeline/AGENTS.md`: `useScrub.ts`, `scrubTime`, the playhead head as a slider, and gotchas (line click-through by design; rAF coalescing; release flushes; the hotkey collision rule).
- `frontend/src/shared/AGENTS.md`: `useHotkeys` ignores slider targets.
- `frontend/src/features/editor/AGENTS.md` (shortcuts): note that ←/→ on a focused playhead are handled by the slider.

### 4.6 Steps

One session:
1. `scrubTime` + tests.
2. `useScrub`.
3. `Ruler` / `Playhead` / `seek` wiring.
4. The hotkey guard.
5. Component tests.
6. e2e.
7. Docs.

Must end with `npm run check` and `npm run e2e` green.

### 4.7 Acceptance criteria

- **S1.** Holding the button on the ruler and moving scrubs continuously. The preview frame and the time readout follow during the drag, not only on release.
- **S2.** Grabbing the head scrubs from its current position without a jump.
- **S3.** A click without movement still seeks once, exactly as before.
- **S4.** A scrub that started on the ruler keeps working when the pointer leaves the ruler or the window, until release.
- **S5.** Scrubbing pauses playback.
- **S6.** The playhead lands on frames, snaps to clip/text edges when the magnet is on, and stays within `[0, duration]`.
- **S7.** Clips under the playhead line can still be clicked and dragged.
- **S8.** The head is keyboard-operable (←/→, Shift, Home/End) and announced as a slider, and frame stepping doesn't happen twice.
- **S9.** `npm run check` and e2e pass.

## 5. Risks

| Risk | Mitigation |
|---|---|
| Rapid seeks stutter on large original files (no proxies yet, open decision D1) | One update per frame, plus the engine's existing 20 ms tolerance. If it still stutters on 4K sources, that's D1 (proxies), not this feature. |
| The head's hit area overlaps ruler labels | The labels are `pointer-events-none` already; the head is above them. |
| Clamping click-to-seek at the end changes today's behavior | Intended (§3). Only clicks past the last item are affected. |

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| S-a | Where scrubbing starts | Ruler and playhead head; not the line, not empty track space | *(rec.)* |
| S-b | Playback during a scrub | Pause, stay paused | *(rec.)* |
| S-c | Snapping | Frames always; clip/text edges when the magnet is on | *(rec.)* |
| S-d | Range | Clamp to `[0, duration]`, also for click-to-seek | *(rec.)* |
| S-e | Keyboard | Head is a slider: ←/→ frame, Shift second, Home/End | *(rec.)* |


## 7. Implementation notes (2026-11-12)

| # | Note |
|---|---|
| N1 | `snapTargets(doc, playheadMs \| null, excludeId?)`: passing `null` leaves the playhead out (§4.1's option). |
| N2 | `useScrub` is called before `Timeline`'s `if (!doc) return null` (rules of hooks), so its `context()` returns `null` without a project. |
| N3 | Pressing the head also focuses it, so the arrow keys work right after a drag. Ruler and head use `touch-none` so trackpad/touch drags don't scroll the page. |
| N4 | `isTyping` in `useHotkeys.ts` is exported for its new unit test (`useHotkeys.test.ts`). |
| N5 | The §4.1 row "snapping off" was corrected: 4 990 ms at 60 fps is frame 299, i.e. 4 983 ms (the plan said 5 000). |

Verification:
- `npm run check`: 150 tests, zero lint warnings.
- All three e2e tests pass, including the new head drag, which asserts the position mid-drag and after release, plus the time readout. The existing ruler-click flow still works (S3).

Acceptance S1-S9: met. S7 (clips under the line stay clickable) holds by construction: the line is `pointer-events-none`. It is not covered by a dedicated test.
