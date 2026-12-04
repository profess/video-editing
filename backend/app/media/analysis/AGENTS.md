# app/media/analysis/

## Purpose
The footage index analyzers: one module per layer, each turning an asset file into index data in **source** ms (plan 03 §4.3).

## Contents
- `base.py`: `AnalysisAsset` (id, local path, duration, has_audio), `LayerOutcome` (`ready` with data, or `skipped` with a reason), `AnalysisError` (user-visible message), `seconds_to_ms`.
- `silences.py`: FFmpeg `silencedetect` (-35 dB, ≥ 500 ms); pure `silence_args` / `parse_silences`. Skipped without audio.
- `transcript.py`: `Transcriber` protocol and `WhisperTranscriber` (faster-whisper `small`, CPU int8, word timestamps, VAD, `initial_prompt=INITIAL_PROMPT` written with disfluencies so fillers are kept; `VERSION` 2; loaded once per process, runs in a worker thread); pure `audio_args` / `to_transcript` / `read_wav`. Skipped without audio.
- `shots.py`: FFmpeg `scdet` (threshold 10); pure `scene_args` / `parse_cuts` / `build_shots` (merge shots < 1 s, split shots > 10 s evenly; contiguous over the asset).
- `captions.py`: one sentence per shot from the vision model: 4 frames (1/8, 3/8, 5/8, 7/8 of the shot) sent as images in one message; at most `caption_concurrency` at once and `caption_max_shots` per asset; pure `sample_times` / `caption_messages` / `clean_caption`.
- Each module has a `VERSION` constant stored with its layer's data.

## How it fits in
`jobs/handlers.run_analyze_job` runs the layers in order (silences, transcript, shots, captions) and stores results through `services/analysis.py`. `scripts/eval_footage.py` runs them directly. Pure parts are tested in `tests/unit/test_analysis_parsers.py`, real FFmpeg in `tests/media/test_analysis_end_to_end.py`.

## Gotchas
- `scdet` and `silencedetect` log at info level to stderr; the parsers read stderr, so keep `-nostats` and don't lower the log level in their args.
- Whisper gets **samples** (`read_wav`), not a path: faster-whisper's own decoder uses PyAV, whose API changed (`metadata_errors` was removed in PyAV 19) and broke transcription.
- Whisper word timings around fillers ("um") often start early, absorbing the pause before them.
- Whisper drops or respells fillers ("Uh" -> "Ah") unless prompted with disfluent text; transcripts made before `VERSION` 2 lack them until re-analyzed (`POST /assets/{id}/analyze {"layers": ["transcript"]}`; version bumps never re-run old assets, open decision B7).
- `captions.py` imports `LLMClient` from `app.agent.llm` (a self-contained module); it never imports the agent loop.
- A single shot failing to caption gives `None` for that shot; the layer fails only if every shot fails.
