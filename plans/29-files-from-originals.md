# 29: Files made from originals

Stage I of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | The user confirms the proposals in §6. No other plan. |
| next_action | Goldfish review in a fresh session |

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
2. **The files are a cache** in `~/Library/Caches`. They can be deleted at any time and are made again. So the project file needs no new table, and a project moved to another Mac works.
3. **A made file has the times of the original,** moved by a known start. So nothing in the document, the operations or the playback rules changes; only the engine opens another file.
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
| 5 | Operation, agent, window (§4.8), documents (§4.10) |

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
/// Canonical text of the fields that matter for this kind, or empty: "deinterlace;stabilise=50".
std::string recipe_of(const Clip&, MadeKind);
struct MadeRange { Ms start_ms = 0; Ms end_ms = 0; };
/// The clip's source range with 2 s more on both sides, then outwards to full 10 s, within the file.
MadeRange made_range(const Clip&, Ms asset_duration_ms);
```

Several fields of one kind make one file, in the order: deinterlace, noise, stabilise, more pictures. `smooth_motion` only counts if `speed_percent` is under 100; otherwise `recipe_of` leaves it out. The rounding of the range means that small trims need no new file.

### 4.2 The cache

New folder `src/processing/` (library `processing`; may include `document` and `media`; `app` and `cli` may include it: a new line in `tests/layers_test.cpp` and a decision).

`made_files.hpp/.cpp`:

```cpp
struct MadeRequest { std::filesystem::path original; std::string recipe; MadeKind kind; MadeRange range; };
struct MadeFile { std::filesystem::path path; Ms starts_at_ms = 0; };   // the original's time at its time 0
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

- **Name:** SHA-256 (CommonCrypto) of: size and change time of the original, its first and last 64 KB, recipe, range, and the version number of the maker (a constant per recipe; raise it when the result changes). Not the path, so a moved file keeps its made files. Ending `.mp4` or `.m4a`.
- **Folder:** `QStandardPaths::CacheLocation` + `/made`; at most 20 GB, trimmed at the start of the app and after each file.
- **Pictures:** HEVC with `hevc_videotoolbox`, quality 80, the original's size, upright, rate and times; 10 bits with the same colour tags if the original has 10 bits (HLG, PQ), otherwise 8. A key frame every 500 ms, so that jumps are quick. Times go into the file as they are (variable rates stay variable).
- **Sound:** ALAC, 48 kHz, stereo.
- Before the start: free disk space must be twice what is expected (30 MB per second at 4K, 8 at 1080p), or an error that says so.

### 4.3 Engine and export

- `src/engine/preview.hpp`: `struct MadeFiles { std::optional<MadeFile> picture, sound; }` and `using MadeByClip = std::map<std::string, MadeFiles>`. `MadeFile` is a plain struct; put it into `src/media/`, so that the engine doesn't depend on `processing/`. `Preview::set_project` and `ExportRequest` get a `MadeByClip`.
- **Pictures:** where `SourcePool::get` and `ExactPictures::get` open the asset's file, they take the made one. `Preview::prepare_upcoming` opens the files of clips that begin soon and must take it too. The time asked for is `frame_time_us(source_frame, rate)` minus `starts_at_ms`. With `smooth_motion` the file has more pictures than the original, so the exact source time (`VideoLayer.source_ms`; plan 21 adds it, otherwise add it here) is asked for instead of the frame's time. The rotation is 0 for made files.
- **Sound:** `Mixer` gets the path and the start per clip instead of per asset. Its list of idle readers is by path then.
- If a file is missing or can't be opened, the original is used in the preview; in the export it is an error.
- `scene_at`, `audio_plan`, `covers` and everything in `playback/` stay as they are.

### 4.4 Making them in the background

New `src/app/background/maker.hpp/.cpp`, `MadeFilesMaker`, built like `Indexer`: one thread, one file at a time, starts by itself when the document changes, stops at the end of the app.

- What is needed: for every clip in the document (also those of a proposal) with a recipe, unless `find` has it. Order: the selected clip, then those nearest after the playhead, then the rest. The indexer goes first if both have work on the same file, because it is what the agent waits for.
- When a recipe or range changes while its file is being made, the work is stopped if no clip needs the old one.
- When a file is ready: `Preview::set_project` with the new map, at the same playhead. If it is playing, wait until it pauses, so that playback doesn't jump.
- A failure is remembered per name until the app is started again; the clip shows why.
- **Export:** `ExportController::blocker` says "Still preparing 2 clips…"; the button starts by itself when they are ready, if it was pressed. After a failure: "One clip could not be stabilised: …", with "Export with the original".

