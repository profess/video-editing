# 26: Export options, formats and caption files

Stage F of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | changes-needed |
| reviewed_revision | git blob `a78ac09631790b1ebbd43083a5b131547375feae` (before the changes from the review) |
| review_evidence | [Round 1](critiques/26-export-options-goldfish-round-1.md), 2026-12-30: changes needed. All findings are worked in; [round 2](critiques/26-export-options-goldfish-round-2.md), 2027-01-01: changes needed, nothing blocking. All 13 findings are worked in, with the resolutions it recommends; not reviewed again. |
| blocked_by | Nothing. The user asked to build the plan on 2027-01-01 without confirming the proposals of §6 one by one. |
| validation | Built 2027-01-02; [results](results/26-export-options.md). Checks by hand in QuickTime, a browser and another editor are open. |
| next_action | The user confirms §6 and §7 and plays one file of each format; then move to `completed/` |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/export`, `src/media`, `src/app`, `tests` and `tests/cases`; also [the measurements of export quality](results/13-stage5-export.md). All paths are from the repo root.

## 1. Problem

The export makes one thing: an MP4 with H.264 in the project's size, of the whole project. The size is chosen when the project is made and can't be changed, so a wide video can't become a vertical one.

**Done when**

- the export dialog offers H.264, HEVC and ProRes, a smaller or larger size, three qualities, a range, only the sound, one picture, or a GIF (OUT-5 without AV1, 6, 7, 8 without MP3 and stems, 9, 10 without WebP);
- captions can be saved as SRT or VTT, or put into the MP4 as a track that players can switch on (CAP-9 without TTML, CAP-10), and SRT and VTT files can be read;
- the size of a project can be changed at any time, by the user and the agent, and a vertical copy takes one command (OUT-3 without the frame rate, OUT-4).

**Not included:** changing the frame rate of a project, transparency (OUT-11), chapters (OUT-12, needs markers), a queue (OUT-13), uploading (OUT-14), exchange formats (OUT-15), packaging a project (OUT-16), broadcast formats (OUT-18, CAP-11), exporting by the agent, versions inside one project.

## 2. Technical plan

1. **`ExportRequest` gets `ExportOptions`.** They aren't part of the document. The app remembers the last ones in its settings.
2. **`write_movie` becomes a loop over frames with exchangeable writers.** The same frames and the same mixer feed the movie, the GIF or the single picture.
3. **Another output size only changes the drawing target.** `FrameDrawer` already fills any target with the project's canvas.
4. **A new operation, `resize_project`,** changes width and height. Places are percentages and stay right.
5. **Caption files are plain text** made by pure functions from an overlay track.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Convert the finished MP4 with a second pass | Loses quality twice |
| MP3 | There is no MP3 encoder in our LGPL build. AAC plays everywhere. |
| AV1 | No encoder in the build, and Macs have none in hardware |
| Several canvases in one project | Needs nested timelines. A copy of the project is simple and honest. |
| Follow the subject when a video becomes vertical | [Plan 28](28-masks-and-tracking.md) |
| `prores_ks` for ProRes | Works, but took 1.7 s where `prores_videotoolbox` took 0.6 s (120 frames of 1080p, 2026-12-30) |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 1 | Options, sizes, range, formats (§4.1, §4.2) |
| 2 | Sound only, picture, GIF, caption files, the dialog (§4.3 to §4.5) |
| 3 | `resize_project`, vertical copy (§4.6) |
| 4 | Reading caption files (§4.7), after plan 23 |
| 5 | Documents (§4.9) |

### 4.1 Options

New `src/export/export_options.hpp`:

```cpp
struct ExportOptions {
  enum class Kind { movie, sound, picture, gif };
  enum class Codec { h264, hevc, prores };
  enum class Quality { small, normal, high };
  enum class SoundFormat { m4a, wav };
  enum class Captions { none, srt, vtt, in_file };
  Kind kind = Kind::movie;
  Codec codec = Codec::h264;
  Quality quality = Quality::normal;
  /// Of the shorter side in pixels; 0: as the project.
  int short_side = 0;
  /// Timeline ms, end exclusive; absent: everything. For a picture only the start counts.
  std::optional<std::pair<Ms, Ms>> range;
  SoundFormat sound = SoundFormat::m4a;
  Captions captions = Captions::none;
  std::string caption_track;        // id of an overlay track
  bool hide_caption_track = false;  // leave it out of the picture
};
struct Size { int width = 0; int height = 0; };
/// Same shape, both sides even, at least 16.
Size output_size(const ProjectSettings&, int short_side);
/// "mp4", "mov", "m4a", "wav", "png" or "gif".
std::string extension_of(const ExportOptions&);
/// Throws std::runtime_error with a reason for the user.
void check_options(const ExportOptions&, const ProjectDocument&);
```

The defaults are exactly today's export. `output_size` rounds each side to the nearest even number; with `short_side` 0 the project's size, where an odd side loses one pixel as today.

`check_options`: the range must begin before the project's end and have at least one frame; it is limited to the project. A GIF is at most 60 s long ("A GIF can be at most a minute long."). `in_file` only with `movie` and not with ProRes; `srt` and `vtt` with `movie` and `sound`. With captions, `caption_track` must be an overlay track with texts in the range ("There are no captions to export."). H.264 with a longer side over 4096: refused. For a picture the start is limited to the last frame: the playhead can stand at the project's end, where the preview shows that frame.

### 4.2 The movie

- **Frames:** `first = project_frame(range.start)`, `end = min(project_frame(range.end), frame_count)`. The loop runs over these. Sound begins at sample `first · 48000 / fps` and is counted from there. Progress counts from `first`.
- **Size:** `Offscreen` gets the output size, `PreviewFrame` keeps the project's. `keep_only` and everything else stay. Texts are already painted for the target's size (`frame_drawer.mm`), so a 4K export of a 1080p project has sharp letters. If the output is smaller than the project, frames are drawn at twice the output's size and made smaller by averaging: the drawer's sampler skips pixels below half the size, and fine lines would flicker.
- **`MovieWriter::Format`** gets `codec` and `quality`:

| Codec | Encoder | Quality small / normal / high | Container | Sound |
|---|---|---|---|---|
| H.264 | `h264_videotoolbox` | 50 / 70 / 85 | mp4 | AAC, 192 kb/s |
| HEVC | `hevc_videotoolbox`, tag `hvc1` (QuickTime needs it) | 50 / 70 / 85 | mp4 | the same |
| ProRes 422 HQ | `prores_videotoolbox`, profile `hq`, pictures as `p210le` | no choice | mov | `pcm_s24le` |

- Colours stay tagged as BT.709. The conversion from RGBA to `p210le` goes through the same swscale step as NV12 today, with the same matrix and range.
- The quality numbers are [measured](results/26-export-options.md): HEVC at 70 is as good as H.264 at 70.
- Everything still goes to `<name>.part` first.

### 4.3 Sound, picture, GIF

Split `write_movie` into the loop and one small class per output, each with `add_picture`, `add_sound` and `finish`, in `src/export/`: `movie_writer` (exists), `sound_writer`, `gif_writer`. A picture needs no class.

- **Sound:** the mixer only, no drawing. `m4a`: muxer `ipod`, `aac_at` 192 kb/s. `wav`: `pcm_s24le`. A project without sound: "There is no sound to export."
- **Picture:** the frame at `range.start`, `QImage` with `Format_RGBX8888`, saved as PNG with Qt.
- **GIF:** 15 frames per second at most: take every `ceil(fps / 15)`th frame and give it a duration to match. The dialog offers 360 (or the project's, if smaller) as the usual size; `short_side` 0 is the project's size here too. A filter graph with one source (RGBA): `split[a][b];[a]palettegen=stats_mode=single[p];[b][p]paletteuse=new=1:dither=bayer:bayer_scale=3`, encoder `gif`, muxer option `loop=0`. A palette per frame keeps memory small: a common palette would hold all frames until the end. Tried on 2026-12-30: 2 s at 640 × 360 give about 1 MB, twice as much as with a common palette.

### 4.4 Caption files

New `src/export/caption_file.hpp/.cpp`, pure:

```cpp
struct Cue { Ms start_ms = 0; Ms end_ms = 0; std::string text; };
/// The texts of an overlay track, moved so that `from` is 0; those outside are left out.
std::vector<Cue> cues_of(const Track&, Ms from, Ms to);
/// One after the other: cut at every start and end, with all texts of that time.
std::vector<Cue> without_overlaps(const std::vector<Cue>&);
std::string to_srt(const std::vector<Cue>&);
std::string to_vtt(const std::vector<Cue>&);
/// Throws std::runtime_error: "This is not a caption file."
std::vector<Cue> read_captions(const std::string& content);
```

- The suggested track is the one marked `captions` (plan 23), otherwise the overlay track with the most texts. Any overlay track can be chosen.
- `srt` and `vtt`: a second file next to the first, same name, other ending. It is written to `.part` too and renamed after the video, so a cancelled export changes neither. If it exists, the dialog asks before the export begins: the save dialog only asked about the video, and the captions may have been corrected by hand.
- `in_file`: a `mov_text` stream in the MP4. Each cue is one packet with its duration: length as two bytes, big-endian, then UTF-8. FFmpeg's MP4 muxer fills the time between cues with empty samples itself. A subtitle track shows one sample at a time, but texts may overlap, so `without_overlaps` first cuts the time at every start and end of a cue: each piece becomes one packet with the texts visible then, one per line. `codecpar->extradata` must hold the sample description (display flags, justification, colour, box, style, font table): take the default bytes of `encode_sample_description` in FFmpeg's `libavcodec/movtextenc.c`; without them players may show nothing. The time base is 1/1000, the stream's language `und`.
- `hide_caption_track`: the export's copy of the document gets `hidden` on that track, after the cues were read. It is on by itself when captions are `in_file`, `srt` or `vtt` are chosen and the track is marked `captions`; the user can change it.

### 4.5 The dialog

`ExportDialog.qml`, before the file dialog:

- **Format,** a list of six that fills in the rest: "Video for the internet" (H.264, normal), "Small video" (H.264, small, short side 720), "HEVC video", "For further editing (ProRes)", "Only sound", "GIF". "Picture at the playhead" is a menu entry of its own (File, "Save picture…"), because it needs no options.
- **Size** (as the project, 2160, 1440, 1080, 720, 480, and 360 for a GIF; with H.264 only those whose longer side is at most 4096, because the encoder refused 5184 × 2160; the result in pixels beside it), **quality**, **part** (everything; from … to …, two time fields, filled in with the selected clip's times), **captions** (none, SRT, VTT, in the file), which track, "Show them in the picture too".
- The line at the top tells what will come out, such as "1280 × 720 · 60 fps · 0:42 · MP4 (H.264)".
- `ExportController::start(const QUrl&, const QVariantMap& options)`. The keys of the map: `kind`, `codec`, `quality`, `sound`, `captions` (the names of the enum values), `short_side`, `range_start_ms`, `range_end_ms`, `caption_track`, `hide_caption_track`; what is absent has its default.
- **The facts come from the saved document, never from a proposal:** `describe(options, file)` gives `width`, `height`, `fps`, `duration_ms`, `extension`, `problem` (why it isn't possible, or empty), `sizes` (the allowed ones as `{value, label}`) and `caption_file_exists`. The property `captionTracks` has the overlay tracks with texts as `{value, label, captions}`, the suggested one first. The options are kept with `QSettings`, as the settings do it, but not the range and the caption track, which belong to one project.
- "Only sound" shows M4A or WAV instead of size and quality.
- `begin()` opens the file dialog at once today; now the options come first, then the button "Export…".

### 4.6 `resize_project`

New operation, `src/operations/edits/resize_project.cpp`:

| Param | |
|---|---|
| `width`, `height` | as in `ProjectSettings`: 16..3840 and 16..2160 |
| `clips` | `fill` (default) or `keep` |

The limits don't allow 2160 × 3840. Raise the limit of `height` to 3840 in the same step: `src/document/document.hpp`, the schema snapshot, `evals/support/document.py`, and by hand "too tall" (2162) in `tests/fixtures/rejected.json`, which must become 3842.

| Rule | When | Field |
|---|---|---|
| `size_not_even` (new) | a side is odd | that side |
| `size_too_heavy` (new) | width · height · fps over `kMaxPixelRate` (1920 · 1080 · 240). The message names the largest even size of the shape that was asked for at this frame rate. | `width` |
| `track_locked` | a clip or text on a locked track would change | – |
| `nothing_to_change` | the same size as now | `width` |

**The first two matter:** `parse_document` refuses such projects, but `validate_document` doesn't check them, so a project could be saved that never opens again. Add both to `validate_document`. Sizes worked out from a shape are rounded to the nearest even number: 562 high at 16:9 is 1000 wide.

- `fill` applies to clips with `fit` contain and without a scale of their own (not animated), on the main track all of them, on other video tracks those whose picture covered the old canvas (full-size B-roll; it would become a strip otherwise). Covered means: the contain size times the scale, plus one pixel, is at least the old canvas in both directions. Position, rotation and opacity don't count. The pixel is for rounding: a 16:9 clip is 999 × 562 in a 1000 × 562 project. Each gets the smallest `scale_percent` at which its picture covers the canvas: `ceil(100 · max(canvas width / w, canvas height / h))`, with `w` and `h` from `contain_rect`. A wide video of 1920 × 1080 in 1080 × 1920 is 1080 × 608 there and gets 316. If that is over 1000, it gets `fit` cover instead. Other clips stay as they are.
- **A scale "of its own"** is one that differs from 100 and from what `fill` gives on the *old* canvas. So changing the size twice works: 1920 × 1080 → 1080 × 1080 (178) → 1080 × 1920 (316) → 1920 × 1080 (100, and the field is removed). Position and rotation stay.
- **Not `fit` cover in general:** `placement_of` cuts the picture to the canvas first and then moves what is left, so `x_percent` would show black at one side instead of the other part of the picture. With a scale, the subject can be brought into view.
- `operations/` may not include `playback/`. Move `contain_rect` (and `Rect`) to `src/document/`, where both can use it.
- Font sizes are pixels. They are multiplied by new shorter side / old shorter side, rounded, limited to 8..400. From 1920 × 1080 to 1080 × 1920 nothing changes.
- If the new canvas is narrower for its shorter side than the old one (new width / new shorter side < old width / old shorter side), every text without `width_percent` gets 90. An operation can't measure a text, so it can't know which lines are too wide. From 1920 × 1080 to 1280 × 720 nothing of this happens.
- The history says "Changed the size to 1080 × 1920" (`src/operations/describe.cpp`), which also has words for the two new rules.
- `activity_of` in `src/agent/progress.cpp` gets a line. `changes_view` in `src/agent/project_view.cpp` gets `settings` if they changed, or the agent wouldn't see the new size in a large project. `tests/agent_test.cpp` names the type of the height.
- The times of clips don't change, because the frame rate doesn't.

**Everything that thinks the canvas never changes:** `canvasWidth` and `canvasHeight` of `EditorSession` are `CONSTANT`; make them `NOTIFY documentChanged`. They also read `project_.document()`; they must read `document()`, which is the agent's proposal while there is one, or the preview stretches a vertical proposal into a wide frame. The export dialog goes on showing the saved project's size. `PreviewPanel.qml` and `InspectorPanel.qml` then follow. In `src/engine/`, look for a size that is only read once; `FrameDrawer` keeps texts by canvas size already.

**The window:** in the inspector without a selection, the size becomes a button that opens a list: 16:9, 9:16, 1:1, 4:5, each with the project's shorter side, and free fields. Sizes over the limits are switched off. Menu File: "Make a vertical copy…": the present "Duplicate project" dialog, then `AppController::duplicateResized(file, width, height)` opens the copy and applies `resize_project` with 1080 × 1920. Opening it closes the present project, so it goes through `window.leave`, because an export may be running. The inspector and the copy use `EditorSession::resize(width, height, fill)`. If the project is vertical already, the entry says "Make a wide copy…" and gives 1920 × 1080. A square project gets the vertical one.

**The agent:** prompt: "To make the video vertical, square or wide: resize_project. The middle of each picture stays; move clips with x_percent if the subject is at the side (look with view_frames)." The prompt lists "cropping" among what isn't supported; that becomes "cropping a single clip", because "crop this to 9:16" asks for a vertical video. Export isn't possible for it; say so if asked. Evaluation, next free number: "Make this a vertical video for TikTok" passes if the size is 1080 × 1920 and every main clip covers the canvas (scale at least 316 or `fit` cover), with the times unchanged.

### 4.7 Reading caption files

Menu File, "Add captions from a file…", and SRT and VTT files dropped on the window. `read_captions` accepts a byte order mark, CRLF, missing numbers, `,` or `.` before the milliseconds, hours left out (VTT), several lines, and takes out `<…>` tags and `{\an8}`. It ignores `NOTE`, `STYLE` and settings after the times. The texts go through `add_captions` (plan 23) as one group: at most 500 per request, the first with `mode` `replace`, the others with `add`; `style` is that of the look `plain`, from `caption_style(look, position, settings)`, which `caption_tools.hpp` now declares and `make_captions` uses too. If there are captions already (`session.captions.exist`), a `ConfirmDialog` asks first: "This replaces the present captions, also those you corrected." The command is `EditorSession::addCaptionsFrom(const QUrl&)`. Cues without text or time are left out; shorter than a frame: made one frame long; overlapping ones stay, because texts may overlap. Longer than 200 letters or 3 lines: cut at a word, the rest is dropped and counted in a message. A file that isn't UTF-8 is read as Windows-1252. `app/` calls `export/`, which it may.

### 4.8 Tests

| Test | Expected |
|---|---|
| `output_size` 1920 × 1080, short side 720 | 1280 × 720 |
| 1080 × 1920, 720 | 720 × 1280 |
| 1000 × 562, 480 | 854 × 480 |
| default options | the present tests of the export pass unchanged |
| range 1000-2000 of a project of 3 s at 60 fps | 60 frames; the first equals frame 60 of the whole export (±4); 48 000 samples ±1024 |
| HEVC, ProRes | FFmpeg reads them: codec, size, length, tag `hvc1` / `apch`, colours of a plain red picture ±6 |
| 640 × 360 from a 1280 × 720 project | the picture is the large one made smaller (mean difference under 3) |
| only sound, `wav` | equal to the mixer's samples within 2/2^23 |
| GIF of 1 s at 60 fps | 15 frames, about 67 ms each, loops |
| picture at 500 ms | PNG equal to the preview's frame |
| `check_options`, as a table | a GIF of 60 s is allowed, one frame more isn't; refused: `in_file` with ProRes, SRT with a GIF, a track without texts in the range, H.264 at 5184 × 2160, a range behind the end; a picture at the project's end is the last frame |
| `in_file` with overlapping cues | 1-3 s and 2-4 s: three pieces, the middle one with both texts; two at the same start: both are seen |

**Caption files:** cues 1000-2500 "Hello" and 3 661 001-3 662 000 "Two\nlines":

```
1
00:00:01,000 --> 00:00:02,500
Hello

