# 07: Foundations (multi-track, clip properties, keyframes, one compositor, analysis layers)

## Plan tracking

| Field | Value |
|---|---|
| kind | master |
| status | implementing |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | No whole-plan review outcome recorded; review detailed phase specs separately. |
| blocked_by | Later phases need detailed specs and decisions. |
| next_action | Scope the next detailed phase after completed phase A. |

Status: **master plan; phase 0 done and passed** (2026-11-12, [results](results/headless-export-spike-2026-11-12.md)). Updated after a grill-me session the same day (decisions in §10). This file holds the architecture and the phase breakdown. **Each phase gets its own detailed spec** (`07-0-…`, `07a-…`, …) with a goldfish test before it is implemented. Rows marked *(rec.)* in §10 are recommendations the user has not confirmed. Feature list it serves: [capability-roadmap.md](../desktop/plans/capability-roadmap.md). Phase 0: [07-0-headless-export-spike.md](completed/07-0-headless-export-spike.md).

Read first: root [AGENTS.md](../AGENTS.md); [backend/AGENTS.md](../backend/AGENTS.md); [frontend/AGENTS.md](../frontend/AGENTS.md); `backend/app/domain/`, `operations/`, `render/`, `agent/`, `media/` AGENTS.md; `frontend/src/features/{preview,timeline,inspector}/AGENTS.md`.

## 1. Problem

Almost every remaining feature on the roadmap needs capabilities the current core doesn't have:
- **Document:** exactly one video track and one text track; clips have no properties beyond their source range; nothing can change over time.
- **Renderer:** `render/compiler.py` slices the timeline into segments and **concatenates** them with FFmpeg. It cannot layer clips, mix audio tracks, change speed, transition, or animate. Text is limited to what `drawtext` can draw.
- **Preview:** two `<video>` elements, swapped at cuts, with text as DOM overlays. It cannot composite, transform, or apply effects, and it is a second, separate implementation of what the export draws.
- **Analysis:** silences, transcript, shots and captions only. No beats, loudness, or faces.

The goal of this sprint is a core where **adding a feature means adding a registry entry (Python) plus one drawing implementation (TypeScript)**, never reshaping the document, the renderer, or the operations again, and where **the preview and the export cannot disagree**.

## 2. Principles (how this stays maintainable)

1. **One compositor.** A single TypeScript compositor draws every frame, live in the editor for the preview and in headless Chromium for exports. Every visual feature is implemented once, and preview/export parity holds by construction.
2. **Python owns the definitions.** The document schema and the registries for clip **properties**, **effects**, and **transitions** are Pydantic, the same way operations already are. They are the single source for validation, the agent's tool descriptions, and (through `/capabilities` and generated TypeScript types) the editor's inspector and the compositor's inputs.
3. **A contract test across languages.** CI fails if Python registers a property, effect or transition that the compositor cannot draw, or if the compositor implements a name Python doesn't register.
4. **Pure, tested scene building.** `sceneAt(doc, n, facts)` (output frame `n`, per-asset facts) in the compositor package is a pure function, with canonical case tables, from which every frame is drawn. The frame source (live `<video>` or exact WebCodecs) and the output (screen or encoder) plug in around it.
5. **Versioned document with pure migrations.** `schema_version: 2`, an `upgrade_v1_to_v2()` function, and an Alembic data migration for stored documents.
6. **Generic, registry-driven operations** instead of one operation per property, so the agent's tool list stays small as properties grow.
7. **Rules that must exist in both languages get one canonical table**, implemented row by row on both sides, as plan 04 did for make-room. Rendering semantics exist only in TypeScript, so this applies to timeline geometry: durations with speed, make-room, sync-lock ripple previews.

## 3. Entities: document v2

All times are integer ms. "Source ms" means a position inside the asset file.

