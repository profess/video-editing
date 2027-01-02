# src/processing/

## Purpose
Makes files from originals that take too long to make while playing: a calm picture, one without noise or interlacing, more pictures for slow motion, only the voice (plan 29), the outline of the persons (plan 31). The document only says what is wanted (`Clip.processing`, the *recipe*); the files are a cache that can be deleted at any time.

## Contents
- `made_files.hpp/.cpp`: `MadeCache`: finds, makes, and deletes files. Their names are a hash of the original's content, the recipe, the range and the makers' versions.
- `needed_files.hpp/.cpp`: which files a document needs, and which of them are there.
- `picture_maker.hpp/.cpp`: reads the original through FFmpeg's filters and hands each picture from step to step.
- `picture_steps.hpp/.cpp`: what the steps hand on, cuts, and the tags that say how colours are stored.
- `camera_path.hpp/.cpp`: works out the calm path. Only numbers, tested on its own.
- `stabilise.hpp/.mm`: measures how the camera moves, with Vision, and draws each picture moved.
- `smooth_motion.hpp/.mm`: pictures in between, with VideoToolbox's `VTFrameProcessor` (macOS 15.4), and whether this Mac can.
- `voice.hpp/.cpp`: only the voice, with the audio unit `AUSoundIsolation`.
- `person.hpp/.mm`: the outline of the persons as a small grey video, with Vision. Tests give it a `PersonFinder` of their own.
- `picture_drawer.hpp/.mm`: draws a picture moved or in another pixel format, with Core Image, without changing colours.
- `made_writer.hpp/.cpp`: writes HEVC, H.264 and ALAC files with FFmpeg's libraries.

## How it fits in
May include `document` and `media`; `app` and `cli` use it. `src/app/background/maker` runs it. The engine and the export know only paths (`src/media/made_file.hpp`) and where a file begins; the export asks `src/document/made_needs` whether one is missing. `editor-cli make` makes one file by hand.

## Adding a recipe
A field in `Processing` (`document.hpp`), its text in `recipe_of`, its version in `versions()` of `made_files.cpp`, a step in `picture_maker.cpp` or `voice.cpp`, the field in `set_processing` and `copy_properties`, and its control in `ClipImprove.qml`.

## Gotchas
- **Raise a maker's version when its results change**, or old files stay in use.
- A made file has the original's times, moved by `starts_at_ms`. That is the time of its first picture, not the start of the range.
- `MadeCache::find` reads no media, because the window calls it. It knows nothing of an original until `learn` has read its ends, on a thread.
- Steps have one order: deinterlace, noise, stabilise, more pictures. Stabilising reads the range twice, with the same filters, so that the numbers of the pictures match.
- Pictures need the tags of `tag_colours` before they are drawn or encoded; HLG fails to encode without them.
- All pictures are enlarged by the same `1 + 0.25 · strength`, whatever the shaking is, so that the size doesn't jump where a stabilised clip is split.
- At both ends of a part the calm path meets the real one, so there is less to see there. The range has 2 s more on both sides for that.
- In `camera_path` lengths are parts of the picture's width and y goes up, as in Vision and Core Image.
- Frame rate conversion takes only half-float RGBA (`RGhA`). Its first session after a start of the Mac can take 15 s.
- The audio unit is late by its `latency` (56 ms). `make_sound` throws that away, so the length stays right to the sample. Both channels become the same.
- A file is written as `<name>.part`. `trim` deletes such leftovers after a day.
- **An outline belongs to one picture file.** If the clip has a made picture, the outline is found in that and made after it (`picture_of`), and `find_made` gives both or no outline. `find_in_originals` asks for the outline of the original, where that is shown instead.
- Every shot gets a new request and handler: Vision remembers earlier outlines, which would leave the old person in the first pictures after a cut.
- Vision gets 8 bits, also of HDR. Its outline has one size for landscape and one for upright pictures, and is stretched over the whole picture, whatever its shape.
- `.nobody` before the ending says that nobody is in any picture. Patterns can be taken for a person: `footage.mkv` of the tests is.
