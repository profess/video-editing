# src/analysis/

## Purpose
Makes the footage index of a media file (plan 12, D10 step 5). Began as a port of the web app's.

## Contents
- `analyze.hpp/.cpp`: `analyze` makes the layers that are not ready yet, in two lanes: silences and transcript, and next to them loudness, beats, shots, motion, faces and captions. `on_change` gets every state worth saving; `has_work` says whether there are any.
- `silences.hpp/.cpp`: pauses, with FFmpeg's `silencedetect`.
- `shots.hpp/.cpp`: cuts, with FFmpeg's `scdet`, and shots of 1 to 10 s made from them. Compares the key pictures first and reads every picture only where they differ.
- `loudness.hpp/.cpp`: how loud each 100 ms is, with FFmpeg's `ebur128`.
- `motion.hpp/.cpp`: how much moves in each 100 ms, with `scdet`, without the jump at a hard cut.
- `faces.hpp/.mm`: faces with Apple's Vision, 5 pictures per second. `join_faces.cpp`: which boxes are the same person; pure.
- `beats.hpp/.cpp`: tempo and beats of music, by the method of Ellis (D-030). Only for files without video.
- `sound_parts.hpp/.cpp`: a file's sound in parts of about a minute, cut at the quietest point.
- `transcript.hpp/.cpp`: speech with word times, with whisper.cpp (D-006).
- `captions.hpp/.cpp`: descriptions, not the spoken words on the picture: one sentence per shot, from the vision model, for all shots, spread over the file first.

## How it fits in
Reads files through `src/media/`, asks the vision model through `LlmClient` (`src/model/`), and returns `FootageLayers` for the agent.

## Models
The transcript needs two files, which are not in the repository: Whisper "small" and the Silero voice detector, both in whisper.cpp's format. `.env.example` says where to get them. The app downloads them. Without them the transcript stays `pending`, as captions do without a model key.

## Gotchas
- A still gets one endless shot and its description, and nothing else (`describe_still`).
- After a change to `beats`, run `evals/compare_beats.py` on the two songs (plan 10 §4.2). It has to pass.
- Loudness needs `aresample` before `ebur128`: without it, a hole in the sound shifts everything after it.
- `analyze` blocks for a while. Call it off the UI thread. A `StopFlag` ends it with `Stopped`; speech recognition only looks at it every half minute of sound. What was finished before that went to `on_change`, and the next call goes on from there.
- Faces need `round=up` in `kFacePictures`: otherwise FFmpeg gives a picture that is later than its time, and the blur runs ahead of the face.
- Nearly all the time for faces is decoding, not Vision (plans/results/28).
- Raise a layer's `k…Version` when its results change, so stored layers can be made again.
- Whisper's ordinary token times are up to a second off. The transcript uses its alignment data (`t_dtw`) instead, which gives the **end** of each token. The start of a word after a pause is therefore an estimate (`shorten_after_pauses`), which `correct_word_starts` then replaces by the end of the silence before the word, if one was found.
- The first prompt given to Whisper is full of hesitations; without it Whisper leaves fillers out.
- Without the voice detector Whisper invents text in long silences.
- The language is only fixed after a part with 10 s of speech. A short "OK" at the start would decide it for the whole file.
- `scdet` compares differences, so its first pictures after a jump mean nothing: a stretch is read from one keyframe earlier (`Stretch::read_from_ms`).
- `on_thread` runs at the start of each thread made here. macOS doesn't pass a thread's priority on to those it starts.
- `on_heard` is for display only: its text is not corrected yet and never stored.
- Free the Whisper context before the program ends (`Transcriber` does), or Metal crashes at exit.
