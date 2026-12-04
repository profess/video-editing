# app/storage/

## Purpose
All reads and writes of media and outputs go through this interface (plan §4.4), so blob storage can replace local disk later.

## Contents
- `base.py`: `Storage` protocol and `validate_key()` (relative keys only, no `..`).
- `local.py`: `LocalStorage(root)`: chunked writes with a size limit, `local_path()`, `new_local_file()` (deleted on error), `move`, `delete`, `delete_prefix`, `free_bytes()` (sync; free-space guards), `response_path()`.

## How it fits in
Keys used: `tmp/<uuid>`, `media/{asset_id}/original.<ext>`, `media/{asset_id}/proxy.mp4`, `media/{asset_id}/intermediate.mp4`, `media/{asset_id}/intermediate.wav`, `exports/{job_id}.mp4`. MySQL stores keys, never paths.

## Gotchas
- `response_path()` exists only because `FileResponse` needs a path; an S3 implementation will need presigned URLs or streaming instead.
