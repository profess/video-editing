# src/footage/

## Purpose
The footage index: what is in each media file (silences, words, shots with captions, loudness, motion, beats), and where that lies on the timeline. Began as a port of the web app's.

## Contents
- `footage.hpp/.cpp`: the data of each layer, `Layer<Data>` with its status, `FootageIndex`, and `map_to_timeline`.
- `tokens.hpp/.cpp`: text as comparable words, which words are fillers, and which languages put spaces between words.
- `highlights.hpp/.cpp`: the best moments of a file by loudness and motion, with equal weight.
- `music.hpp/.cpp`: the beats of the timeline's music, and where it gets louder.
- `search.hpp/.cpp`: finds speech and shots in every file of the project, one file's footage in source times (plan 14 §4.2).
- `mix_loudness.hpp/.cpp`: how loud a part of a file and the whole timeline are, worked out from the loudness layer (plan 25 §4.6).
- `layer_state.hpp/.cpp`: how far a layer is, as the agent is told.
- `edit_issues.hpp/.cpp`: likely mistakes on a timeline (cut words, slivers, gaps, text or a fade out of music after the picture, blurred faces on a part that wasn't searched), and which of them an edit made (§4.3).
- `retakes.hpp/.cpp`: lines that were said more than once, and what to cut (§4.6). Only `editor-cli` uses it until a recording has passed the test in the plan.
- `frame_source.hpp`: `FrameSource`, the interface through which the agent gets frames. `src/media/` implements it.

## How it fits in
`src/analysis/` makes the index and `src/agent/` reads it. Depends on `src/document/` only.

## Gotchas
- A still has one shot that is longer than any clip of it (`kStillReachMs` on both sides), so its description counts for every part of a clip. What the agent is told has the natural 0-5000 instead.
- For `no_picture`, a still that isn't opaque (a logo) is no picture on a track above, and neither is a shape unless it is a plain rectangle over the whole canvas.
- The layers `loudness`, `motion`, `beats` and `faces` are `std::optional`: indexes stored before plan 10 lack them, and a plain `Layer` would make the whole index unreadable. Absent means never tried.
- A `Face` is one person as long as they stay in view, and ends at every cut of `FacesData::cuts` (real cuts, not the boundaries of `shots`). Ids count per file. `FootageIndex::faces_off` isn't about the file: the app sets it so that the agent can say why a layer is missing.
- **Captions here are descriptions of shots.** The spoken words on the picture are texts on the caption track (D-041), and nothing of them is in the index.
- The index holds **source** ms. Only `map_to_timeline` turns them into timeline ms. `search.hpp` stays with source ms on purpose: a file that isn't on the timeline has no other.
- Of a clip that runs backwards, or whose speed is under 25 or over 400 %, `map_to_timeline` gives only shots, no words or silences (`words_are_heard`). Otherwise their times follow the speed, also one that changes. With points the shots are sorted by when they are seen first. A muted clip keeps its words: the user may still mean what is said there.
- A layer that is still being made can have data: `available()` gives it, `ready()` only complete ones. `covered_ms` says how far a transcript goes.
- Window `i` of the loudness layer is about the 400 ms **around** `i · 100` ms. `mix_loudness` doesn't know effects, pan, ducking and the limiter.
- A silence only means below -35 dB. Quiet speech can lie inside one.
- A word belongs to a clip if its midpoint is inside. Its times are then limited to the clip, as `remove_ranges` rejects a time before 0 (DECISIONS 066).
- Unlike in the web app, captions are a layer of their own in the stored JSON; `map_to_timeline` joins them to the shots.
