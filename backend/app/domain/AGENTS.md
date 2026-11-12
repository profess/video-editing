# app/domain/

## Purpose
The project document: plain, serializable data that is the single source of truth for a timeline (plan §2).

## Contents
- `types.py`: `Ms` (integer ms) and typed ids (`ProjectId`, `AssetId`, `ClipId`, `TextId`, `TrackId`, `JobId`); `new_uuid()`.
- `document.py`: `ProjectSettings` (fps 24-240, pixel-rate cap), `VideoClip`, `VideoTrack`, `TextStyle`, `TextItem`, `TextTrack`, `ProjectDocument` (accessors, `duration_ms`, `min_duration_ms`, `sort()`), `new_document()`, `AssetInfo`.
- `invariants.py`: `validate_document()` raises `InvariantViolation` (a bug guard, never a user error).
- `notation.py`: `format_timeline()` readable notation, e.g. `video: [c1 0s-10s a1@0s] [gap 10s-15s]`.
- `footage.py`: the footage index (plan 03 §4.1): `Silence`, `Word`, `Sentence`, `Shot`, per-layer data models, `LayerName` / `LayerStatus` / `LAYERS`, `FootageIndex` (one asset, source ms), and pure `map_to_timeline()` -> `TimelineFootage` (timeline ms, in timeline order, plus layers still pending).

## How it fits in
Everything else depends on this; it depends on nothing in `app`. mypy strict.

## Gotchas
- Index data is in **source** ms; only `map_to_timeline` converts it. A word belongs to a clip if its midpoint is inside the clip (never cut in half); silences and shots are clamped; touching silences across contiguous clips merge.
- Gaps are implicit (absolute `timeline_start_ms`); the notation shows them.
- Notation uses a plain hyphen between times (tests normalize en dashes).
- Document models extend `DocumentModel` (`json_schema_serialization_defaults_required=True`): fields with defaults are always present in responses, so the OpenAPI *response* schema marks them required and the generated frontend types have no spurious optionals. Request params models (in `operations/`) keep defaults optional.
- `ProjectSettings` raises a `ValueError` containing `settings_too_heavy` for the pixel-rate cap; the API maps that to the error code.
