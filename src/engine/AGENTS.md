# src/engine/

## Purpose
The engine (plan 13, §2.4): decodes pictures, plays sound as the clock, and draws what belongs to the moment: the whole project for the editor (`Preview`), or one file for the playback test (`Player`).

## Contents
- `preview.hpp/.cpp`: the project: shows a time or plays, and gives the layers to draw now.
- `preview_item.hpp/.cpp`: the QML item that shows a `Preview`.
- **`video/`**: decoding pictures.
  - `frame_times.hpp/.cpp`: time to frame number and back, at a file's nominal rate.
  - `picture.hpp`: one decoded picture in memory the GPU reads directly, and how its colours are stored.
  - `picture_store.hpp/.cpp`: decoded pictures around the playhead, and which one is closest to a time.
  - `made_picture.hpp/.cpp`: files that take the place of an original, and which time to ask them for (plan 29). The same for the outline of a person (plan 31).
  - `video_decoder.hpp/.cpp`: pictures in order from any key frame, with VideoToolbox or else FFmpeg's own decoders.
  - `video_source.hpp/.cpp`: a decoder on a thread of its own that fills the store around the wanted time.
  - `still_store.hpp/.cpp`: the pictures of stills, read on a thread of its own. Keeps those in use and the last four others, as one can take 64 MB.
  - `source_pool.hpp/.cpp`: the open files of a project, one decoder per clip, opened and closed on a thread.
- **`sound/`**: playing sound.
  - `ring_buffer.hpp`: sound samples between two threads, without locks.
  - `sound_output.hpp/.cpp`: plays the file's sound through Core Audio and says which time is heard.
  - `mixer.hpp/.cpp`: the project's sound, mixed from the audio plan ahead of time: clips, tracks, ducking, limiter.
  - `line_stretch.hpp/.cpp`: the sound of a clip with points, with its pitch kept: short overlapping pieces of the file (D-P27-3).
  - `sound_chain.hpp/.cpp`: the FFmpeg filters of a clip's sound effects and speed, as text, with how long they must run in.
  - `sound_filter.hpp/.cpp`: runs such filters over a `SoundSource`, from any sample on.
- **`drawing/`**: drawing with the GPU. `shaders/`: `video` for clips, `still` for pictures with their transparency, `shape` for shapes, `image` for texts and finished pictures, `effect` for all effects, `transition` for the transitions that mix two pictures.
  - `frame_drawer.hpp/.mm`: `FrameDrawer` draws a `PreviewFrame` with the GPU. Preview, playback test and export all use it.
  - `effect_chain.hpp/.cpp`: `EffectChain` draws a clip's effects, each from one picture into the next. Used only by `FrameDrawer`.
  - `gpu_values.hpp/.cpp`: loading shaders, and values for their blocks.
  - `text_painter.hpp/.cpp`: a text as a picture, with Qt. The table of fonts: the bundled one in `fonts/`, the others from macOS (D-042).
  - `offscreen.hpp/.mm`: draws frames without a window, for export and tests.
  - `colour.hpp/.cpp`: the matrix from stored values to colours.
- **`playback_test/`**: only for the playback test (plan 13 §4.1).
  - `player.hpp/.cpp`: one file: play, pause, seek, and the picture for now. Only for the playback test.
  - `video_item.hpp/.cpp`: the QML item of the playback test, and `DrawnLog` for measuring.
  - `measure_backwards.hpp/.cpp`: how many pictures come late backwards and in a loop (`editor --measure-backwards <video>`).

## How it fits in
The library `engine` has everything without Qt (`tests/engine_test.cpp`, `preview_test.cpp`); `drawing` adds the drawer, texts and `Offscreen` (`tests/drawing_test.cpp`); the two QML items are part of the app. What to show comes from `src/playback/`. Uses `src/media/` to open files and decode sound.

## How a picture gets on the screen
The drawing thread asks `Player::current`. That takes the time from the sound, rounds it to a frame number, and asks the store for the closest picture. The same call tells the decoding thread what to decode next. While the exact picture is still missing, the closest one at hand is shown.

## Effects
A clip with effects is drawn into a transparent work picture of the target's size at opacity 1, then each effect draws from one work picture into the next, and the last one is drawn over the canvas with the clip's opacity. A clip without effects and mask is drawn in one step. The clip's own mask is a pass before the effects, so a glow shines over the cut edge. The mask of an effect is applied in its last pass, which then needs the picture from before the effect. For a person the mask comes from the outline's brightness, binding 3 of `effect.frag`; without one a black pixel is bound.

**To add one:** a row in `src/document/effects.cpp`, its name in `EffectType` (`document.hpp`), a `case` in `effect.frag` (one that makes parts see-through also needs `transparent` in its row), a test in `tests/drawing_test.cpp`, the schema snapshot, and `evals/support/document.py`. Look at it with `EFFECT_PICTURES=<folder> EFFECT_SOURCE=<video> build/app/drawing_tests --gtest_filter='*AreAllVisible'`.

## Sound
One clip: reader, channels, speed, effects, volume with fades, pan. Then its track's volume, ducking and pan, the sum, the master volume, the limiter. The limiter is always on and changes nothing below full scale.

