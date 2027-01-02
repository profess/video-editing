# 29: Files made from originals

Stage I of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | changes-needed |
| reviewed_revision | git blob `180323b0f49a3c519ad0b934bcba98159880724d` (round 2; before tracking update) |
| review_evidence | [Round 1](critiques/29-files-from-originals-goldfish-round-1.md), 2027-01-01: changes needed. All findings are worked in. [Round 2](critiques/29-files-from-originals-goldfish-round-2.md), 2027-01-01: changes needed; four findings. R2-2 is decided by the user and worked in; R2-1, R2-3 and R2-4 were settled with its recommendations while building (end of this plan). §4.8a came from plan 31 afterwards and passed its own review there ([round 2](critiques/31-cut-out-persons-goldfish-round-2.md), blob `26be4e0854f58457771908101a21bb165e0ec299`). |
| blocked_by | none |
| next_action | §4.8a is built but for `blur_faces` and `follow_face`, which come with part 4 of plan 28. Everything else is built: [results](results/29-files-from-originals.md). Then the checks by hand on real footage |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/media`, `src/engine`, `src/export`, `src/project`, `src/agent`, `src/app`, `tests` and `tests/cases`. All paths are from the repo root.

## 1. Problem

Some improvements take longer than a picture is shown, or need to look at the pictures before and after: calming a shaky video, taking a voice out of noise, making more pictures for slow motion. They can't be done while playing.

**Done when** a clip can be

- stabilised (FRM-26, without locking the camera completely),
- freed from video noise (FIX-1) and from interlacing (FIX-5),
- made smooth in slow motion with pictures in between (TIM-10), on macOS 15.4 or later,
- reduced to the voice in its sound (AFX-2, 3; AFX-4, 7 as far as Apple's model does it),

by the user and the agent; the work runs in the background, editing goes on, the result is seen in preview and export, and the original file is never changed.

**Not included:** rolling shutter (FRM-25), motion blur (TIM-14), flicker (TIM-17), hiding jump cuts and morphing (TRN-21, 22), removing or painting over objects, wider pictures, new light, depth (CMP-15 to 19, FX-5), sharpening, enlarging, compression damage, dust (FIX-2, 3, 4, 6), splitting music or speakers (AFX-17, 18), changing the length of a song (MUS-4). Each needs a model or method of its own; this plan builds the mechanism that they would use.

## 2. Technical plan

1. **The document says what is wanted, not where the file is.** `Clip.processing` holds a few numbers, such as `stabilise_percent: 50`. This is the *recipe*.
2. **The files are a cache** in `~/Library/Caches`. They can be deleted at any time and are made again. So the project file needs no new table, and a project moved to another Mac works. The one exception is smooth slow motion on a Mac that can't make it (§4.4).
3. **A made file has the times of the original,** moved by a known start. So the playback rules don't change; only the engine opens another file.
4. **Until a file is ready, the original plays.** The export waits.
5. **A new folder, `src/processing/`,** makes the files. The engine and the export only get paths.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Put the made file into the media library as a new asset | Clips, transcript and beats would belong to another file; changing the strength would leave rubbish behind |
| Work on the whole file | An hour of footage for a clip of 10 seconds |
| Stabilise while drawing, with a stored path of the camera | Possible and cheaper to change. But noise, slow motion and voice need files anyway: one mechanism for all. |
| `vidstab` | GPL, not allowed in our build |
| FFmpeg's `deshake` | Allowed, but it only shifts and has little choice; kept for comparison in step 2 |
| `minterpolate` for slow motion | 12.5 s for 60 pictures of 1080p, which are 2 s of video (2026-12-30) |
| `nlmeans`, `bm3d` for noise | 51 s and 12.5 s for 60 pictures; `atadenoise` 0.4 s |
| Own speech model | Apple's voice isolation is in macOS since 13 and very good (§4.5) |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 1 | The mechanism, with deinterlacing as the first and simplest recipe (§4.1 to §4.4) |
| 2 | Voice (§4.5) |
| 3 | Stabilising (§4.6) |
| 4 | Video noise, smooth slow motion (§4.7) |
| 5 | Operation, agent, window (§4.8), masks on a stabilised clip (§4.8a, if part 1 of plan 28 is built), documents (§4.10) |

### 4.1 Document

```cpp
/// What a file made from the original should be like. Absent fields: nothing.
struct Processing {
  … stabilise_percent;       // 1..100
  … picture_noise_percent;   // 1..100
  … deinterlace;             // bool
  … smooth_motion;           // bool: more pictures for slow motion
  … isolate_voice_percent;   // 1..100
};
```

`Clip.processing`: optional, absent if all fields are. Accessors in the new `src/document/processing.hpp/.cpp`:

```cpp
enum class MadeKind { picture, sound };
struct RecipeFacts { Rate source; int project_fps = 60; bool can_smooth_motion = false; };
/// Canonical text of the fields that matter for this kind, or empty: "deinterlace;stabilise=50;smooth=2".
std::string recipe_of(const Clip&, MadeKind, const RecipeFacts&);
struct MadeRange { Ms start_ms = 0; Ms end_ms = 0; };
/// What the clip shows, with its transitions, and 2 s more on both sides; then outwards to full 10 s,
/// within the file.
MadeRange made_range(const Clip&, Ms before_ms, Ms after_ms, Ms asset_duration_ms);
```

Several fields of one kind make one file, in the order: deinterlace, noise, stabilise, more pictures. `Rate` is in `playback/` today; it moves to `src/document/`.

- **`smooth=2` or `smooth=4`:** how many times the pictures. `reached` = the source's rate · speed. If it reaches the project's rate, or the speed is 100 or more, or the Mac can't do it, the part is left out. Otherwise 2 if that is enough to reach the project's rate, else 4. "Reaches" means at least 99 % of it, because 59.94 should count as 60. So a change from 60 to 40 % asks for a new file only if it needs one.
- **`before_ms`, `after_ms`:** the source time shown beyond the clip's edges during transitions: half the length of the active transition at this edge (the clip's own at the start, the next clip's at the end) times the speed.

The rounding of the range means that small trims need no new file.

### 4.2 The cache

New folder `src/processing/` (library `processing`; may include `document` and `media`; `app` and `cli` may include it: a new line in `tests/layers_test.cpp` and a decision).

`made_files.hpp/.cpp`:

```cpp
struct MadeRequest { std::filesystem::path original; std::string recipe; MadeKind kind; MadeRange range; };
struct MadeFile { std::filesystem::path path; Ms starts_at_ms = 0; };   // the original's time of its first picture or sample
class MadeCache {
 public:
  explicit MadeCache(std::filesystem::path folder);
  std::optional<MadeFile> find(const MadeRequest&) const;               // also marks it as used now
  /// Blocks. Writes to "<name>.part" and renames. False if stopped. Throws MediaError.
  bool make(const MadeRequest&, const std::function<bool(double)>& on_progress);
  /// Deletes the longest unused files until the folder holds at most this much; never those of `keep`.
  void trim(std::uintmax_t bytes, const std::set<std::filesystem::path>& keep);
};
```

- **Name:** SHA-256 (CommonCrypto) of: size and change time of the original, its first and last 64 KB, recipe, range, and the version number of the maker (a constant per recipe; raise it when the result changes). Not the path, so a moved file keeps its made files. After it a dot, `starts_at_ms`, and the ending `.mp4` or `.m4a`; `find` looks for the part before the dot. The hash of an original is kept in memory per path, size and change time, so that `find` reads no media on the UI thread; before it is known, `find` returns nothing and the maker's thread works it out.
- **`starts_at_ms` isn't the start of the range.** It is the time of the first picture at or after it, rounded to milliseconds. All readers count from a file's first picture: at 59.94 fps and a range from 10 000, that is 10 010, and with 10 000 every picture would be one off. For sound: the time of the first sample. So `FrameSink` of `run_filters` also gets the picture's time in µs, worked out with the time base at the **end** of the filters (`bwdif` changes it).
- **Folder:** `QStandardPaths::CacheLocation` + `/made`; at most 20 GB unless the user sets another limit (§4.8), trimmed at the start of the app and after each file. `keep` holds the files that the open document and a running export need. So a project can need more than the limit: 20 GB are about 11 minutes at 4K or 42 at 1080p.
- **Pictures:** HEVC with `hevc_videotoolbox`, quality 80, the original's size, upright, rate and times; 10 bits if the original has 10 bits (HLG, PQ), otherwise 8. Colour tags and range (full or limited) are always those of the original. A key frame every 500 ms, so that jumps are quick. Times go into the file as they are (variable rates stay variable).
- **Sound:** ALAC, 48 kHz, stereo.
- **How pictures get from step to step:** they always come from `run_filters`, upright, as `AVFrame`. `src/media/` gets a function that copies an `AVFrame` into a `CVPixelBuffer` (NV12 or P010); it is taken out of `VideoDecoder` (`State::pixels`), which then uses it too. `VideoDecoder` itself is in `engine`, which `processing` may not include.
- Before the start: free disk space must be twice what is expected (30 MB per second at 4K, 8 at 1080p), or an error that says so.

### 4.3 Engine and export

- `src/engine/preview.hpp`: `struct MadeFiles { std::optional<MadeFile> picture, sound; }` and `using MadeByClip = std::map<std::string, MadeFiles>`. `MadeFile` is a plain struct; put it into `src/media/`, so that the engine doesn't depend on `processing/`. `Preview::set_project` and `ExportRequest` get a `MadeByClip`.
- **Pictures:** where `SourcePool::get` and `ExactPictures::get` open the asset's file, they take the made one. `Preview::prepare_upcoming` opens the files of clips that begin soon and must take it too. The time asked for is `frame_time_us(source_frame, rate)` minus `starts_at_ms`. With `smooth_motion` the file has more pictures than the original, so the exact source time (`VideoLayer.source_ms`) is asked for instead of the frame's time. The rotation is 0 for made files.
- **Sound:** `Mixer` gets the path and the start per clip instead of per asset. Its list of idle readers is by path then. If plan 25 is built, the made sound takes the place of the file before `SoundFilter`.
- **Who makes the map:** `EditorSession` makes it anew each time it shows a document (`refresh`, so after every edit, undo and proposal), with `MadeCache::find` for every clip with a recipe, and gives it to `Playback::show`, which passes it to `Preview::set_project`. A clip that is slipped out of its made range therefore shows the original at once, not the last picture of the old file; both halves of a split clip find their file if it exists.
- If a file is missing or can't be opened, the original is used in the preview. `Preview` remembers this until the next `set_project`, or `SourcePool::get` would open both in turn.
- **Export:** it compares `recipe_of` with the map and fails for every clip that lacks a file, except those in `ExportRequest.use_original` (§4.4). `check_sound` opens the made sound of every clip, because the mixer plays what it can't read as silence. Clips that are switched off, on hidden tracks, or muted (for their sound) count neither here nor as waiting, and nothing is made for them.
- `scene_at`, `audio_plan`, `covers` and everything in `playback/` stay as they are.

### 4.4 Making them in the background

New `src/app/background/maker.hpp/.cpp`, `MadeFilesMaker`, built like `Indexer`: one thread, one file at a time, starts by itself when the document changes, stops at the end of the app.

- What is needed: for every clip in the document (also those of a proposal) with a recipe, unless `find` has it. Order: the selected clip, then those nearest after the playhead, then the rest. The indexer goes first if both have work on the same file, because it is what the agent waits for: `Indexer` gets a signal `finished(asset_id)`, also sent for files it gives up on.
- When a recipe or range changes while its file is being made, the work is stopped if no clip needs the old one.
- When a file is ready: `EditorSession` shows the document again with the new map, at the same playhead. If it is playing, wait until it pauses, so that playback doesn't jump.
- A failure is remembered per name until the app is started again; the clip shows why.
- **Export:** `ExportController::blocker` says "Still preparing 2 clips…"; if Export is pressed, it starts by itself when they are ready. After a failure: "One clip could not be stabilised: …", with "Export with the original", which puts the clip into `use_original`.
- **A waiting export exports the project as it was at the click** (decided by the user). The click captures the whole `ExportRequest`: document, destination and `use_original`. Later edits and undo change neither the export nor what it waits for. Until it ends, the clips of the captured document count as needed: `MadeFilesMaker` makes their files even if the open project no longer needs them, and the cache doesn't delete them. Its map is made from the captured document when it starts. While it waits, the button is "Cancel", so there is never a second one; cancelling, opening another project or quitting drops it, and it never starts later.
- **Smooth slow motion on a Mac that can't make it** (a project from another Mac; decided by the user): the export does **not** go ahead with ordinary slow motion. `blocker` says "Smooth slow motion needs macOS 15.4. Switch it off for 2 clips to export", without "Export with the original", and a click selects these clips. Nothing waits. Only clips whose recipe would have a `smooth=` count: a setting that changes nothing, such as at full speed, blocks nothing (R2-3). The preview shows the ordinary pictures with everything else from the recipe, such as stabilising, and the clip has a note.

### 4.5 Voice

`src/processing/voice.hpp/.cpp`: the Audio Unit `kAudioUnitSubType_AUSoundIsolation` (macOS 13), called directly with a render callback; `AVAudioEngine`, as first planned, isn't needed for one unit. Parameters: `kAUSoundIsolationParam_SoundToIsolate` = voice, `kAUSoundIsolationParam_WetDryMixPercent` = the percent.

Tried on 2026-12-30 with a spoken sentence, a hum of 220 Hz and white noise: 5.9 s took 0.09 s; the mean level in the pauses fell from 1493 to 16 (of 32768); speech stayed. **The result is late** by the unit's `latency`, 56.4 ms here. Read `latency` each time, throw away that much at the start and feed as much silence at the end; the length must stay the same to the sample.

Reading with `SoundReader`, the mean of both channels in, the result on both channels out, so the clip becomes mono also at 20 %; that is meant; blocks of 4096. Not tried: music under speech, echo, wind; two channels at once. Check these by ear in this step and write down for which the agent may promise something.

### 4.6 Stabilising

`src/processing/stabilise.hpp/.mm`; the calculation in `camera_path.hpp/.cpp`, without Apple headers and tested on its own.

1. **Movement from picture to picture:** pictures 960 wide, gray; `VNHomographicImageRegistrationRequest` (17 ms per pair at 1920 × 1080). From the matrix take shift, angle and size at the picture's middle; the rest is dropped. A new part, smoothed on its own, begins where the shift is over 15 % of the width (a whip) or at a cut. Cuts are found with `scdet=threshold=10` in the same run, as `shots.cpp` does; the layer `shots` isn't available here (`processing` may not include `footage`) and may come later than the file. If Vision fails for a pair, it counts as no movement and no new part begins; if over a fifth of the pairs fail, making the file fails: "can't be stabilised".
2. **Path:** sums of shift, angle and logarithm of the size: `P(i)`.
3. **Calm path:** a Gaussian mean over ±3σ, `σ = 0.2 + 1.8·a` seconds, `a = stabilise_percent / 100`; at the ends of a part, mirrored at the last value (`2·P(end) − P(end − i)`).
4. **Correction** `K(i) = calm − raw`. All pictures are enlarged by the same `z = 1 + 0.25·a`, whatever the shaking is (decided by the user). So the size never jumps where a stabilised clip is split or trimmed. At 50 % this cuts off 11 % of the width and height, at 100 % a fifth. Where that isn't enough to hide the edges, `K(i)` is made smaller by the largest factor under 1 that fits, and these factors are smoothed over ±0.5 s by taking the least in the window and then the mean.
5. **Drawing:** Core Image with Metal, `CIAffineTransform`, Lanczos not needed, `workingColorSpace` null so that no colours are converted; from and to `CVPixelBuffer` (§4.2).
6. **Two runs:** the calm path needs all movements first. So the range is read twice, both times with the filters that come before (deinterlace, noise): once to measure, once to draw. Each is half of the progress.

Compare once with `deshake` on the same clips. Expected speed about 25 ms per picture; if over 60 ms at 4K, measure the movement on every second picture. **Measured:** 26 ms at 1080p, 77 to 80 ms at 4K, and still every picture is measured: at 4K the time goes into reading and encoding.

### 4.7 Noise and slow motion

- **Interlacing:** `bwdif=mode=send_frame:deint=interlaced` through `run_filters`.
- **Noise:** `atadenoise=0a={A}:0b={2A}:1a={A}:1b={2A}:2a={A}:2b={2A}:s=9` with `A = 0.008 + 0.00072·p`, `p` the percent. Under 0.008 the filter rounds down to nothing at 8 bits. Check at 30, 60 and 100 with real dark footage; the numbers may be tuned. For 10 bits it works directly.
- **Slow motion:** `VTFrameProcessor` with frame rate conversion (`VTFrameRateConversionConfiguration`, macOS 15.4 and later). How many pictures: §4.1. `isSupported` decides, on macOS 15.4 to 25 under its older name `processorSupported`, asked for with `respondsToSelector`; the app is built for macOS 13, so everything behind `@available`. On older systems the switch is off and says "Needs macOS 15.4". **Nothing of this has been tried.** Begin with a small program that measures speed and looks at the result with 1080p60 and 4K30; if a second of source takes over 10 s, or arms and legs dissolve, leave it out and write that down.
- At a cut inside the file (`scdet`, as in §4.6) no pictures in between are made: the earlier one is repeated.

### 4.8 Operation, agent, window

**`set_processing`:** `clip_ids` (1 to 500), the five fields. 0 or `false` takes one away; a field that is left out stays.

| Rule | When |
|---|---|
| `property_not_applicable` | a field for pictures on an audio track or a still; `isolate_voice_percent` on a file without sound |
| `not_on_this_mac` (new) | `smooth_motion` where it isn't available. The operation can't ask the system: `EditContext` gets `bool can_smooth_motion`. Only switching it on is refused, and only for clips that don't have it. **Who sets it** (R2-1): `Project::set_can_smooth_motion`, false until `EditorSession` says what the Mac can; `Project::commit` and `EditorSession::context()`, which also reaches the agent, pass it on, and `editor-cli` asks the system. `replay_group` (`apply_group.cpp`) sets it to true, because what it repeats was checked before. |
| `nothing_to_change` | no field, or no difference |

A split, a copy and a trim keep the field. `properties_view.cpp` shows it. Taking away (0 or `false`) is never refused, whatever the clip is. **Other places:** `copy_properties.cpp` copies named fields: the voice goes with `sound`, the picture fields with `look`. What the other clip can't have is left out and the rest is copied (R2-4): picture fields on stills and audio tracks, the voice of a file without sound, and smooth motion that would be new to the clip where the Mac can't make it. `replace_clip` does the same for the new file. One function says what fits: `fitting_processing` in `src/operations/support/processing_common`. `has_video_properties` counts the four picture fields, not the voice. `describe.cpp` gets a sentence; the tests that count operations and tools, and the schema snapshot, change.

**Agent:** the prompt gets "Files made from originals": stabilising for shaky footage (50; 80 if asked for "completely calm"; at 50 it cuts off a ninth of the width and height, at 100 a fifth); `isolate_voice_percent` 100 for heavy noise, wind or music behind speech, but, only if plan 25 is built, its `reduce_noise` ([there](25-sound.md)) for a little noise; `smooth_motion` with slow motion. "They are made in the background; say that it takes a while." `view_frames` shows the original. The answer of the tool is that of every operation. `evals/support/document.py`: `Processing`. New cases, next free numbers: "The first clip is shaky, fix that" (only `stabilise_percent` on the first clip); "One can hardly hear the speaker over the wind" (`isolate_voice_percent` or, with plan 25, `reduce_noise` on all speech clips; nothing cut).

**Window:** in `ClipProperties.qml` a block "Improve": Stabilise, Reduce picture noise, Isolate the voice (slider each, 0 = off), Deinterlace, Smooth slow motion (switches). The last is shown under 100 %, and always if it is set, so that it can be taken away at any speed and on any Mac (R2-3); it can be switched on only where the Mac can make it. While it is being made: a thin progress bar on the clip block and "Preparing, 40 %" in the panel. Settings: how much the cache holds, its limit (5, 10, 20, 50 or 100 GB; usually 20) and "Empty now", which leaves the files of the open project and of a running export, and says so.

### 4.8a Masks on a stabilised clip

Masks and faces (plan 28) are measured in the original, and stabilising moves the picture. A blur would lie beside its face. Agreed with the user: a clip has either stabilising or masks that move, never both.

**When to build it:** as soon as part 1 of [plan 28](28-masks-and-tracking.md) and `set_processing` are both there; whichever comes second builds it, with its tests. What concerns `blur_faces` and `follow_face` comes with the second of part 4 and `set_processing`.

- **What moves:** `bool moves(const Mask&)` in `src/document/masks.*`: an area with more than one place, or `searched`.
- **The check:** `check_steady(op, field, clips)` in `src/operations/support/`, called at the end of `set_processing` (field `stabilise_percent`), `set_mask` (`mask`) and `copy_properties` (`parts`) with the clips they changed. It refuses if one of them has `stabilise_percent` and a mask that moves, its own or that of an effect, **also a switched-off one**, because `set_effects` can switch it on. Only the result counts, so the order of the parts in `copy_properties` doesn't matter.
- **Rule `mask_moves_when_stabilised`** (new). The whole operation is refused, and the message names all clips concerned and the way out. From `set_processing`: "c1, c4 have masks that move; remove them first (blurred faces: blur_faces with remove), or leave these clips out". From `set_mask`: "c1 is stabilised; set stabilise_percent to 0 first". From `copy_properties`: "c1 would be stabilised and have a mask that moves". A sentence in `describe.cpp`.
- Not in `validate_document`, whose error ends the agent's whole run. No other operation can make the pair: `split_clip`, `trim_clip`, `copy_items`, `join_clips` and `set_effects` only keep what a clip has, and `replace_clip` turns moving areas into still ones.
- **`blur_faces`:** stabilised clips get nothing, all others are done, and the answer names the ones left out: "c4 is stabilised, its faces can still be seen". If all are stabilised, there is no edit.
- **`follow_face`** works on a stabilised clip, because its keyframes are ordinary ones that can't be told from others. But the face can be off: see below. The answer gets the note "c1 is stabilised, so the face may stand beside its place; please check".
- **Masks that stand still are allowed.** For a crop that is right. But an area over something in the picture, such as a number plate, can lie beside it.

**By how much:** the picture is `z = 1 + 0.25·a` times as large, and is shifted by up to `(z − 1)/2` of its width. Together a thing moves by about `stabilise_percent / 4` percent of the picture's width or height at most: 12.5 at 50, 25 at 100. Corrections of angle and size can add a little. In a vertical crop of a wide video, drawn 3.16 times as wide as the canvas, the shift alone is up to 20 % of the canvas at 50.

**Prompt:** these sentences: "Stabilising moves things in the picture by up to about a quarter of its strength, in percent of the picture. On a stabilised clip make the area of an effect over something in the picture larger by that much on each side, also if you stabilise afterwards, and ask the user to check it; view_frames shows the original." And: "Blurred faces and stabilising don't go together; ask which one matters more if the user wants both. If a clip follows a face and is stabilised afterwards, say that the face may stand beside its place."

**Window:** the slider "Stabilise" is disabled if a selected clip has a mask that moves: "Not together with blurred faces or moving masks". If an effect has an area that stands still (not a person, [plan 31](31-cut-out-persons.md), whose outline fits), the line under the slider says "Check the areas of effects: the picture moves". "Blur faces" and "Follow the face" show the notes above.

**Tests** (`tests/cases/operations/`): a mask with two places, and one with `searched`, each before and after stabilising: refused; one place: allowed; a switched-off effect with two places: refused; `copy_properties` from a stabilised clip with `look` to one with blurred faces: refused; from a stabilised clip with a still mask with `look` and `effects` to one with blurred faces: works, because both are replaced; 40 clips in `set_processing`, of which one has blurred faces: refused, and named; the same 40 without it: works; after `stabilise_percent` 0, or after `blur_faces` with `remove`, it works. `blur_faces` on 40 clips, one stabilised: 39 are done, one is named; on one stabilised clip: no edit. `follow_face` on a stabilised clip: the note.

### 4.9 Tests

| Test | Expected |
|---|---|
| `made_range` of 12 300-17 800 in a file of 60 s, without transitions | 10 000-20 000 |
| of 12 000-18 000 with 3000 before and after (dissolves of 6 s) | 0-30 000 |
| of 1000-9000 in 60 s | 0-20 000 (11 000 goes up to 20 000) |
| of 55 000-58 000 in 58 500 ms | 50 000-58 500 |
| `recipe_of` | the same text for the same fields; no `smooth` at 100 %, with 240 fps at 50 % in 60, or where it can't be made; 59.94 fps at 50 % in 60: `smooth=2`; 30 fps at 50 % in 60: `smooth=4` |
| a file of 59.94 fps, range from 10 000 | `starts_at_ms` 10 010; the preview shows the right picture, also after the cache is opened anew |
| a clip slipped out of its made range, then split | the original at once; both halves use their file if there is one |
| name | the same after the file is moved, another after one byte at its end changes |
| a clip with a made file whose pictures are inverted (made in the test with `negate`), start 10 000 | preview and export show the inverted picture of exactly the right frame, at the in point, in the middle and at the end |
| `make`, stopped half way | no file, no `.part` |
| `trim` | the longest unused goes first, those in use stay |
| voice on a short spoken sentence (a new fixture; say where it comes from) | as many samples as the range asked for; its loudest place is where it was, ±2 ms (skipped where the unit is missing, as on GitHub's machines). Not with a click: the unit removes it. |
| export without a made file | an error that names the clip; with `use_original` it goes ahead; a switched-off clip doesn't matter |
| export pressed while files are prepared, then the strength changed or the clip deleted | the document of the click is exported, with its files |
| a waiting export is cancelled, or another project opened | it never starts |
| export with `smooth_motion` where it can't be made | refused, also with `use_original`; after switching it off it goes ahead |
| `camera_path` with a still camera, `a` 0.5 | no correction, `z` = 1.125 |
| one failed pair; 21 of 100 failed | one part; an error |
| a textured picture moved by known amounts, stabilised as a file | it moves less than before; this finds a wrong sign or scale (skipped where Vision is missing) |
| a still scene in HLG before and after stabilising | the same colours ±2 apart from the enlargement |
| a path going steadily to the right | no correction away from the ends (within 0.1 pixel): a wanted pan stays |
| shaking ±10 pixels at 6 Hz, `a` 0.5 | what is left is under 1 pixel, more than 3.3 s from the ends |
| a shift of 20 % in one step | two parts |
| deinterlacing a small committed file (made with the `ffmpeg` tool and marked as interlaced, named in `tests/AGENTS.md`; the filter `interlace` is GPL and not in our build) | the same number of pictures, closer to the original |
| the operation | cases for each rule; a split keeps it |

`σ` at `a` 0.5 is 1.1 s: a movement of 6 Hz is gone by a factor far over 1000, one of a pan stays.

**By hand:** a shaky phone clip while walking; speech in a street; slow motion of a person running; close the app in the middle of the work and open it again; change the strength while it is being made; export at once. **Measure** minutes of work per minute of source at 1080p60 and 4K60 for each recipe, and the size of the files.

### 4.10 Documents

`plans/results/29-files-from-originals.md`; `DECISIONS.md`, next free numbers: "Made files are a cache, the document holds the recipe", "A folder `processing/`" (D-021 asks for this); `AGENTS.md` and `CLAUDE.md` of the new folder, the AGENTS.md of the changed ones, and the list of folders in the root's; the catalog's "Now" column and stage table; [README.md](README.md). Then this file moves to `plans/completed/`.

### 4.11 Where the code differs from the plan

- `made_needs` in `src/document/` says which clips need a file. The export asks it, because it may not include `processing/`.
- `MadeCache` also has `learn` (reads an original's ends, on the maker's thread), `name` and `size`.
- The colours of every picture are tagged before it is encoded, not only for Core Image: HLG at 10 bits failed to encode without.
- At both ends of a part the calm path meets the real one (the mirroring of §4.6 does that), so the first and last second are calmed less. Mostly it lies in the 2 s that the file has more than the clip.
- `editor-cli make` makes one file by hand, for measuring.
- The agent's prompt doesn't name `reduce_noise`, because plan 25 isn't built here.

## 5. Risks

| Risk | What to do |
|---|---|
| Stabilising moves the picture away under masks and faces (plan 28) | Masks that move are refused on such a clip (§4.8a) |
| Vision's registration fails on dark or blurred pictures | Such pairs count as no movement; if over a fifth fail, the clip says that it can't be stabilised (§4.6) |
| The fixed enlargement cuts off picture that a calm clip needn't lose | Said in the window; a lower strength cuts off less |
| Making files makes the Mac hot and the preview stutter | The thread has the quality of service "utility"; pause while playing if `falling_behind()` |
| Encoding again costs quality | Quality 80 HEVC; compare one export with and without `picture_noise_percent` 1. If it is visible: ProRes in the cache. |
| Apple's units change with macOS | The version of the maker is in the name; raise it when results differ |

## 6. Decisions

**Decided by the user on 2027-01-01** (from [round 1](critiques/29-files-from-originals-goldfish-round-1.md)):

- **Stabilising uses one fixed enlargement** that depends only on the strength (§4.6).
- **No export with ordinary slow motion instead of smooth** on a Mac that can't make it: the export is refused until the user switches it off (§4.4).
- **A waiting export uses the project as it was when Export was clicked,** not as it is when the files are ready (§4.4). From [round 2](critiques/29-files-from-originals-goldfish-round-2.md), R2-2.
- **A cache of 20 GB,** which can be changed in the settings (§4.2, §4.8).
- **Smooth slow motion only on macOS 15.4 or later,** and only if the first test is good.
- **Stabilising and masks that move, so also blurred faces, exclude each other** in the first version. `blur_faces` leaves stabilised clips out and names them; following a face only gets a note (§4.8a). From [round 1 of plan 31](critiques/31-cut-out-persons-goldfish-round-1.md), accepted by the user.
- **The export waits** for files that aren't ready.
- **Changing people's voices or faces isn't part of this.** The catalog asks for a rule about consent first.

**Decided while building, not confirmed by the user** (2027-01-02; the recommendations of [round 2](critiques/29-files-from-originals-goldfish-round-2.md)):

- **R2-1: the project knows what the Mac can** and refuses to switch smooth slow motion on where it can't be made; repeating an accepted proposal doesn't ask (§4.8).
- **R2-3: a setting for smooth slow motion can always be seen and taken away.** It blocks an export only where it would change the picture (§4.4, §4.8).
- **R2-4: copying leaves out what the other clip can't have** and doesn't refuse the rest (§4.8, D-P29-3).
- **Stabilising measures every picture at 4K too**, although it takes longer than the limit of §4.6, because leaving out measurements would save little ([results](results/29-files-from-originals.md)).
- **The scale for picture noise stays as planned**, without a check on real dark footage.
