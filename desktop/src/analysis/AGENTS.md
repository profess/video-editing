# src/analysis/

## Purpose
Makes the footage index of a media file (plan 12, D10 step 5). Port of `backend/app/media/analysis/`.

## Contents
- `analyze.hpp/.cpp`: `analyze` makes the layers that are not ready yet, one after the other; `has_work` says whether there are any.
- `silences.hpp/.cpp`: pauses, with FFmpeg's `silencedetect`.
- `shots.hpp/.cpp`: cuts, with FFmpeg's `scdet`, and shots of 1 to 10 s made from them.
- `transcript.hpp/.cpp`: speech with word times, with whisper.cpp (D-006).
- `captions.hpp/.cpp`: one sentence per shot, from the vision model.

## How it fits in
Reads files through `src/media/`, asks the vision model through `LlmClient` (`src/model/`), and returns `FootageLayers` for the agent.

## Models
The transcript needs two files, which are not in the repository: Whisper "small" and the Silero voice detector, both in whisper.cpp's format. `.env.example` says where to get them. The app downloads them. Without them the transcript stays `pending`, as captions do without a model key.

## Gotchas
- `analyze` blocks for a while. Call it off the UI thread. A `StopFlag` ends it with `Stopped`; speech recognition only looks at it every half minute of sound.
- Raise a layer's `k…Version` when its results change, so stored layers can be made again.
- Whisper's ordinary token times are up to a second off. The transcript uses its alignment data (`t_dtw`) instead, which gives the **end** of each token. The start of a word after a pause is therefore an estimate (`shorten_after_pauses`), which `correct_word_starts` then replaces by the end of the silence before the word, if one was found.
- The first prompt given to Whisper is full of hesitations; without it Whisper leaves fillers out.
- Without the voice detector Whisper invents text in long silences.
- Free the Whisper context before the program ends (`Transcriber` does), or Metal crashes at exit.
