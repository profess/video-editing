# app/render/

## Purpose

Supply the project snapshot and prepared media facts to the export renderer.

## Contents

- `payload.py`: list referenced assets and build the document, intermediate URLs, and output upload URL.
- `client.py`: start, poll, and cancel render requests and map renderer errors.

## How it fits in

The export API checks readiness before enqueueing. The job sends the payload, polls the renderer, and reports results.

## Gotchas

Include all used assets, even on hidden or muted tracks. The compositor applies output flags to the snapshot.
