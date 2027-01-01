# 24: Pictures and shapes

Stage D of the [editing catalog](../editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | passed |
| reviewed_revision | git blob `aeac3ffbc6eaccad5cf81a6bd1f5d1a820c315f5` (round 4, before its two minor findings were worked in) |
| review_evidence | [Round 1](../critiques/24-pictures-and-shapes-goldfish-round-1.md), 2026-12-30: changes needed, all worked in. [Round 2](../critiques/24-pictures-and-shapes-goldfish-round-2.md), 2027-01-01: changes needed, all worked in. [Round 3](../critiques/24-pictures-and-shapes-goldfish-round-3.md), 2027-01-01: changes needed (two findings about shapes in the window), all worked in. [Round 4](../critiques/24-pictures-and-shapes-goldfish-round-4.md), 2027-01-01, on what had changed since, with the new length of stills: passed. |
| blocked_by | none |
| next_action | None. [Results](../results/24-pictures-and-shapes.md) |

**Read first:** the root [AGENTS.md](../../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/media`, `src/project`, `src/engine`, `src/export`, `src/analysis`, `src/agent`, `src/timeline`, `src/app`, `tests` and `tests/cases`. All paths are from the repo root.

## 1. Problem

The app only takes video and sound. A logo, a photo, a screenshot, a coloured background, cinema bars or an arrow can't be shown at all. `probe` rejects a picture with "the file has no duration".

**Done when**

- PNG, JPEG, HEIC, WebP, TIFF and BMP files can be added to a project and placed on video tracks like clips, for any length, with their transparency (GFX-1, 2, 14; CMP-1 for pictures);
- rectangles, ellipses, triangles, stars and arrows, in one colour or a gradient, can lie on overlay tracks: backgrounds, bars, frames, progress bars (GFX-3 without noise and pattern, GFX-4, GFX-7 without timers; FRM-17, 18);
- both can be edited in the window and by the agent, and look the same in the export.

**Not included:** transparency of video files (ProRes 4444, WebM with alpha), Lottie, SVG, PDF and Photoshop files (GFX-5, 15), drawing by hand (GFX-6), device frames and chat bubbles (GFX-10), charts and maps (GFX-11), waveforms as graphics (GFX-12), test pictures (GFX-16), web pages (GFX-17), stickers that come with the app. An animated GIF is a video for FFmpeg; if it can be added today, it stays that way, without transparency.

## 2. Technical plan

1. **A picture is media,** read with macOS's ImageIO, because our FFmpeg has no PNG decoder. It becomes an asset with `is_still`, a natural length of 5 seconds that its clips may exceed on both sides, and ordinary clips on video tracks. So place, size, looks, keyframes, transitions, splitting and trimming work without new operations.
2. **A shape is a new kind of item on overlay tracks,** next to texts. It needs no file. Overlay tracks can lie below video tracks too, so a background is a rectangle on an overlay track at the bottom.
3. **Shapes are drawn by one shader** from a formula, sharp at every size.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Turn each picture into a video file when it is added | Loses transparency and sharpness, and fills the disk |
| Build FFmpeg with zlib for PNG | Still no HEIC with its grid of tiles, no rotation from the camera, and a new dependency |
| A pretended length of hours, with clips that start in its middle | Was in this plan until 2027-01-01. Each place that shows or searches source times needed a rule to hide the large numbers. |
| Putting each clip of a still back to 0 after every edit | Each split and trim would have to move keyframes, and joining would need a rule of its own |
| A clip type of its own, without a source range | Nearly every operation on clips would need a second version |
| Shapes as clips with a made-up asset | The project would hold media that don't exist; add, relink and index would need exceptions |
| Shapes as texts without letters | A text's box follows its letters |
| Shapes painted by `QPainter` like texts | Each size of a growing shape would be a new image |
| `OverlayTrack.items` as a list of texts or shapes | More than 30 files use it as a list of texts. A second list leaves their types alone. |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 1 | Stills: media, project file, drawing, export (§4.1 to §4.3) |
| 2 | Stills in the window and for the agent (§4.4) |
| 3 | Shapes: document, operations, drawing (§4.5 to §4.7) |
| 4 | Shapes in the window and for the agent (§4.8), documents (§4.10) |

### 4.1 Reading a still

New `src/media/still.hpp/.mm` (add ImageIO, CoreGraphics and CoreVideo to `media`; `-fobjc-arc`):

```cpp
struct StillFacts {
  int width = 0;  // upright
  int height = 0;
  /// Of 1000 pixels, how many aren't opaque; rounded up, so 0 means every pixel is opaque.
  int transparent_permille = 0;
};
/// Null if ImageIO doesn't know the file as a still picture. Reads only the head of the file, and
/// the pixels if the head names an alpha channel.
std::optional<StillFacts> probe_still(const std::filesystem::path& path);
/// 32BGRA, sRGB, colours multiplied by opacity, upright, at most `longest` pixels on the longer side.
std::shared_ptr<__CVBuffer> read_still(const std::filesystem::path& path, int longest);
```

- `probe_still` uses `CGImageSourceCreateWithURL` and accepts the types PNG, JPEG, HEIC, HEIF, WebP, TIFF and BMP. GIF: not a still. Of a file with several pictures, the first one counts. Width and height are swapped for the EXIF orientations 5 to 8.
- **An alpha channel doesn't mean transparent:** every screenshot of macOS has one. So if `kCGImagePropertyHasAlpha` is true, `probe_still` reads the picture with `read_still(path, 4096)` and counts the pixels whose opacity is below 255. `probe` already runs on the importer's thread. If the picture can't be read, `probe` throws a `MediaError`.
- `read_still` uses `CGImageSourceCreateThumbnailAtIndex` with `…FromImageAlways`, `…WithTransform` and `…MaxPixelSize`, which turns the picture upright, and draws the result into a `CVPixelBuffer` (with IOSurface and Metal compatibility) through a `CGBitmapContext` in sRGB. `longest` is 4096.
- `probe` (`media_file.cpp`) asks `probe_still` first. `MediaFacts` gets `is_still` and `transparent_permille`; for a still `duration_ms` is `kStillLengthMs`, `fps_num`/`fps_den` 1/1, no sound.
- `grab_frame` (`frames.cpp`) uses `read_still` for a still and gives the same 384 pixels wide JPEG, transparent parts on grey (128). So the agent's `view_frames` and the descriptions of shots work.

**`AssetInfo`** (`src/document/timeline.hpp`) gets `is_still = false` and `transparent_permille = 0`. Next to it: `inline constexpr Ms kStillLengthMs = 5000;` and `source_limits` (§4.2). `set_facts` (`project.cpp`) copies both fields. **Project file:** `kFormat` 3; the table `media` gets the columns `is_still` and `transparent_permille` (`INTEGER NOT NULL DEFAULT 0`) at the end; `ProjectFile::open` adds them with `ALTER TABLE` to a project of format 2, where format 1 is upgraded today. Mind that `INSERT INTO media VALUES` in `put_media` lists all columns by position. `Project::locate` compares length ±50 ms; now it first compares `is_still`, and for a still width and height instead of the length.

**Indexing** (`src/analysis/analyze.cpp`): for a still the shots layer is one shot from `-kStillReachMs` to `kStillReachMs` (§4.2), so that it covers every clip of it, the description comes from `grab_frame` (for a still the time doesn't matter; once instead of `kFramesPerShot` times), and the other layers get the status that files without sound get today; `motion` and `beats` are `skipped`. `analyze` gets its `MediaFacts` from `facts_of` in `src/app/background/indexer.cpp`, which copies only length, sound and video: it must pass on `is_still`, or a still goes through FFmpeg's shot detection.

### 4.2 Clips of a still

- **A still has no edges.** Its `duration_ms` of 5000 is only its natural length: what a clip gets without an end, what a drop snaps with, and what the search gives. Its source times may lie below 0 and past 5000, because every moment of a still looks the same. Example: a clip 0-5000 whose left edge is pulled out by 2 s is -2000-5000 then. Splitting, joining, trimming and keyframes work as for a video.
- **One function says where a file ends** (`timeline.hpp/.cpp`):

  ```cpp
  /// The source times that a clip may use.
  struct SourceLimits { Ms least = 0; Ms most = 0; };
  SourceLimits source_limits(const AssetInfo& asset);  // 0 to duration_ms; a still: ±kStillReachMs
  inline constexpr Ms kStillReachMs = 86'400'000'000;  // 1000 days: only so that sums don't overflow
  ```

  These places compare with 0 and `duration_ms` today and ask it instead: `check_clips` (`invariants.cpp`, also its check for a negative `source_in_ms`), `new_clip` (`placement.cpp`), `trim_clip.cpp`, `replace_clip.cpp`, `roll_slip_slide.cpp` (`limit_start`, `limit_end`, `slip`), `trim_to` (`timeline/drag.cpp`, both edges). For a still the message of `source_range_invalid` is "source_in_ms must be before source_out_ms". `fit_source` in `join_clips.cpp` only concerns clips with a speed and stays.
- **`source_at`** (`properties.cpp`) cuts its sum off at 0, which is wrong below 0. Calculate from the in point: `in + divide(max(0, (out − in) · 100 + from_middle · speed), 200)`, limited to `in`..`out`. For videos this gives the same numbers as today.
- **`new_clip`:** the range is stored as it is given. Without an end a still ends `kStillLengthMs` after `source_in_ms`.
- **`replace_clip`:** with a still, a clip with a speed keeps its length on the timeline (`duration_ms(clip)`) and loses its `retime`. Each keyframe goes to `new in + divide((at_ms − old in) · 100, old speed)`, so that it stays at its place on the timeline (`divide` is only for numbers from 0 on: for a keyframe before the in point divide the absolute value and put the sign back); of two that land on the same ms the later one stays. Without a speed, and from a still to a video, nothing changes but the limits above.
- `set_clip_properties` with `speed_percent` on a still: `property_not_applicable`, "a picture has no speed".
- `facts_of`: rate 1/1, `frame_count` 1, so `source_frame` is always 0, also for negative source times (it clamps). Check that `transition_window` and the frames outside the clip don't go below 0.
- `SourceFacts` and `VideoLayer` get `transparent_permille`. `Preview::current` stops looking for lower layers at a picture that `covers`. One with `transparent_permille` above 0 never stops it, or the preview would show black where the export shows the layer below.
- **Dissolve:** `add_transition` (`scene.cpp`) keeps the outgoing clip full if the incoming one covers the canvas. One with `transparent_permille` above 10 (1 %) must count as not covering there, or the old clip shows through it and vanishes on the last frame. Up to 10 it counts as covering: window screenshots have transparent corners, and fading both clips would darken every dissolve between them.
- `Shake`, looks, keyframes and the other transitions need nothing.

### 4.3 Drawing stills

- `Picture` (`src/engine/video/picture.hpp`): the comment on `pixels` gets "or 32BGRA, multiplied by opacity: a still". The format is asked with `CVPixelBufferGetPixelFormatType`.
- New `src/engine/video/still_store.hpp/.cpp`: `StillStore(on_change)` with `std::optional<Picture> get(asset_id, path)`: empty while a worker thread reads it, `error(asset_id)` as in `SourcePool`. It keeps those used by the last `current` plus the four used most recently. `Preview::current` asks it instead of `SourcePool` if the asset is a still, and sets `complete = false` while it is empty. **`Preview::prepare_upcoming` must do the same** for clips that begin in the next 1.5 s: today it opens each with the video decoder, and without it a still is only read at the cut. Those count as used. If the path of an asset changes (`locate`), it is read again.
- Export: `ExactPictures::get` reads a still with `read_still`, without a store, and `keep_only` drops those that the frame doesn't use. One can take 50 MB.
- `FrameDrawer`: a third kind of part, `StillPart`: a texture of its own, `RGBA8` or `BGRA8`, with mipmaps (`QRhiTexture::MipMapped`, `UsedWithGenerateMips`), filled once from the pixel buffer (mind its `bytesPerRow`). Without mipmaps a large logo shown small would flicker: `stored()` averages at most 4 × 4 pixels, and 4096 pixels at 12 % of 1920 are made 18 times smaller. It has a pipeline of its own with `video.vert` and the new `still.frag`: binding 1 is the picture, and the block is `VideoBlock`, with `to_rgb` and `options` unused and no `turn`; it samples with linear filtering between mipmaps, divides by the opacity, applies the look, multiplies again, then opacity and soft edges.
- The look and the soft edges are then needed twice: move them to `src/engine/drawing/shaders/look.glsl` and include it in `video.frag` and `still.frag` (`#extension GL_GOOGLE_include_directive : enable`). Tried on 2026-12-30: `qsb` of Qt 6.10.3 accepts this. The `.glsl` isn't listed in `qt_add_shaders`; check that changing it rebuilds both.
- **Texture and draw are apart,** as for images (`ImageDraw`): one still can be drawn several times in a frame, for example in a dissolve between two clips of it. The texture is found again by its pixel buffer and kept as long as the last frame used it; each place has a block and bindings of its own.
- **Uploading:** a video needs no upload, a still does, and effects are drawn before the main pass. So the upload and `generateMips` don't go into `updates`, which only runs with the main pass. They go into a batch of their own that is handed over at once with `commands->resourceUpdate(batch)` in `prepare`, where no pass is open.
- **Effects** ([plan 21](21-effect-list.md)): a still with effects is drawn into a work picture first, like a video. `with_effects` takes a `VideoPart` today: give it the block buffer, the bindings and the pipeline instead. Next to `work_pipeline` there is a second one for the still shader.

### 4.4 Stills in the window and for the agent

- `LibraryPanel.qml`: the file dialog's filter "Video, audio and pictures" with `*.png *.jpg *.jpeg *.heic *.heif *.webp *.tif *.tiff *.bmp`; the same extensions wherever dropped files are checked. New lucide icon `image.svg`. Detail text: "Picture · 1920 × 1080".
- `ClipProperties.qml` hides the speed for a still, `InspectorPanel.qml` the fields "Source in" and "Source out", and the block on the timeline shows no source times (`item_rows` in `models.cpp`): they mean nothing for a picture and can be negative. The selection's map gets `still`.
- `list_assets` and `get_media_info` show `"kind": "picture"` and no `duration_ms`, `fps`, `has_audio` and `has_video`; for other files nothing changes. Description of `add_clip` and `place_clips`: "A picture can be shown for any length: source_in_ms 0 and source_out_ms 20000 show it for 20 seconds." For a picture `get_media_info` adds a `note`: "A picture has no start or end: source times may be below 0 or as large as needed."
- **Looking up footage.**
  - `search_footage` (`footage/search.cpp`) limits the end of a match to `duration_ms` already; it also limits its start to 0. So a match in a still is 0-5000, which `add_clip` takes as it is. For a still, `on_timeline` is worked out from its `source_limits` and not from the match, or a clip that shows other times would be missing.
  - `get_asset_footage` needs nothing: it reads 0 to `duration_ms`.
  - `library_summary`: the line is "`<filename>` (asset `<id>`): picture: `<description>`", or "picture, description: " and how far the layer is. Nothing about speech and shots.
  - `find_highlights` leaves stills out; asked for one by id it finds nothing, because it has no motion.
- Prompt (`system_v4.md`): a logo or watermark is a picture on a video track above the others, as long as the project, `fit` contain, `scale_percent` about 12, in a corner (`x_percent`, `y_percent` 42); a slideshow is one `place_clips` call with 3 to 5 seconds each and a dissolve; a slow zoom on a photo is `scale_percent` from 100 to 110 with `set_keyframes`.

### 4.5 Shapes in the document

`src/document/document.hpp`:

```cpp
struct ShapeItem {
  std::string id;
  ShapeKind shape;                 // rectangle, ellipse, triangle, star, arrow
  Ms timeline_start_ms = 0;
  Ms duration_ms = 0;
  ShapeStyle style;
  AnimationsField animations = {}; // opacity, scale, x, y; times from the start of the shape
};
```

Sizes, places and the outline are decimals (`rfl::Validator<double, …>`, rounded to 2 places when stored), because 1 % of a canvas is too coarse for a thin bar; all other numbers are whole. `check_params` (`src/operations/support/params.cpp`) only knows `integer` so far: it gets `number`, with the same leniency (`"1.5"` is accepted). Its `limit()` reads whole numbers only and would drop the minimum 0.1 without a word: for `number` the limits are read as decimals.

`ShapeStyle`, all optional and absent at the usual value; accessors and `normal()` in the new `src/document/shapes.hpp/.cpp`:

| Field | Values (usual) | Meaning |
|---|---|---|
| `x_percent`, `y_percent` | -200..200 (0) | the middle, from the middle of the canvas, in percent of its width and height, as for clips |
| `width_percent`, `height_percent` | 0.1..300 (30) | of the canvas width and height |
| `rotation_degrees` | -360..360 (0) | clockwise |
| `opacity_percent` | 0..100 (100) | |
| `color` | `#RRGGBB` (`#FFFFFF`) | |
| `second_color` | `#RRGGBB` (absent) | then a gradient from `color` to this one. The patch also takes `"none"`, which removes it. |
| `gradient_degrees` | 0..360 (0) | its direction; 0 to the right, 90 down. In the shape's own axes, so it turns with the shape. |
| `corner_percent` | 0..50 (0) | rectangle: radius in percent of its shorter side |
| `outline_percent` | 0..20 (0) | inside the edge, in percent of the canvas height |
| `outline_color` | `#RRGGBB` (`#000000`) | |
| `filled` | bool (true) | false: only the outline |
| `reveal` | `none` (usual), `right`, `left`, `down`, `up` | grows in this direction from nothing to whole during its duration: a progress bar. Also in the shape's own axes. |

`OverlayTrack` gets `shapes`: optional, absent if empty. Shapes lie below the texts of the same track, whatever their times; among shapes the later start is on top. `timeline.hpp` gets `shapes_of(track)`, `end_ms(ShapeItem)`; `duration_ms(document)`, `sort_items`, `validate_document` (times, ids unique among all items, limits) and `notation.cpp` (`[s1 0s-3s rectangle]`) take them in.

**Places that treat overlay items and must know shapes too:** `ripple` and `find_*` (`operations/support/common.cpp`), `compare.cpp` (`Item::shape`), `tracks.cpp` (`delete_track` counts only texts: a track with only shapes would count as empty, and the agent could delete it), `read_tools.cpp` (`get_project` shows `shapes`, with `shape_id`, only if there are any), `describe.cpp` (sentences and `shape_not_found`; the grep below doesn't find it), `properties_view.cpp`, `set_keyframes.cpp`, `document/animation.*`, `footage/edit_issues.cpp` (below), `playback/scene.cpp`, `timeline/layout.cpp`, `snapping.cpp`, `drag.cpp`, `agent/project_view.cpp`, `app/editor/models.cpp`, `editor_session.*`, and `copy_items.cpp` and `timeline/quick_edits.*` (§4.8). In `read_tools.cpp`, `track_view` must leave out `shapes` as it does `items`, or each shape is there twice.

These don't contain `items_of` or `TextItem`: `app/editor/timeline_controller.cpp` (`move` chooses between `text_drag` and `clip_drag`; a new `shape_drag` is the same as `text_drag` with `update_shape`), `agent/tools/project_tools.cpp` (`get_clips` would list shapes as clips), `app/conversation/agent_controller.cpp` (the rows of a proposal), `ValueSlider.qml` (§4.8). At the end go through `grep -rlE "items_of|TextItem|is_text|isText|DocumentChange::Item|item\.texts" src` once more.

**Likely mistakes** (`find_issues`): today every clip on a visible video track counts as a picture, and nothing else does. A logo over the whole video would hide every gap below it, and a title card on a background would be reported as "no picture". What counts from now on, for `no_picture` and for the end of the last picture:

- a clip of a video, and any clip on the main track, as today;
- a clip of a still on another track only if its `transparent_permille` is at most 10 and its scale, constant or the smallest of its keyframes, is at least 100;
- a shape on a visible track if it is a filled rectangle with the usual opacity, rotation, place and `reveal`, no animations, and width and height of at least 100.

`text_past_video` also looks at shapes, with "Shape" in the message. `footage` can't include `playback`, so the rule uses the document's values and not `covers`.

### 4.6 Operations

| Operation | Params |
|---|---|
| `add_shape` | `shape`, `timeline_start_ms`, `duration_ms`, `track_id?`, `new_track_below` (default false), `style?` (patch) |
| `update_shape` | `shape_id`, `shape?`, `timeline_start_ms?`, `duration_ms?`, `track_id?`, `style?` |
| `delete_shape` | `shape_id` |

- They follow `add_text`, `update_text` and `delete_text` in everything: track lookup, `track_locked`, `too_short`, `negative_time`, `nothing_to_change`. New rule: `shape_not_found`.
- `new_track_below`: makes an overlay track at the very bottom, for backgrounds. Together with `track_id`: `params_invalid`. Ids: the track, then the shape.
- Without `track_id`, `add_shape` and `add_text` take the topmost overlay track **above the main track** that isn't the caption track (`overlay_track_for`). Today any will do, and after a background the topmost one could be the one at the bottom, where the video hides it. If there is none, `add_shape` makes one on top; `add_text` fails with `no_overlay_track`, whose message now says "there is no overlay track above the main track; call add_track(kind='overlay') first", and `EditorSession::addText` makes one first.
- `set_keyframes` takes a shape's id. As for clips (D-033): keyframes remove the constant value from `style`, and a constant given later ends the animation. Limits for x and y are -200..200 on shapes; `scale_percent` (10..1000, no constant) multiplies width and height about the middle. `can_animate` and `limits_of` get the kind of item as an argument, because a track can hold texts too: those keep opacity and scale only.
- `delete_track` refuses a track with shapes where it refuses one with texts. `move_track` needs nothing.

### 4.7 Drawing shapes

`SceneLayer` gets a fourth kind, worked out in the new `src/playback/shape_place.*`:

```cpp
struct ShapeLayer {
  std::string item_id;
  std::string shape;
  ShapeStyle style;       // colours, corners, outline, gradient, reveal
  Placement place;        // in canvas pixels, with keyframes applied
  double revealed = 1;    // 0 to 1
};
```

`PreviewFrame::layers` gets it too, and both `Preview::current` and `write_movie` (`export_video.cpp`) must pass it on.

`revealed` = `(frame + 1 − first) / frames`, so the last frame shows the whole.

New `shape.vert/.frag`: the quad is the shape's rectangle plus 2 **drawn** pixels on each side; block as in `image.vert` plus colours, sizes, kind, reveal. The fragment gets `p`, its place in the shape's own axes in canvas pixels from its middle, and half sizes `h`. `d` is the distance to the edge, negative inside:

| Kind | `d` |
|---|---|
| rectangle | `r` = corner radius; `q = abs(p) − h + r`; `length(max(q, 0)) + min(max(q.x, q.y), 0) − r` |
| ellipse | `k = length(p / h)`; `(k − 1) · k / length(p / (h·h))`, and `−min(h.x, h.y)` at the middle |
| triangle | points `(0, −h.y)`, `(h.x, h.y)`, `(−h.x, h.y)`: signed distance to a polygon |
| star | 5 points, the first up; outer radius 1, inner 0.45, scaled by `h`: polygon with 10 points |
| arrow | to the right: shaft from `−h.x` to `0.2·h.x`, half height `h.y / 3`; head from there to `(h.x, 0)`, half height `h.y`: polygon with 7 points |

- Polygon: the usual loop over the edges (smallest distance to a segment, sign by crossings), at most 10 points, worked out in C++ and given as an array in the block.
- Cover `= clamp(0.5 − d · k, 0, 1)`, with `k` the drawn pixels per canvas pixel, given in the block. Not `fwidth(d)`: `d` jumps at the middle line of a flat ellipse, which would draw a line there. Outline of width `w`: outline colour where `d > −w`, with the same soft step; with `filled` false nothing where `d < −w`.
- Gradient: `t = dot(p / (2h), v) / (abs(v.x) + abs(v.y)) + 0.5` with `v` the direction; mixed as shown (sRGB values, not linear), like everything here.
- Reveal: pixels beyond the part `revealed` along the direction get no cover, with a soft step of one pixel.
- Colours leave multiplied by opacity, blended like images.

### 4.8 Shapes in the window and for the agent

- A button "Shape" next to "Add text" with a menu: rectangle, ellipse, triangle, star, arrow, and two ready-made ones: "Background" (rectangle 100 × 100, `new_track_below`, from 0 to the end of the project, or 5 s if it is empty) and "Cinema bars" (two black rectangles of width 100, each `(100 − 100·(w/h)/2.39)/2` high, at the top and bottom; as long as the background; one group). On a canvas wider than 2.39:1 the bars are at the sides, worked out the other way round. If a bar would be thinner than 0.1 %, none is made and a message says "This picture already has the shape of cinema." The five shapes start at the playhead and last 3 s, like a new text (`addText`); what was made is selected.
- `ShapeProperties.qml` in the inspector: colours, gradient, place, size, rotation, corners, outline, opacity, reveal. `EditorSession::changeShape(QVariantMap)`: times and `shape` go to the shape selected last, `style` to all selected shapes, as one edit with an `update_shape` for each.
- **Commands of plans 22 and 23.** `PlacedItem` gets `shape`; exactly one of `clip`, `text` and `shape` is set, and `id()`, `start()` and `end()` know all three.

  | Command | On shapes |
  |---|---|
  | Delete, also several | `delete_shape` for each |
  | Copy, paste, duplicate | `copy_items`, from track to track clips, then shapes, then texts; its description and the message of `item_not_found` name shapes |
  | Select a range (`items_between`) | shapes and texts of the track together, in order of start, then id |
  | Split (`S`) | with a shape selected last: only the message "A shape can't be split.", and no clip below is split |
  | Split on all tracks, join, roll, slip, slide, extend | nothing, as for texts where those can't do it either |
  | Paste properties | from a shape to shapes: one `update_shape` each with every style field, usual values too (`second_color` `"none"`). Fields that the source or the target animates are left out. Between a shape and a clip or text: not possible. |
  | Set or remove a keyframe | as for texts, with x and y too |

- **Decimals in the window.** `generic` in `editor_session.cpp` rounds every number from QML today; it keeps a number that isn't whole as a decimal. `ValueSlider.qml` gets `decimals` (0 as today): with 2 it shows and accepts up to two places. Without decimals it goes on committing whole numbers, and so do keyframes. In both it commits from the field only if the user changed the text, or Return in an untouched field would store a rounded value. Its `several` also counts `shapes`.
- **Clicking** (`hit_test` in `src/timeline/layout.cpp`): today the item whose nearer edge is furthest away wins, so a bar over the whole project would take every click from the titles on its track. On overlay tracks a text under the pointer now wins over a shape; among shapes the shorter one wins, and of equally long ones the one drawn on top. Between texts, and on other tracks, nothing changes. The blocks are drawn in the same order, the one that wins in front. Because the two cinema bars lie exactly over each other, a click without a drag on an item that is already the only one selected selects the next one under the pointer, and after the last one the first again (`TimelineController::release`). This holds on all overlay tracks, also between texts. `press` takes the only selected item if it is under the pointer, and otherwise the one that `hit_test` gives, so an item reached by a second click can be dragged and trimmed. `Hit.is_text` and `ItemRow::is_text` become a kind with `clip`, `text` and `shape`.
- Timeline: shapes are blocks like texts in another colour, with move, trim, snap and delete. Shapes and texts of one track may overlap.
- Prompt: "Shapes": background, bars (as above), progress bar (rectangle, width 100, height 1.5, `y_percent` 49.25, `reveal` right, as long as the project), highlight box (`filled` false, an outline), arrow that points at something (rotation). The place on the picture must come from `view_frames`; say that it is a guess.
- `evals/support/document.py`: `ShapeItem`, and `is_still` and `transparent_permille` in `AssetInfo`; `evals/support/notation.py`: shapes as in `notation.cpp`; `dsl.py`: a still as an asset. New cases, next free numbers:

| Request | Setup | Passes if |
|---|---|---|
| "Put the logo in the top right corner for the whole video" | the media have `logo.png` | a clip of it on a track above Main, from 0 to the end, scale at most 30, x above 20, y below -20; Main unchanged |
| "Add a red progress bar at the bottom" | | one rectangle, red, `reveal` right, `y_percent` above 40, as long as the project |
| "Make a slideshow of the photos, 3 seconds each" | an empty project, 4 pictures | 4 clips of 3000 ms without gaps |

### 4.9 Tests

**`tests/analysis_test.cpp`** (it tests `probe` already) with new files in `tests/fixtures/media/` (made by a script in the test's comment, each under 5 kB): a PNG 4 × 2 with a half transparent red pixel at the top left, an opaque PNG 4 × 2 with an alpha channel, a JPEG with EXIF orientation 6 whose stored size is 40 × 20, a HEIC, a text file named `.png`. Expected: size 4 × 2 with `transparent_permille` 125 (one pixel of eight), 4 × 2 with 0, 20 × 40 with 0; the red pixel is half red with opacity 128, so its bytes in 32BGRA are (0, 0, 128, 128) ±2; the text file gives the usual error for unknown files.

**Operations:** a still with source 0-3000 is stored like that, and without an end as 0-5000; with `source_in_ms` -2000 `trim_clip` makes it longer at the start; `source_in_ms` not before `source_out_ms` is refused; splitting a clip -2000-5000 in the middle of its time gives -2000-1500 and 1500-5000, and `join_clips` makes one of them again; a video still can't go below 0 or past its end; rolling a cut between two stills past 5000; no speed; a slideshow with `place_clips`; every rule of §4.6; ripple moves a shape like a text; keyframes on a shape; `width_percent` 0 is `params_invalid`; `copy_items` with a shape. `replace_clip`: a clip 0-2000 of the timeline at 200 % (source 1000-5000) with a keyframe at source 3000 becomes a still with source 0-2000, no speed and the keyframe at 1000. **`source_at`** at 1000 ms after the start of a clip -2000-5000 is -1000. **Drag** (`timeline_test.cpp`): the left edge of a still pulled out by 2 s gives -2000, and a video stops at 0.

**Likely mistakes** (`footage_test.cpp`): a small logo on a track above doesn't hide a gap in the main video; a full rectangle under a title does; a shape that ends after the last picture is reported. **Commands** (`timeline_test.cpp`, `app_test.cpp`): each row of the table in §4.8. **Clicking** (`timeline_test.cpp`): with a shape 0-60 s and a text 5-8 s on one track, clicks at 5.1, 6.5 and 7.9 s hit the text and one at 20 s the shape; with two equal shapes, a second click selects the other one, and a drag then moves that one. **Decimals** (`app_test.cpp`): `changeShape` with `height_percent` 1.5 stores 1.5. **Tracks:** with an overlay track only below the main track, `add_shape` makes one on top and `add_text` is refused.

**Drawing,** on 64 × 64, ±3:

| Case | Expected |
|---|---|
| red rectangle, 50 × 50 percent | pixels 16 to 47 red, 15 and 48 black, in both directions |
| the same at `x_percent` 25 | 32 to 63 across |
| ellipse 100 × 100 | the middle white, the corners black |
| gradient black to white, 0°, 100 × 100 | x 0: 2; x 31: 126; x 63: 253 |
| gradient at 90° | the same downwards |
| `reveal` right, half way | x 31 white, x 32 black |
| triangle 100 × 100 | (32, 60) white, (2, 2) black |
| arrow 100 × 100 | (10, 32) white, (10, 10) black, (62, 32) white |
| rectangle 100 × 100, outline 12.5 percent (8 pixels), not filled | (4, 32) outline colour, (32, 32) black |
| half transparent still over red | half its colour plus half red |
| still with the effect `blur`, in the first frame drawn | its colour in the middle, not black |
| one still twice in a frame, at two places | both are there |
| still with `saturation_percent` -100 | the same grey as a video of that colour |

**Export:** a project with a still and a shape: a frame of the file matches the preview (±4). **Project file:** a project of format 2 (made in the test with SQL) opens and has `is_still` 0. **Preview:** a transparent picture that fills the canvas doesn't hide the clip below; in a dissolve to it the old clip fades out; with `transparent_permille` 5 it keeps its opacity in the dissolve, and the preview still draws the layer below; a still that begins soon is read ahead. **Present tests that change by hand:** the tool counts (at the time of writing `+ 26`, it gets 3 more) and the text of `add_clip` in `OffersTheWebAppsTools`, and the fields of `MediaFacts` in `tests/analysis_test.cpp`. A flat ellipse (100 × 5) has no line in its middle. **Window:** add a picture and a shape, undo. **Agent:** the view shows shapes; `list_assets` says "picture"; a match of `search_footage` in a still is 0-5000, and `on_timeline` shows a clip of it at -2000--1000; a clip of 8 s has the description over its whole length.

**By hand:** a 48 megapixel HEIC, a PNG logo with soft edges over video, twenty photos in a slideshow. Playback of the slideshow with dissolves drops at most 1 % of the pictures (20 photos, 3 s each). `measure_playback.sh` can't measure that, as it plays single videos: `editor --measure-stills <folder>`, next to `--measure-cuts` in `main.cpp` and `measure_project`, puts the pictures of the folder one after another with a dissolve at every cut, plays them through and prints the same report. It can be combined with `--export`.

### 4.10 Documents

`plans/results/24-pictures-and-shapes.md`; `DECISIONS.md` ("Pictures are read with ImageIO; their clips have no edges", "Shapes are a second list on overlay tracks"), next free numbers; AGENTS.md of the changed folders; README.md of the repo if it lists file types; the catalog's "Now" column and stage table; [README.md](../README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| A place that knows only texts is forgotten | The list in §4.5 and the last grep |
| Negative source times confuse the model | They only come from pulling out the start of a picture. The slideshow evaluation; the `note` of `get_media_info`. |
| The two extra shader outputs slow down clips without stills | They are pipelines of their own; nothing changes for videos |
| Older versions of the app can't open the project | Intended, as with format 2: it says that a newer version is needed |

## 6. Decisions

Confirmed by the user on 2027-01-01:

1. **Transparent video files are left out.** They need another decoding path and are rare.
2. **Five shapes,** and no stickers that come with the app.
3. **A picture lasts 5 seconds** when it is placed without a length. Its clips can be made longer on both sides without a limit (§4.2).
4. **Shapes lie below the texts** of the same track.
5. **A picture with at most 1 % transparent pixels counts as opaque** in dissolves and for likely mistakes (§4.2, §4.5).
6. **What the commands do with shapes:** the table in §4.8.