### 4.5 Voice

`src/processing/voice.hpp/.mm`: `AVAudioEngine` in manual offline mode with the Audio Unit `kAudioUnitSubType_AUSoundIsolation` (macOS 13). Parameters: `kAUSoundIsolationParam_SoundToIsolate` = voice, `kAUSoundIsolationParam_WetDryMixPercent` = the percent.

Tried on 2026-12-30 with a spoken sentence, a hum of 220 Hz and white noise: 5.9 s took 0.09 s; the mean level in the pauses fell from 1493 to 16 (of 32768); speech stayed. **The result is late** by the unit's `latency`, 56.4 ms here. Read `latency` each time, throw away that much at the start and feed as much silence at the end; the length must stay the same to the sample.

Reading with `SoundReader`, the mean of both channels in, the result on both channels out; blocks of 4096. Not tried: music under speech, echo, wind; two channels at once. Check these by ear in this step and write down for which the agent may promise something.

### 4.6 Stabilising

`src/processing/stabilise.hpp/.mm`; the calculation in `camera_path.hpp/.cpp`, without Apple headers and tested on its own.

1. **Movement from picture to picture:** pictures 960 wide, gray; `VNHomographicImageRegistrationRequest` (17 ms per pair at 1920 × 1080). From the matrix take shift, angle and size at the picture's middle; the rest is dropped. If Vision fails or the shift is over 15 % of the width: a new part begins (a cut or a whip), smoothed on its own.
2. **Path:** sums of shift, angle and logarithm of the size: `P(i)`.
3. **Calm path:** a Gaussian mean over ±3σ, `σ = 0.2 + 1.8·a` seconds, `a = stabilise_percent / 100`; at the ends of a part, mirrored at the last value (`2·P(end) − P(end − i)`).
4. **Correction** `K(i) = calm − raw`. All pictures of a part are enlarged by the same `z`: the smallest at which no edge shows in any picture, at most `1 + 0.25·a`. Where that isn't enough, `K(i)` is made smaller by the largest factor under 1 that fits, and these factors are smoothed over ±0.5 s by taking the least in the window and then the mean.
5. **Drawing:** Core Image with Metal, `CIAffineTransform`, Lanczos not needed, `workingColorSpace` null so that no colours are converted; from and to `CVPixelBuffer` in the decoder's format.

Compare once with `deshake` on the same clips. Expected speed about 25 ms per picture; if over 60 ms at 4K, measure the movement on every second picture.

### 4.7 Noise and slow motion

- **Interlacing:** `bwdif=mode=send_frame:deint=interlaced` through `run_filters`.
- **Noise:** `atadenoise=0a={0.0008·p}:0b={0.0016·p}:1a={0.0008·p}:1b={0.0016·p}:2a={0.0008·p}:2b={0.0016·p}:s=9`, `p` the percent. Check at 30, 60 and 100 with real dark footage; the numbers may be tuned. For 10 bits it works directly.
- **Slow motion:** `VTFrameProcessor` with frame rate conversion (`VTFrameRateConversionConfiguration`, macOS 15.4 and later). Under 50 % speed 4 times the pictures, from 50 to 99 % twice. `respondsTo` and `isSupported` decide; the app is built for macOS 13, so everything behind `@available`. On older systems the switch is off and says "Needs macOS 15.4". **Nothing of this has been tried.** Begin with a small program that measures speed and looks at the result with 1080p60 and 4K30; if a second of source takes over 10 s, or arms and legs dissolve, leave it out and write that down.
- At a cut inside the file (layer `shots`, or a large difference between pictures) no pictures in between are made: the earlier one is repeated.

### 4.8 Operation, agent, window

**`set_processing`:** `clip_ids` (1 to 500), the five fields. 0 or `false` takes one away; a field that is left out stays.

| Rule | When |
|---|---|
| `property_not_applicable` | a field for pictures on an audio track or a still; `isolate_voice_percent` on a file without sound |
| `not_on_this_mac` (new) | `smooth_motion` where it isn't available. The operation can't ask the system: `EditContext` gets `bool can_smooth_motion`. |
| `nothing_to_change` | no field, or no difference |