**To add a sound effect:** a row in `src/document/sound_effects.cpp`, its name in `SoundEffectType` (`document.hpp`), its filters in `sound_chain.cpp`, a test of what it does in `tests/sound_test.cpp`, the schema snapshot, and `evals/support/document.py`. Filters that give sound out late must have their delay **measured** with a burst and entered in the chain, as their documentation is not reliable about it: `AreNotLate` fails if more than 1 ms is left (it leaves out `pitch`, `echo`, `room` and `compress`, which change the shape of a burst).

## Transitions
Each side is drawn into a work picture with its effects, at opacity 1, and `transition.frag` mixes the two over the canvas, multiplying each by its clip's opacity. A side whose file is missing is transparent and doesn't hold up the frame.

**To add one:** a row in `src/document/transition_kinds.cpp`, its name in `TransitionType` (`document.hpp`), a `case` in `transition.frag` if it has a `code`, a test in `tests/drawing_test.cpp`, the schema snapshot, and `evals/support/document.py`.

## Gotchas
- After a jump a `SoundFilter` runs over the sound before the place first, so that it gives the same as playing from the start. `pitch`, `reduce_noise` and speeds only come close.
- FFmpeg reads and writes numbers by the system's language. `PlainNumbers` in `sound_filter.cpp` keeps the decimal point while filters are made; build numbers in chains with `sound_chain.cpp`'s own function.
- Ducking works in steps of 10 ms from the project's start, and after a jump from 1.5 s earlier. Otherwise it would depend on where playing began.
- `look.glsl` is what `video` and `still` do to a colour. `still` divides by the opacity first and multiplies by it at the end.
- `distance.glsl` has the distances to the edge of a rectangle and an ellipse, for shapes and masks.
- Shapes have no texture: `shape.frag` works out the distance to the edge of each pixel, and softens it over one pixel.
- A layer that is missing its picture keeps the whole frame from counting as exact; a still that can't be read says why in `Preview`'s problem.
- `FrameDrawer::prepare` records passes, so call it before the main pass begins.
- Each pass needs a uniform buffer of its own: a dynamic buffer holds one value per frame. What a pass reads must be in the update batch of that pass, not in that of the main pass.
- Colours in work pictures are multiplied by their opacity. An effect that compares neighbours (`sharpen`, `edges`) must divide by it first, or a small picture gets a line around it.
- Lengths in `effect.frag` are parts of the picture's height, so that preview and export look the same. A look at one pixel's distance doesn't.
- `Preview::current` and `ExactPictures::get` in `src/export/` each fill a `LayerPicture`, and both put two of them into a `TransitionPicture`. A new field must go into both.
- A frame can show one file twice, at two times, during a transition. The drawer keeps data per drawn picture, not per file.
- Painting a text is slow, so `FrameDrawer` keeps the images. Rotation, place, opacity and the movements `fade`, `pop` and `rise` are done by the GPU with the same image; a new word, letter or look is a new one. A field added to `TextStyle` must go into `same_paint` (`src/document/text_style`), or an old image is shown.
- A text is painted only where it can be seen. `area_needed` says when that is more than the canvas: turned, or moving.
- A text that grows is painted larger (`text_zoom`), so that it stays sharp.
- A clip with a speed needs pictures faster than real time: `ahead(speed)` in `preview.cpp` asks for them further ahead.
- Pictures may be turned and half transparent, so both pipelines blend. A picture that only covers is drawn the same way.
- All times are µs from the start of the **file** (D-007).
- **A made file begins at `starts_at_ms` of the original** and is upright. Ask it for `picture_time_us`, never `frame_time_us`. With smooth slow motion it has pictures between the original's frames, so the exact source time counts.
- If a made file can't be read, `Preview` and the mixer use the original. The export refuses instead.
- **A person needs a second decoder,** `<decoder of the picture>:person`, with the same rounds, direction and, backwards, as many pictures. It is asked for the time of the picture that is shown, never of the one that is wanted. Without the outline of that moment the last frame stays.
- Without an outline a clip that is cut out isn't drawn and an effect that is limited to a person is left out: the background that should be gone is never shown. Nor is an outline used with another picture than its own.
- `Match::exact` means closest in the whole file. The store knows this only between pictures that were decoded one after the other, so always pass `previous_us` when it is known.
- 4K leaves room for only 12 pictures per clip. While playing, the store must drop those already shown first (`trim(…, forward)`), or it drops what was just decoded and decodes it again.
- Backwards, files can only be decoded in steps that begin at a key frame: `want_before`. Such a clip keeps far more pictures (`pictures_backwards`), or most of the decoding is in vain.
- The rounds of a loop take turns with two decoders (`decoder_id`), so that the next one is ready at the jump. Both ids must count as in use, in `Preview` and in `src/export/`.
- `LineStretch` reads a place of the file again and again, and `SoundReader` seeks for each. So the mixer gives it whole seconds and keeps the last three.
- `SoundOutput::fill` runs on the real-time audio thread: no locks, no memory allocation, no files.
- The clock never runs ahead of the sound handed over. If the mixer falls behind, playback waits.
- A `VideoSource` of the playback test keeps up to 64 pictures, about 750 MB of 4K at 8 bits. The pool gives each clip a much smaller limit, because several are open at once.
- Outside a window, draw inside an autorelease pool (`Offscreen` does), or Metal's memory grows until the thread ends.
- Destroy no `QGuiApplication` in a static destructor: Qt crashes at exit. The tests never delete it.
- A picture's GPU textures must outlive the frames in flight, so the last few are kept.
- `rhi/qrhi.h` counts as private in Qt: the Qt version is pinned (D-009).