```python
Easing = Literal["linear", "ease_in", "ease_out", "ease_in_out", "hold"]

class Keyframe(DocumentModel):
    at_ms: Ms              # clips: SOURCE ms (moves with the content); text: ms from the item's start
    value: float
    easing: Easing = "linear"   # interpolation from this keyframe to the next

class Animated(DocumentModel):
    keyframes: list[Keyframe]   # >= 1, strictly increasing at_ms

Animatable = float | Animated   # a constant, or keyframes

class Crop(DocumentModel):       # fractions of the source, each 0..0.49
    left: float = 0; top: float = 0; right: float = 0; bottom: float = 0

class Transform(DocumentModel):
    x: Animatable = 0.0          # center offset, fraction of canvas width (0 = centered)
    y: Animatable = 0.0          # fraction of canvas height
    scale: Animatable = 1.0      # 1 = the fitted size
    rotation: Animatable = 0.0   # degrees, clockwise
    crop: Crop = Crop()
    flip_h: bool = False; flip_v: bool = False

class Effect(DocumentModel):
    id: EffectId
    type: str                    # a registered effect name, e.g. "color_adjust", "blur"
    params: dict[str, Animatable | str | bool]   # validated by the effect registry
    enabled: bool = True

class MediaClip(DocumentModel):  # shared by video and audio clips
    id: ClipId; asset_id: AssetId
    timeline_start_ms: Ms; source_in_ms: Ms; source_out_ms: Ms
    speed: float = 1.0           # 0.1..16, constant. Timeline duration = round((out - in) / speed)
    volume: Animatable = 1.0     # 0..4 linear gain (1 = unchanged)
    fade_in_ms: Ms = 0; fade_out_ms: Ms = 0   # audio fades
    muted: bool = False
    effects: list[Effect] = []

class VideoClip(MediaClip):
    fit: Literal["contain", "cover", "stretch"] = "contain"   # source -> canvas before transform
    transform: Transform = Transform()
    opacity: Animatable = 1.0

class AudioClip(MediaClip): ...

class Transition(DocumentModel):
    id: TransitionId
    type: str                    # registered: "dissolve", "dip_to_black", ... (audio: "crossfade")
    out_clip_id: ClipId; in_clip_id: ClipId   # adjacent clips on the same track
    duration_ms: Ms              # centered on the cut; uses duration/2 of source handle on each side
    params: dict[str, Animatable | str | bool] = {}

class TrackBase(DocumentModel):
    id: TrackId; name: str
    locked: bool = False         # never edited or moved
    sync_lock: bool = True       # shifts with ripple edits made on other tracks

class VideoTrack(TrackBase):  kind: Literal["video"]; hidden: bool = False; muted: bool = False
                              clips: list[VideoClip]; transitions: list[Transition]
class AudioTrack(TrackBase):  kind: Literal["audio"]; muted: bool = False
                              clips: list[AudioClip]; transitions: list[Transition]
class TextItem(DocumentModel):   # today's TextItem plus a discriminator; gains opacity/transform in phase C
    kind: Literal["text"] = "text"
    ...

OverlayItem = Annotated[TextItem, Field(discriminator="kind")]   # later: shape, sticker, caption (G18)

class OverlayTrack(TrackBase): kind: Literal["overlay"]; hidden: bool = False
                               items: list[OverlayItem]

class ProjectDocument(DocumentModel):
    schema_version: Literal[2] = 2
    settings: ProjectSettings
    tracks: list[VideoTrack | AudioTrack | OverlayTrack]
```

**Invariants:**
- At least one video track. The **first video track is the main track**: operations that omit `track_id` act on it.
- Clips never overlap within a track. Transitions are the only sanctioned overlap, and it is computed, not stored.
- **Visual stacking is list order:** video and overlay tracks, bottom to top. Audio tracks are mixed and order doesn't matter.
- Transition clips must be adjacent on the same track and have enough source handle: `duration/2` beyond each edge, scaled by speed.

