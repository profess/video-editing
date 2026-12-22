# src/engine/

## Purpose
Playback (plan 13, §2.4 and §4.1): decodes a file's pictures, plays its sound as the clock, and draws the picture that belongs to the moment. For now one file at a time.

## Contents
- `frame_times.hpp/.cpp`: time to frame number and back, at a file's nominal rate.
- `picture.hpp`: one decoded picture in memory the GPU reads directly, and how its colours are stored.
- `picture_store.hpp/.cpp`: decoded pictures around the playhead, and which one is closest to a time.
- `video_decoder.hpp/.cpp`: pictures in order from any key frame, with VideoToolbox or else FFmpeg's own decoders.
- `video_source.hpp/.cpp`: a decoder on a thread of its own that fills the store around the wanted time.
- `ring_buffer.hpp`: sound samples between two threads, without locks.
- `sound_output.hpp/.cpp`: plays the file's sound through Core Audio and says which time is heard.
- `player.hpp/.cpp`: play, pause, seek, and the picture for now.
- `colour.hpp/.cpp`: the matrix from stored values to colours.
- `video_item.hpp/.mm`, `shaders/`: the QML item that draws the picture with Metal, and `DrawnLog` for measuring.

## How it fits in
Everything but the video item is the library `playback`, without Qt, tested in `tests/playback_test.cpp`. The video item is part of the app. Uses `src/media/` to open files and decode sound.

## How a picture gets on the screen
The drawing thread asks `Player::current`. That takes the time from the sound, rounds it to a frame number, and asks the store for the closest picture. The same call tells the decoding thread what to decode next. While the exact picture is still missing, the closest one at hand is shown.

## Gotchas
- All times are µs from the start of the **file** (D-007).
- `Match::exact` means closest in the whole file. The store knows this only between pictures that were decoded one after the other, so always pass `previous_us` when it is known.
- `SoundOutput::fill` runs on the real-time audio thread: no locks, no memory allocation, no files.
- The clock never runs ahead of the sound handed over. If the mixer falls behind, playback waits.
- `VideoSource` keeps up to 64 pictures, about 750 MB of 4K at 8 bits and twice that at 10. More layers will need a shared limit (stage 3).
- A picture's GPU textures must outlive the frames in flight, so the last few are kept.
- `rhi/qrhi.h` counts as private in Qt: the Qt version is pinned (D-009).
