# Capability roadmap

## Plan tracking

| Field | Value |
|---|---|
| kind | roadmap |
| status | draft |
| goldfish | not-applicable |
| reviewed_revision | not-recorded |
| review_evidence | Not applicable: living navigation/tracking document. |
| blocked_by | none |
| next_action | Select the next capability and link its numbered specification. |

The kinds of edits a full-featured editor supports (Premiere, Resolve, CapCut, Descript) that the agent **cannot do yet**. Shipped capabilities are removed from this list. This is a living list, not a spec: each item becomes a numbered plan in `plans/` when it is designed. Created 2026-11-12; shipped items removed 2026-11-13 and 2026-12-01 (plan 06: silences, fillers), and 2026-12-29 ([plan 10](10-editing-toolkit.md)). Remove an item when the plan that delivers it ships.

The full list, researched from the manuals of other editors, with the foundation each edit needs: [editing-catalog.md](editing-catalog.md).

**Legend:** 🟡 partly there (the missing part is described) · ⬜ missing · **†** the v2 document in [07-foundations.md](https://github.com/profess/video-editing/blob/web-final/plans/07-foundations.md) §3 has no place for it yet, so it needs a schema addition

**Order:** the foundations at the end of this file come first. Most features below depend on them.

## 1. Cutting and arranging (the timeline)
- ⬜ **Duplicate** a clip, **copy/paste**
- ⬜ **Replace** a clip's media, keeping its position and length
- ⬜ **Slip:** change which part of the source plays, keeping position and length
- ⬜ **Slide:** move a clip while the neighbors' edges adjust
- ⬜ **Roll:** move a cut point between two clips without changing total length
- ⬜ **Close all gaps** / remove gaps in a range
- ⬜ **Lift** a range (leave a gap); extract already exists as `remove_ranges`
- ⬜ **Freeze frame** (hold a frame for N seconds) †
- ⬜ **Markers and chapters** (named points the user or agent can refer to) †
- ⬜ **Group / link** clips so they move together †

## 2. Tracks and layering
- ⬜ **Blend modes** †

## 3. Framing and transform
- 🟡 Scale, position, rotation and fit exist. Missing: **crop, flip**, and moving a clip in the preview with the mouse
- ⬜ **Canvas / aspect ratio change** (16:9 → 9:16, 1:1), with fit, fill, or blurred background † (settings are fixed after creation)
- ⬜ **Auto-reframe:** keep the subject centered in vertical video
- ⬜ **Stabilization** † (needs media derived from the original)

## 4. Speed and time
- 🟡 A clip can have a constant speed. Missing: its **sound**, which is silent then (FFmpeg's `atempo` could keep the pitch)
- ⬜ **Speed ramps** (smooth speed changes within a clip) † (speed is constant in v2)
- ⬜ **Reverse** †
- ⬜ **Smooth slow motion** (frame interpolation)

## 5. Transitions
- 🟡 Dissolve, dips to black and white, and crossfades of sound on audio tracks exist, for one or all cuts. Missing: **wipes, slides, zoom/whip transitions**
- ⬜ **Audio crossfades** at the cuts of video tracks (removes clicks)

## 6. Audio
- ⬜ **Detach audio** from video, so it can be edited separately † (needs linking)
- ⬜ **J/L cuts:** audio starts before or continues after the video cut † (needs linking)
- 🟡 **Ducking:** volume keyframes can lower the music under speech. Missing: doing it automatically
- ⬜ **Loudness normalization** (consistent level across clips, platform targets)
- ⬜ **Noise reduction, voice enhancement, EQ** † (no audio effect chain in v2)
- ⬜ **Text-to-speech voice-over**, dubbing/translation

## 7. Text, captions and graphics
- 🟡 Titles exist (text, size, color, position preset, background box). Missing: everything below
- ⬜ **Captions from the transcript:** styled, burned in or exported as SRT; **word-by-word highlight** † (text items have no word timing)
- 🟡 **Text animation:** fades and growing exist. Missing: slide; **typewriter** †
- ⬜ **More styling:** fonts, stroke, shadow, free position, alignment
- ⬜ **Lower thirds** and title templates
- ⬜ **Stickers, emoji, shapes, arrows/callouts** † (no still-image or graphic layers)
- ⬜ **Logo / watermark** † (no still-image clips)
- ⬜ **Blur or pixelate a region** (faces, license plates, screens)
- ⬜ **Progress bar**, countdowns † (no generated layers)

## 8. Color and effects
- 🟡 Brightness, contrast, saturation, warmth and shake exist. Exposure, tint, highlights, shadows and vibrance are effects. Missing: **white balance with a picker, curves**
- ⬜ **LUTs**
- ⬜ **Match color** between clips
- ✅ **25 effects per clip in any order**: blur, sharpen, vignette, film grain, glow and more ([plan 21](completed/21-effect-list.md)). Missing: on a part of the picture or of the time, with keyframes ([plan 28](28-masks-and-tracking.md))
- ⬜ **Green screen** (chroma key); **background removal** † (needs media derived from the original)

## 9. Keyframes and animation
- 🟡 Opacity, scale, position and volume have keyframes with easing. Missing: **rotation, colours, shake; own curves**; moving and removing single keyframes in the window

## 10. Smart edits built on the footage index (agent-native)
- 🟡 Act on visual moments with `view_frames`: works for shots, weak for precise events
- ⬜ **Remove bad takes / repeated lines** (keep the last good take)
- 🟡 Highlights are found by loudness and motion. Missing: judging what happens in them; **shorten to N seconds** ("make a 30 s version")
- ⬜ **Hook first:** move the strongest line to the start
- ⬜ **Auto B-roll:** place library clips where the speech mentions them
- ⬜ **Auto chapters** and titles from topics
- ⬜ **Edit by transcript:** delete words or sentences as text
- ⬜ **Find a person or object** ("cut when the dog appears", "blur all faces")

## 11. What the agent can read, to check its work
- 🟡 Beats and the loudness of music. Missing: **levels of speech, faces/objects, scene search**
- ⬜ **"Look at my result":** frames of the *edited* timeline, with overlays, so the agent can verify an edit before finishing (not yet in any 07 phase)

## 12. Project and output
- 🟡 One export preset (MP4 H.264, set resolution and fps). Missing: everything below
- ⬜ **Change aspect/resolution/fps after creation** †
- ⬜ **Platform presets:** TikTok, Reels, Shorts, YouTube
- ⬜ **Export a range, audio only, a GIF, a thumbnail/poster frame, SRT captions** (the export has no range or format options)
- ⬜ **Versions:** save "the 30 s cut" and "the full cut" from one project †

## Foundations (do these first)
**Written for the web app**, which plan 18 removed. The Mac app has phase A: several tracks with sync-lock ripple, and one set of playback rules for preview and export. [Plan 10](10-editing-toolkit.md) built parts of phases B to E for it.

The original design is [07-foundations.md](https://github.com/profess/video-editing/blob/web-final/plans/07-foundations.md), phases 0 → A → B → C → D → E.
1. Done: **several tracks** with sync-lock ripple (phase A).
2. Done: **one set of drawing rules** for preview and export (phase A).
3. Done: **clip properties:** transform, opacity, volume, fades, speed (phase B; plan 10, M1).
4. Done: **keyframes** in source time (phase C; plan 10, M4).
5. Done: **transitions and looks** (phase D; plan 10, M3, without registries).
6. Done: **new analysis layers:** loudness, motion and beats (phase E; plan 10, M2). Faces are not planned yet.
7. **Open:** the † items above need schema room (linking, markers, still/graphic layers, reverse/variable speed, blend modes, solo, audio effects, general transitions, mutable settings) and a rule for **media derived from originals** (stabilized, denoised, background-removed). Decide them in the spec of the next phase.

## Open questions from the web app

Taken over by plan 18. The sources are plans of the web app.

| # | Decision | What the web app did | Alternatives | Source | Revisit when |
|---|---|---|---|---|---|
| B2 | Undo history retention | **Keep everything** | Cap to last N groups; prune old snapshots | 01 §16 | History tables grow noticeably |
| B3 | Forward references inside one edit group | **Not supported** (server creates ids; no referring to items created earlier in the same group) | Client-supplied temporary ids | 01 §5.3 | A frontend gesture needs "create then modify" atomically |
| B7 | Footage index re-analysis | **Manual only** (`POST /assets/{id}/analyze` with `force`); an analyzer `VERSION` bump does not re-run old assets. Since plan 10 (T8), projects get layers they don't have yet by themselves | Automatic re-analysis on version change; index retention limits | [03 §5](https://github.com/profess/video-editing/blob/web-final/plans/completed/03-sprint-3-footage-index.md#5-risks-and-open-points) | An analyzer improves enough that old indexes matter |
| D7 | Transcript UI | **None** (status badges only) | Read-only transcript/shot panel with click-to-seek; transcript-based editing | [03 §2](https://github.com/profess/video-editing/blob/web-final/plans/completed/03-sprint-3-footage-index.md#2-technical-plan) | After sprint 3, or when debugging the index needs it |
| D8 | Overwrite drop | **None** (every drop makes room; plan 04) | Modifier that replaces what is under the dropped clip (trims/removes overlapped clips) | [04 §6](https://github.com/profess/video-editing/blob/web-final/plans/completed/04-make-room-drag.md#6-decisions) | Users need to replace footage in place |
