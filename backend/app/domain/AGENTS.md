# app/domain/

## Purpose
The project document: plain, serializable data that is the single source of truth for a timeline (plan §2).

## Contents
- `types.py`: `Ms` (integer ms) and typed ids (`ProjectId`, `AssetId`, `ClipId`, `TextId`, `TrackId`, `JobId`); `new_uuid()`.
- `document.py`: schema v2 (plans/07-a1): `ProjectSettings` (fps 24-240, pixel-rate cap), `TrackBase` (`name`, `locked`, `sync_lock`), `VideoClip`, `VideoTrack`, `TextStyle`, `TextItem` (`kind: "text"`), `OverlayTrack`, `ProjectDocument` (accessors `main_track`, `video_tracks`, `overlay_tracks`, `default_overlay_track`, `track()`, `clip_track()`, `text_track_of()`; `duration_ms` over all tracks; `min_duration_ms`; `sort()` per track), `new_document()`, `AssetInfo`.
- `migrations.py`: pure `upgrade_v1_to_v2`, `downgrade_v2_to_v1` (lossy), `upgrade_document` on raw JSON; used only by Alembic 0003.
- `invariants.py`: `validate_document()` raises `InvariantViolation` (a bug guard, never a user error): at least one video track, unique ids across the whole document, per-track clip/text rules.
- `notation.py`: `format_track()`; `format_timeline()` = one line per track labeled with its id, e.g. `video: [c1 0s-10s a1@0s] [gap 10s-15s]`; `format_video()` / `format_text()` = main / default overlay track.
- `footage.py`: the footage index (plan 03 §4.1): `Silence`, `Word`, `Sentence`, `Shot`, per-layer data models, `LayerName` / `LayerStatus` / `LAYERS`, `FootageIndex` (one asset, source ms), and pure `map_to_timeline()` -> `TimelineFootage` (timeline ms, in timeline order, plus layers still pending).

- `media.py`: derived media (plan 07-a3): `MediaLayerName`, `MEDIA_LAYERS` (run order proxy, intermediate), `MediaStatus`, `ProxyData`, `IntermediateData` (keys, size, the intermediate's own rate and frame count).

## How it fits in
Everything else depends on this; it depends on nothing in `app`. mypy strict.

## Gotchas
- **Track list order is the visual stacking order**, bottom to top. The **main track** is the first video track (so `move_track` / `delete_track` can change it); the **default overlay track** is the last overlay track. Operations that omit `track_id` use these.
- **Additive-growth rule (07 G17):** a new field whose default means "today's behavior" needs no migration and no `schema_version` bump. Only reshapes need a new version + a pure function in `migrations.py` + an Alembic data migration. Don't add fields before something renders/uses them.
- `ProjectDocument` refuses any `schema_version` other than 2; stored data was rewritten by Alembic 0003.
- Overlay items are a plain `list[TextItem]` today; when a second item kind lands, make it a union discriminated by `kind` (already stored on every item).
- Index data is in **source** ms; only `map_to_timeline` converts it. A word belongs to a clip if its midpoint is inside the clip (never cut in half); silences and shots are clamped; touching silences across contiguous clips merge.
- Gaps are implicit (absolute `timeline_start_ms`); the notation shows them.
- Notation uses a plain hyphen between times (tests normalize en dashes).
- Document models extend `DocumentModel` (`json_schema_serialization_defaults_required=True`): fields with defaults are always present in responses, so the OpenAPI *response* schema marks them required and the generated frontend types have no spurious optionals. Request params models (in `operations/`) keep defaults optional.
- `ProjectSettings` raises a `ValueError` containing `settings_too_heavy` for the pixel-rate cap; the API maps that to the error code.