2
01:01:01,001 --> 01:01:02,000
Two
lines
```

VTT: first line `WEBVTT`, an empty line, no numbers, `.` instead of `,`. With `from` 2000 the first cue is 0-500. `to_vtt` writes `&`, `<` and `>` as `&amp;`, `&lt;` and `&gt;`, which `read_captions` turns back; both leave out empty lines inside a text, because they would end the cue. Texts without these cases and without `<…>` in SRT come back as they were. One file each with CRLF and a byte order mark, with tags, with short VTT times; a JPEG is refused. `in_file`: FFmpeg finds a subtitle stream with two texts at the right times, and its extradata isn't empty.

**`tests/cases/operations/resize_project.json`:** 1920 × 1080 to 1080 × 1920 with a normal clip and a full-size one on a second track (both 316), a scaled one, an animated one and a small one on a second track (all three unchanged); the three changes in a row from §4.6; every rule, also with a locked track; 1920 × 1080 to 1080 × 1080 (scale 178); `keep`; font 64 stays with 1080 × 1920 and becomes 43 with 1280 × 720; same size. The narrower canvas gives texts `style.width_percent` 90, 1280 × 720 doesn't; full-size B-roll in a 1000 × 562 project counts as covering. Font sizes and widths are in the cases too (`texts`). The runner can't check the size of the project: that in `tests/operations_test.cpp`, and undo, saving and opening again in `tests/project_test.cpp`. **Window:** undo of a new size changes `canvasWidth` back; a proposal with a new size changes it at once; export with options through `ExportController`.

**By hand:** play each format in QuickTime, the GIF in a browser, ProRes in another editor, captions in the file with QuickTime's subtitle menu; a vertical copy of a real project; a 4K clip with fine lines as GIF and at 480.

### 4.9 Documents

`plans/results/26-export-options.md` with the quality table; `DECISIONS.md` ("Export options aren't part of the document", "A vertical version is a copy"), next free numbers; AGENTS.md of the changed folders; the screenshot in the repo's `README.md` if it shows the dialog; the catalog's "Now" column and stage table; [README.md](README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Old Macs can't encode ProRes or HEVC in hardware | The encoder fails at the start; the message says which format, and nothing is left behind. All Apple Silicon Macs can do HEVC; ProRes hardware began with the M1 Pro, others use Apple's software. |
| A changed canvas size breaks something that assumed it constant | The list in §4.6, and the undo test in the window |
| The dialog gets crowded | Format first; the rest is closed under "More" |

## 6. Proposals

The user asked to build the plan on 2027-01-01 without confirming them one by one. They were taken as they stand.

1. **A vertical version is a copy of the project.** Later edits must be made in both.
2. **Changing the size crops** (`fill`) rather than adding bars.
3. **The agent can't export.**
4. **No MP3 and no AV1.**

## 7. Decided while building, not confirmed by the user

1. HEVC uses the same quality numbers as H.264 (50, 70, 85) instead of 45, 65, 80, after measuring.
2. Formats other than H.264 are limited to 8192 pixels on the longer side; larger sizes aren't offered.
3. "Keep the length of the shorter side" is in the agent's prompt, because it made 608 × 1080 of "Crop this to 9:16". That wording is a second evaluation case.
4. After "Save picture…" there is a message, not the dialog's "Saved as", and its options aren't remembered as the last ones.
5. If the remembered size isn't possible in the present project, the dialog takes the project's size, or else the largest one it can offer, without a message.
6. `FrameDrawer` now knows pictures with 10 bits and more colour than 4:2:0. Without it an exported ProRes file had wrong colours when it was opened in this app.
7. `length_of` in `export_options` gives the dialog the length of the output, because `src/app/` may not include `src/playback/`.
8. The README's screenshot of the dialog is not renewed: that needs the app on a real screen.
