# src/app/

## Purpose
The app. For now only the window of the playback test (plan 13, §4.1).

## Contents
- `main.cpp`: starts the window; `--measure <video>` runs the measurements instead.
- `player_controller.hpp/.cpp`: what the controls bind to: open, play, seek, step, position.
- `Main.qml`: the window: picture, play button, scrub bar. Space plays, arrows step a frame, ⌘O opens.
- `measure.hpp/.cpp`: plays, seeks and scrubs, and prints the numbers as JSON.

## How it fits in
Built only with the CMake option `EDITOR_APP` (presets `app` and `app-release`). Uses `src/engine/`.

## Gotchas
- macOS stops drawing a window that is covered, so measuring keeps it on top and fails if nothing is drawn.
- While measuring, the sound is replaced with silence after its clicks are noted.
- The frame numbers and clicks exist only in the clips of `scripts/make_playback_clips.sh`. Other files give no `wrong_frames` and no sound offset.
- "Drawn" is the moment Qt hands the frame to macOS. The screen shows it up to about two refreshes later.