**Why keyframes use source time:** keyframes stay attached to the content when a clip is trimmed, split, moved, or sped up, so none of those operations need to touch keyframes. Text has no source, so its keyframes are relative to the item's start.

**Migration v1 → v2** (`domain/migrations.py`, pure):
- The v1 video track becomes video track "Main".
- The v1 text track becomes overlay track "Text", listed after it; each item gets `kind: "text"`.
- Every new field gets its default (`sync_lock = true`).
- An Alembic data migration rewrites `projects.document`, `project_history.document_before/after`, and export jobs' `input.document`.
- `ProjectDocument` refuses v1 after the migration.

### 3.1 Room to grow

**Additive-growth rule (G17):** a field added later whose default means "today's behavior" needs no migration and no `schema_version` bump: Pydantic fills the default when an older v2 document loads. So v2 reserves **no** fields early (root rule: no dead scaffolding). Only reshapes (a rename, a changed type or meaning, a new union member without a discriminator) need a version bump, and those are decided here, before phase A.

Where each roadmap gap goes (the † items in [capability-roadmap.md](../desktop/plans/capability-roadmap.md)):

| Gap | Decision | Shape | Lands |
|---|---|---|---|
| Stickers, shapes, logo, progress bar, word-highlight captions | **In v2 (reshape now):** the text track becomes an **overlay track** with a `kind` discriminator on items (G18) | New item kinds join `OverlayItem`; logos/stickers may instead be still-image clips (below) | Track change in A1; item kinds in their own plans |
| Still images (logo, sticker, freeze frame) | Later, additive | An image asset is a media asset of unbounded duration; a still clip is a `VideoClip` whose source range only sets its length. Freeze frame = a still derived from a frame (derived media) | Own plan |
| Linking (detach audio, J/L cuts, groups) | Later, additive (G19) | `link_id: LinkId \| None` on `MediaClip`; move/trim/split/delete apply to every clip with the same `link_id`; `detach_audio(clip_id)` | Phase B |
| Speed ramps | **Out of v2** (G20) | Later as a separate timeline→source time-remap curve, not animated `speed` (keeps duration geometry closed-form) | Own plan |
| Reverse | Later, additive | `reverse: bool = False` on `MediaClip` | Own plan |
| Pitch at speed ≠ 1 | Decided (G21) | Pitch preserved. Preview: `<video>.preservesPitch`. Export: audio time-stretched by FFmpeg as derived media | Phase B |
| Derived media (pitch-corrected audio, stabilization, denoise, background removal, freeze frames) | Decided (G21) | An asset layer keyed by `(asset_id, recipe, params hash)`, produced by a job (FFmpeg or a model), cached, regenerable; the frame source / audio plan reads the variant a clip's properties or effects require | First phase that needs it (B) |
| Audio effects (EQ, noise reduction, voice enhancement) | Later, additive (G22) | Each registered effect has a `domain` (`video` \| `audio`) in its registry entry; `audioPlan` gains an effect chain (WebAudio nodes, or derived media where WebAudio can't) | Phase D or own plan |
| Wipes, slides, zoom transitions | Decided before phase D (G23) | A transition module receives `progress`, the outgoing and incoming layers, and returns modified layers (opacity, transform, **clip path/mask**), not only opacity ramps | Phase D |
| Blend modes | Later, additive | `blend_mode` on `VideoClip`, a registered subset of canvas `globalCompositeOperation` | Phase B |
| Solo | Decided (G24) | Editor view state, **not** in the document (exports never solo) | Phase A5 UI |
| Change aspect/resolution/fps | Later, additive (an operation) | `update_project_settings`; transforms are canvas fractions so they survive | Phase B |
| Markers and chapters | Later, additive | `markers: list[Marker]` on the document (`id`, `at_ms`, `name`, `kind`) | Own plan |
| Versions ("the 30 s cut") | **Out of v2** | Later as project duplication or branches, not inside the document | Own plan |
| "Look at my result" | Decided (G25) | A read tool that renders timeline frames through the renderer | Phase B |
| Export range / audio only / GIF / thumbnail / SRT | Later, additive | Options in the renderer API's `output` object | Own plan |

## 4. Operations (new and changed)

All operations remain pure and registered (root AGENTS.md rule 2). The agent sees them through generated tools.

| Operation | Purpose |
|---|---|
| `add_track(kind, name?, index?, sync_lock?)`, `delete_track(track_id, force?)`, `update_track(track_id, name?, muted?, hidden?, locked?, sync_lock?)`, `move_track(track_id, index)` | Track management. Deleting the last video track is rejected. A non-empty track needs `force`. |
| `add_clip(..., track_id?)` | Video assets go on video tracks. An asset with audio placed on an audio track uses only its sound. |
| `move_clip(..., track_id?)` | Can move to another track of the same kind. `make_room` applies on the target track. |
| `set_clip_properties(clip_id, properties)` | Sets one or many registry properties at once, each a constant or `{keyframes: [...]}`, e.g. `{"transform.scale": 1.2, "opacity": {"keyframes": [...]}}`. Validated against the property registry (name, applies-to, range, animatable). |
| `add_effect(clip_id, type, params)` → id, `update_effect(effect_id, params?, enabled?)`, `remove_effect(effect_id)` | Effects stack in list order. |
| `add_transition(out_clip_id, in_clip_id, type, duration_ms, params?)` → id, `update_transition`, `remove_transition` | Rejected if the clips are not adjacent or the handles are too short. The error names the maximum possible duration, so the agent can retry. |
| Existing `split_clip`, `trim_clip`, `delete_clip`, `remove_ranges`, `move_clip` | Become track-aware. A split copies properties and effects to the right half (new effect ids from `ctx.new_id`), and a transition on the right edge moves to the right half. A delete removes the clip's transitions. Edits on a `locked` track are rejected. |
| **Ripple (sync-lock)** | A ripple edit on one track shifts items starting at or after the edit point on **every track with `sync_lock` on** (the edited track always moves). Tracks with `sync_lock` off, and locked tracks, never move. This generalizes the "simple sync-lock" (open decision B4). The agent creates music-bed tracks with `sync_lock: false`. |

**Registries (Python, the single source):**
- `domain/properties.py`: one `PropertySpec` per property: `name` (`"opacity"`, `"transform.scale"`, `"volume"`, `"speed"`, …), `applies_to`, `type`, `min`/`max`/`default`, `unit`, `animatable`, `description`.
- `app/effects/`: one module per effect: params model (Pydantic), metadata, description.
- `app/transitions/`: one module per transition, the same way.

`GET /capabilities` serves all three. `npm run gen:api` also writes `compositor/src/capabilities.json`, which the contract test (§2.3) checks the compositor's implementations against. *(Superseded by [07-a2](completed/07-a2-compositor-renderer.md) §2.7: a separate `npm run gen:capabilities -w @editor/compositor` writes it; `gen:api` only writes types.)*

## 5. Rendering: one compositor, two hosts

```
             ┌─────────────── compositor/ (shared TypeScript package) ───────────────┐
document ──▶ │ sceneAt(doc,n,facts) ─▶ layers ─▶ draw(layers,frames,ctx,W,H)  audioPlan │
             └───────────────────────────────────────────────────────────────────────┘
  editor (frontend/)    : FrameSource = <video> pool of proxies (playback) / WebCodecs (paused, scrub);
                          canvas on screen; WebAudio live mix
  renderer (renderer/)  : FrameSource = WebCodecs decoding intermediates, frame-exact;
                          OffscreenCanvas -> encoder; audio mixed offline; FFmpeg muxes/encodes the final MP4
```

**The compositor package (`compositor/`):**
- **`sceneAt(doc, n, facts)`** (pure): the visible layers at output frame `n`, bottom to top. Each layer has its clip, source time (speed and source-time keyframes applied), resolved fit, crop and transform, opacity, and effects. Transitions become opacity/gain ramps over the overlap (dissolve = incoming opacity 0→1; dip to black = both through 0; audio crossfade = two gain ramps). Text items are layers too.
- **`draw(layers, frames, ctx, W, H)`:** Canvas 2D: `setTransform` for transforms and crop, `globalAlpha` for opacity, and one module per registered effect (CSS `ctx.filter` functions or a small 2D or WebGL routine). Text is drawn with the bundled font.
- **`audioPlan(doc, facts)`** (pure): per clip, its source range, speed, start offset, and gain curve (volume × fades × mute × track mute; until phase B the gain is a constant 1). The editor plays it live with WebAudio; the renderer mixes it offline.
- **`FrameSource` interface:** `frame(layer) → drawable` (the layer carries its clip and source frame). The editor and the renderer provide different implementations; `draw` doesn't know which.

**Media per asset, made by FFmpeg on upload** (new analysis-style layers, alongside silences and transcript):
- **`proxy`:** shorter side at most 540 px (never upscaled), short keyframe interval (0.5 s), for the editor preview. This closes open decision D1. **Since [07-a4-0](completed/07-a4-0-preview-proxy-v2.md) (proxy v2)** it follows the intermediate's alignment contract (constant rate from 0, no B-frames), so proxy and intermediate share frame numbers.
- **`intermediate`:** full resolution, visually lossless, **browser-decodable**, for exports. Chosen in phase 0: **H.264 High, `libx264 -crf 12 -g 30 -bf 0 -pix_fmt yuv420p`, MP4 + faststart, video only, plus a PCM WAV audio sidecar** (48 kHz stereo).

Originals are never decoded in a browser. Exports read intermediates, never originals: a deliberate trade of storage and upload time for codec independence, the same idea as "optimized media" in pro editors. ProRes, DNxHD, HEVC and anything else FFmpeg reads all work.

**The renderer service (`renderer/`, new container):**
- Node + Playwright + headless Chromium.
- It serves a small **render page** bundled from the compositor package.
- HTTP API, called by the backend's export job:
  - `POST /renders {document, assets: {id: intermediate_url}, output: {upload_url}}` → `{render_id}`; *(superseded by [07-a2](completed/07-a2-compositor-renderer.md) §2.5: `assets` maps each id to its intermediate facts plus `video_url`/`audio_url`, and the page reads media through the renderer's same-origin proxy)*
  - `GET /renders/{id}` → status and progress.
- **Process:**
  1. The page demuxes intermediates (mp4box.js) and decodes them with WebCodecs, frame-exactly: forward from the last keyframe at or before the target, into a timestamp-matched buffer.
  2. It draws each output frame with the compositor and encodes it in-page with WebCodecs (H.264 High, high bitrate), streaming chunks to the Node process.
  3. Audio is mixed offline from `audioPlan` with `OfflineAudioContext`.
  4. One FFmpeg pass produces the final MP4: convert to TV range (`scale=in_range=pc:out_range=tv`), `libx264 -crf 18 -profile:v high`, BT.709 tags, AAC 192 kbps, `+faststart`. Canvas frames are full range, so a stream copy is not acceptable.
  5. Everything streams; nothing large is buffered on disk (phase 0 filled the disk with raw frames).
  5. The result is uploaded back through the backend.
- **Storage:** media is read through the backend's file endpoints and written through an upload endpoint, so the storage interface (root rule 5) still holds, and S3 later needs no renderer change.
- **Job flow:** the backend's export job creates the render, polls it, and records the output key. The job table and API stay as they are.
- **Scaling:** more renderer replicas; later, splitting an export into time segments rendered in parallel and concatenated.

**What happens to `backend/app/render/`:** the FFmpeg filter-graph compiler is retired when phase A's renderer ships. Its tests' media checks (frame colors at times, durations, codecs) move to renderer integration tests. The `run_ffmpeg` runner stays for proxies, intermediates and muxing.

## 6. Preview v2 (the editor host)

- **Playback:** the `FrameSource` is a pool of `<video>` elements playing **proxies**, one per active visual layer plus preloads for upcoming clips, with element reuse, caps and preload rules in [07-a4](completed/07-a4-compositor-preview.md) §6 D11. Drift handling: 07-a4 D10.
- **Paused and scrubbing:** the `FrameSource` switches to WebCodecs decoding of the v2 proxy, so the shown frame is exact (07-a4 V1).
- **Compositing is identical to the export** (same `sceneAt` and `draw`). When paused or scrubbing the frame is exact; during live playback, frame timing follows `<video>`, with the budgets in 07-a4 §5 (V4).
- **Audio:** a WebAudio graph per active clip (`MediaElementAudioSourceNode` on the pooled `<video>`, or `<audio>` for audio-only `.m4a` proxies → `GainNode` following the clip's gain from `audioPlan`) → master gain. The AudioContext clock drives playback. *(Updated 2026-12-04 after A2/A4.0; detail in [07-a4](completed/07-a4-compositor-preview.md).)*
- **Editor UI** (phase specs detail it):
  - N track rows with headers: name, mute, hide, lock, **sync-lock toggle**; an add-track menu.
  - Dragging clips between tracks (make-room per track).
  - An inspector generated from `/capabilities`.
  - Effect and transition lists; keyframe dots (phase C).

## 7. Repository layout (after phase A)

```
backend/            # FastAPI: document, operations, registries (Python owns definitions), jobs, analysis,
                    #   FFmpeg for probe/proxy/intermediate/mux
compositor/         # NEW shared TS package: sceneAt, draw, audioPlan, effect/transition modules,
                    #   FrameSource interface, capabilities.json (generated) + contract test
frontend/           # editor app; imports compositor/ (editor FrameSource, WebAudio, UI)
renderer/           # NEW service: Node + Playwright + Chromium; render page (bundles compositor/),
                    #   HTTP API, WebCodecs FrameSource, encoder, offline audio, FFmpeg mux
plans/
package.json        # NEW npm workspaces root: ["compositor", "frontend", "renderer"]
docker-compose.yml  # + renderer service
```

Each new directory gets its AGENTS.md and CLAUDE.md shim when it is created. The frontend container's `npm ci` moves to the workspace root. The root AGENTS.md stack table gains the renderer service: a reason recorded here, as the root rule requires.

## 8. Analysis layers (phase E)

These are added to the plan 03 framework: new `LayerName`s, analyzers in `media/analysis/`, and perception tools.

| Layer | How | Agent tool |
|---|---|---|
| `loudness` | FFmpeg `ebur128` → integrated LUFS + short-term loudness per 100 ms | `get_loudness(start, end)`, used by a `normalize_loudness` operation (sets clip volumes to a target LUFS) |
| `beats` | Onset/beat tracking (`aubio` or `librosa`, chosen by a spike: accuracy on 3 music clips, image size, CPU time) → beat times + tempo | `get_beats(start, end)` → "cut to the beat" |
| `faces` | Face detection on frames sampled at 2 fps (MediaPipe or OpenCV DNN, CPU) → boxes per sample | `find_faces(start, end)` → auto-reframe, "blur faces" |

Objects ("the dog") stay with captions plus `view_frames` until a detector earns its weight. Later, `view_frames` can render the **edited** timeline through the renderer ("look at my result"), so the agent checks its own work with overlays and effects included.

## 9. Phases

Each phase ships something usable and gets its own spec.

| Phase | Scope | Ships |
|---|---|---|
| **0. Headless export spike** | [07-0-headless-export-spike.md](completed/07-0-headless-export-spike.md): prove frame-exact, A/V-synced export from headless Chromium on ARM Linux in Docker; choose the Chromium build, intermediate codec, encode path, and audio path. Correctness is the only gate; speed is measured. | Go/no-go + the technical choices, in `plans/results/` |
| **A. Multi-track + one compositor** (split into A1–A5, [07-execution.md](07-execution.md)) | Document v2 + migration; track ops with `sync_lock`; track-aware existing ops; `/capabilities` skeleton + contract test; `proxy` and `intermediate` layers; `compositor/` with plain layers (no properties yet), text, and audio plan; editor preview on the compositor; `renderer/` service and the export job using it; retire `render/compiler.py`; timeline with N tracks; agent tools and eval cases ("put the b-roll over 0:05-0:10", "add music under everything") | B-roll on upper tracks, music and voice-over tracks; export = preview |
| **B. Clip properties** | Property registry; `set_clip_properties`; transform, crop, fit, opacity, volume, fades, speed in `sceneAt` / `audioPlan`; generated inspector; agent eval cases (PiP, zoom, half speed, music at 30 %) | PiP, static punch-in, volume, audio fades, speed |
| **C. Keyframes** | `Animated` values; source-time evaluation in the compositor (canonical cases); keyframe UI basics; text item opacity/transform | Ken Burns, animated zoom, volume automation |
| **D. Effects and transitions** | Effect and transition registries; first effects `color_adjust` (brightness/contrast/saturation), `blur`, `grayscale`; first transitions `dissolve`, `dip_to_black`, audio `crossfade`; agent eval case 10 ("Add a crossfade") flips to supported | Looks, dissolves, clean audio cuts |
| **E. Analysis layers** | `loudness` + `normalize_loudness`, `beats`, `faces` | Consistent levels, cut to beat, face-aware framing |

**Order rule:** the export must always render everything the document can hold. A property or effect lands **in the same phase** in the Python registry, the compositor, and the agent, or not at all. The contract test enforces it.

## 10. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| G1 | Foundations before more features; no fixed deadline, all phases done properly | Yes | user |
| G2 | Keyframe time base | Source ms for clips (moves with content), item-relative for text | *(rec.)* |
| G3 | Generic `set_clip_properties` over per-property operations | Yes, registry-validated | *(rec.)* |
| G4 | Ripple across tracks | Per-track `sync_lock` (default on); locked tracks never move; the agent turns it off for music beds | user |
| G5 | Visual stacking | Track list order, video and text interleaved | *(rec.)* |
| G6 | Transitions | Centered on the cut, consume source handles, become opacity/gain ramps in `sceneAt` | *(rec.)* |
| G7 | Compositor | **One TypeScript compositor** for preview and export (headless Chromium); replaces the FFmpeg filter-graph renderer | user |
| G8 | Export media | Exports read **full-quality browser-decodable intermediates** made on upload, never originals. Phase 0 chose H.264 CRF 12 (GOP 30, no B-frames) + a PCM WAV sidecar | user |
| G9 | Where exports run | A separate **`renderer` service** (Node + Playwright + Chromium); shared `compositor/` package via npm workspaces | user |
| G10 | Where definitions live | **Python** registries (properties, effects, transitions) → `/capabilities` + generated TS types; TypeScript implements drawing; contract test both ways | user |
| G11 | Phase 0 gate | **Correctness only** (frame-exact, A/V sync, gain, decodability on ARM Linux); speed measured, not gating. **Passed 2026-11-12**: 5 combinations passed C1-C6; the chosen one renders the 60 s test at 2.2× real time on linux/arm64 | user |
| G11b | Phase 0 combination | Playwright's Chromium; H.264 intermediates; in-page WebCodecs H.264 + one FFmpeg range-conversion/encode pass; `OfflineAudioContext` audio; page-to-Node binary POSTs | user |
| G12 | Fallback if phase 0 fails (**not needed: phase 0 passed**) | By cause ([07-0 §7](completed/07-0-headless-export-spike.md#7-if-it-fails)): ARM-only failure → renderer workers on linux/amd64; decode failure → FFmpeg-decoded frames fed to the page; fundamental failure → TS compositor for the preview + an FFmpeg filter-graph export from a render IR (accepting the parity risk) | *(rec., unconfirmed)* |
| G13 | Preview frame sources | `<video>` proxies during playback (≤ 1 frame timing difference); WebCodecs when paused or scrubbing (exact) | *(rec.)* |
| G14 | Proxies | Shorter side ≤ 540 px, 0.5 s keyframe interval, built in phase A; closes D1. Aligned with the intermediate since 07-a4-0 (user, 2026-12-04) | *(rec.)* |
| G15 | Document migration | Schema v2, pure upgrade function, Alembic data migration of stored JSON (projects, history, export jobs) | *(rec.)* |
| G16 | Phase order | 0 → A → B → C → D → E; phase A split into A1–A5 ([07-execution.md](07-execution.md)) | user (2026-11-13) |
| G17 | Additive-growth rule | Fields with "today's behavior" defaults need no migration; v2 reserves nothing early; only reshapes are decided up front (§3.1) | user (2026-11-13) |
| G18 | Text track | Generalized to an **overlay track** whose items carry `kind` (only `"text"` in A1) | user (2026-11-13) |
| G19 | Linked clips | `link_id` on `MediaClip`, link-aware operations and `detach_audio`, in **phase B** | user (2026-11-13) |
| G20 | Speed ramps | **Out of v2**; later as a time-remap curve, not animated `speed` | user (2026-11-13) |
| G21 | Pitch and derived media | Pitch preserved at speed ≠ 1; derived media layer keyed by asset + recipe + params | *(rec.)* |
| G22 | Audio effects | Effect registry entries carry a `domain`; `audioPlan` gains an effect chain | *(rec.)* |
| G23 | Transition interface | Modules return modified layers including clip path/mask, not just opacity | *(rec.)* |
| G24 | Solo | Editor view state, not stored in the document | *(rec.)* |
| G25 | "Look at my result" | A timeline-frame read tool through the renderer, phase B | *(rec.)* |

## 11. Risks

| Risk | Mitigation |
|---|---|
| ~~H.264 or AAC not decodable in headless Chromium on ARM Linux~~ | Resolved by phase 0: H.264, VP9 and AV1 all decode; H.264 intermediates chosen. |
| Real footage is much slower and larger than the synthetic phase 0 fixtures | Re-measure render speed, intermediate size and memory with real footage at the start of phase A, before setting render timeouts and storage expectations. |
| A render fills the disk (happened in phase 0 with raw frames) | The renderer streams into FFmpeg, caps temp usage, and checks free space before starting. |
| Exports slower than native FFmpeg | Measured in phase 0, not gating (G11); parallel segment rendering across renderer replicas. |
| Storage and upload time from intermediates | Measured in phase 0; intermediates are regenerable from originals, so they can be evicted and rebuilt later. |
| One more service to run and keep compatible | A small, spec'd HTTP contract with integration tests; the backend owns jobs and storage; the renderer is stateless. |
| Non-determinism (decoder or timing differences between runs) | Phase 0 checks frame exactness with a frame-index barcode; the renderer never uses wall-clock timing, only decoded timestamps. |
| Migrating stored documents corrupts history | Pure, table-tested `upgrade_v1_to_v2`; the Alembic migration runs in a transaction; a downgrade restores v1 by dropping new fields (lossy only for v2-only content). |
| Many simultaneous decodes in the editor | Proxies (G14); a cap on simultaneously decoded layers, beyond which a layer shows a placeholder and a warning (there are no poster frames; 07-a4 D11). |
| The agent's tool list and prompt grow too large | Generic registry-driven operations (G3); property and effect docs generated compactly; eval cases per phase. |
| Breaking sprint 1-6 behavior | Every existing test and eval must pass after the migration; the main track keeps today's semantics when `track_id` is omitted. |
