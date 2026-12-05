# compositor/src/media/

## Purpose
Share demux and exact WebCodecs decoding between preview and export.

## Contents
- `demux.ts`: whole-file or faststart byte-range MP4 reads.
- `track.ts`: sample metadata, range-facing track interface, and keyframe selection.
- `reader.ts`: one stateful decoder per clip.
- `mp4box.d.ts`: declarations for the subset of MP4Box used here.
- `index.ts`: media-only workspace export.

## How it fits in
Consumers import `@editor/compositor/media`; pure scene and audio callers can import the base module alone.

## Gotchas
Samples are fed in MP4 decode order. A reader owns its decoded frames. Serialize requests and release a reader only after its consumers finish drawing.