A split, a copy and a trim keep the field. `properties_view.cpp` shows it.

**Agent:** the prompt gets "Files made from originals": stabilising for shaky footage (50; 80 if asked for "completely calm"; it cuts off up to a quarter of the picture); `isolate_voice_percent` 100 for heavy noise, wind or music behind speech, but `reduce_noise` of [plan 25](25-sound.md) for a little noise; `smooth_motion` with slow motion. "They are made in the background; say that it takes a while." `view_frames` shows the original. The answer of the tool gives the seconds of source to be worked on. `evals/support/document.py`: `Processing`. New cases, next free numbers: "The first clip is shaky, fix that" (only `stabilise_percent` on the first clip); "One can hardly hear the speaker over the wind" (`isolate_voice_percent` or, with plan 25, `reduce_noise` on all speech clips; nothing cut).

**Window:** in `ClipProperties.qml` a block "Improve": Stabilise, Reduce picture noise, Isolate the voice (slider each, 0 = off), Deinterlace, Smooth slow motion (switches; the last only under 100 %). While it is being made: a thin progress bar on the clip block and "Preparing, 40 %" in the panel. Settings: how much the cache holds, "Empty now".

### 4.9 Tests

| Test | Expected |
|---|---|
| `made_range` of 12 300-17 800 in a file of 60 s | 10 000-20 000 |
| of 1000-9000 in 60 s | 0-20 000 (11 000 goes up to 20 000) |
| of 55 000-58 000 in 58 500 ms | 50 000-58 500 |
| `recipe_of` | the same text for the same fields; without `smooth_motion` at 100 % |
| name | the same after the file is moved, another after one byte at its end changes |
| a clip with a made file whose pictures are inverted (made in the test with `negate`), start 10 000 | preview and export show the inverted picture of exactly the right frame, at the in point, in the middle and at the end |
| `make`, stopped half way | no file, no `.part` |
| `trim` | the longest unused goes first, those in use stay |
| voice on `sound.m4a` | as many samples as the original; a click at 1.000 s is there ±2 ms (skipped where the unit is missing, as on GitHub's machines) |
| `camera_path` with a still camera | no correction, `z` = 1 |
| a path going steadily to the right | no correction away from the ends (within 0.1 pixel): a wanted pan stays |
| shaking ±10 pixels at 6 Hz, `a` 0.5 | what is left is under 1 pixel |
| a shift of 20 % in one step | two parts |
| deinterlacing a file made with FFmpeg's `interlace` | the same number of pictures, closer to the original |
| the operation | cases for each rule; a split keeps it |

`σ` at `a` 0.5 is 1.1 s: a movement of 6 Hz is gone by a factor far over 1000, one of a pan stays.

**By hand:** a shaky phone clip while walking; speech in a street; slow motion of a person running; close the app in the middle of the work and open it again; change the strength while it is being made; export at once. **Measure** minutes of work per minute of source at 1080p60 and 4K60 for each recipe, and the size of the files.

### 4.10 Documents

`plans/results/29-files-from-originals.md`; `DECISIONS.md`, next free numbers: "Made files are a cache, the document holds the recipe", "A folder `processing/`" (D-021 asks for this); `AGENTS.md` and `CLAUDE.md` of the new folder, the AGENTS.md of the changed ones, and the list of folders in the root's; the catalog's "Now" column and stage table; [README.md](README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Vision's registration fails on dark or blurred pictures | Such pairs count as no movement; if over a fifth fail, the clip says that it can't be stabilised |
| Making files makes the Mac hot and the preview stutter | The thread has the quality of service "utility"; pause while playing if `falling_behind()` |
| Encoding again costs quality | Quality 80 HEVC; compare one export with and without `picture_noise_percent` 1. If it is visible: ProRes in the cache. |
| Apple's units change with macOS | The version of the maker is in the name; raise it when results differ |

## 6. Proposals to confirm

1. **Slow motion only on macOS 15.4 or later,** and only if the first test is good.
2. **A cache of 20 GB,** emptied by age.
3. **The export waits** for files that aren't ready.
4. **Changing people's voices or faces isn't part of this.** The catalog asks for a rule about consent first.
