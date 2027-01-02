# Editing catalog: what production editors can do

## Plan tracking

| Field | Value |
|---|---|
| kind | roadmap |
| status | draft |
| goldfish | not-applicable |
| reviewed_revision | not-recorded |
| review_evidence | Not applicable: a reference list, not a spec |
| blocked_by | none |
| next_action | The user confirms the proposals of the first plan to build (see [Stages](#stages)), then its goldfish review |

Researched on 2026-12-29. This is the full list of edits; [capability-roadmap.md](capability-roadmap.md) stays the shorter tracker of what comes next. Refer to entries by ID (`TIM-5`). Update the "Now" column when an edit ships.

**424 kinds of edits in 22 groups.** One entry is something a user would ask for; many hold a family (all wipes are one entry).

| Now | Meaning | Edits |
|---|---|---|
| ✅ | In the app | 91 |
| 🔨 | Built in the working tree on 2026-12-29 ([plan 10](10-editing-toolkit.md)), not committed | 30 |
| 🟡 | Partly there, or possible by hand in several steps | 78 |
| ⬜ | Missing | 225 |

## 1. Why the app would still feel limited after plan 10

Plan 10 adds looks one at a time: each is its own field on a clip, its own line in the shader and its own slider. That is right for the basics (speed, position, volume). It doesn't scale to the 75 missing edits below that need an effect. A clip also couldn't have the same effect twice, change the order, or limit one to a part of the picture.

Production editors have few mechanisms and many presets on top of them. So the way out is not a longer list of effects but the mechanisms that make the next effect cheap. "Needs first" in the list names them:

| Foundation | What it is | Size | Missing edits that need it | …and nothing else |
|---|---|---|---|---|
| **Effect list per clip** | An ordered list of effects on a clip, each with settings, on/off and an optional time range, drawn by one chain of shaders | L | 75 | 49 |
| **More analysis** | New layers in the footage index: levels, speakers, sharpness, sync | M | 39 | 15 |
| **Keyframes** | Plan 10 M4 for five properties; then every property and effect value, with free curves | M | 30 | 12 |
| **Rich text** | Free placement, fonts, outline, styles, and times for single words | M | 30 | 17 |
| **Sound chain** | Effects, pan and automation per clip and track, buses, a master with a limiter | L | 29 | 20 |
| **Files made from originals** | A cached new file (stabilised, denoised, voice only) that a clip uses in place of the original | M | 28 | 27 |
| **Masks and mattes** | A shape or a picture that says where an effect or clip shows | L | 21 | 6 |
| **Links and markers** | Links, groups, markers, in/out marks, labels: things in the document that are not clips | M | 21 | 14 |
| **Tracking and recognition** | Faces, people and objects found in each frame, and their paths | L | 20 | 4 |
| **Output options** | Size, format, range, captions and versions at export | M | 20 | 16 |
| **Pictures and generated layers** | Clips without a video file: photos, solids, shapes, animated graphics; transparency | M | 19 | 11 |
| **Presets** | Saved, named settings, for the user and the agent: styles, effect chains, templates | S | 19 | 5 |
| **Models that make media** | A provider for speech, pictures, video or music, with cost and consent | L | 18 | 17 |
| **General transitions** | A transition gets both pictures and a shader, not only opacity | M | 17 | 15 |
| **Nested timelines** | A timeline used as a clip: compound clips, multicam, versions, adjustment layers | L | 12 | 7 |
| **Time map** | Which source time plays at each moment: ramps, reverse, freeze; and sound that keeps its pitch | L | 10 | 7 |
| **3D space** | Camera, lights and depth between layers | L | 7 | 5 |
| **Colour management** | More than 8 bits, log, wide colour, HDR, from decoding to export | L | 5 | 4 |

An edit can need several, so the columns don't add up. The last column counts edits that wait for this one alone. **29 more edits need none of them:** they are ordinary operations or parts of the window. Sizes are rough guesses: S, M or L.

## 2. Recommendation

Not decided. Each step has a spec of its own:

### Stages

Nine plans, one per stage. Each can be reviewed and built on its own as far as "Needs" allows. Plans 21 to 24 are built; the status is in each plan and in [README.md](README.md).

| Stage | Plan | Brings | Needs |
|---|---|---|---|
| A | [21: Effect list](completed/21-effect-list.md) | 25 effects per clip, in any order (built) | – |
| B | [22: Quick edits](completed/22-quick-edits.md) | roll, slip, slide, duplicate, copy and paste, replace, close gaps, flip, several selected, waveforms (built) | – |
| C | [23: Rich text and captions](completed/23-rich-text-and-captions.md) | fonts, outline, free place, movements; captions from the transcript (built) | – |
| D | [24: Pictures and shapes](completed/24-pictures-and-shapes.md) | photos, logos, backgrounds, bars, arrows, progress bars (built) | – |
| E | [25: Sound](25-sound.md) | 14 sound effects, pan, ducking, loudness, limiter, sound at other speeds (built) | – |
| F | [26: Export options](26-export-options.md) | HEVC, ProRes, GIF, ranges, sizes, caption files, vertical copies (built) | C for reading caption files |
| G | [27: Transitions and time](27-transitions-and-time.md) | 17 transitions; ramps, reverse, freeze, loops (built) | A for the transitions |
| H | [28: Masks and tracking](28-masks-and-tracking.md) | crop, effects on a part, moving effects, green screen, faces; then [31: Cut out persons](31-cut-out-persons.md) (built) | A; I for persons |
| I | [29: Files made from originals](29-files-from-originals.md) | stabilising, voice isolation, picture noise, smooth slow motion (built) | – |

Several plans change the same files (`document.hpp`, `describe.cpp`, `properties_view.cpp`, `system_v4.md`, `ClipProperties.qml`, `eval_agent.py`), so build them one after the other, not at the same time. Whoever comes second adapts. **Edits that no stage covers yet:** links and markers, nested timelines, presets, more analysis (speakers, sync), models that make media, 3D, colour management; and what each plan lists as "Not included".

### Why this order

1. **Plan 10, including keyframes,** is built (2026-12-29). Much of what follows needs it.
2. **Decide on the effect list before more looks are added.** Plan 10 (§3, T1, T16) chose fields over a list and says to decide again when needed; this list is that moment. Proposal: keep fields for what every clip has once (place, opacity, volume, speed, basic colour) and put everything else in `effects`, a list on the clip. Plan 21 found one struct with four settings simpler than a struct per effect (its §3).
3. **Cheap edits without a foundation:** duplicate, copy and paste, roll, slip, slide, replace, close gaps, flip. Professionals miss them first, and each is a small operation.
4. **Rich text and captions.** The transcript with word times exists already, so captions are close, and short videos nearly always have them.
5. **Pictures and generated layers:** logos, photos, solids, shapes.
6. **Sound chain:** loudness, ducking, noise reduction, equaliser. Good sound improves talking videos more than any picture effect.
7. **Output options:** vertical versions, export of a range, caption files.
8. **General transitions**, then the **time map** (ramps, reverse, freeze).
9. **Masks**, then **tracking**: background removal, blurred faces, text behind a person.
10. **Files made from originals:** stabilising, voice isolation, slow motion.

**Later or never:** 3D space, camera RAW, HDR, broadcast and cinema delivery, 360-degree video. They are much work for few users of this app.

**Limits to keep in mind**

- **FFmpeg's filters aren't a shortcut for picture effects.** The preview and the export draw with our own Metal code, so an effect has to be written there. The filters do help with sound and with files made from originals.
- **Licences:** the app uses only the LGPL parts of FFmpeg. `vidstab` (stabilising) and `rubberband` (pitch) need a GPL build. Apple's Vision framework can find faces and people without either.
- **The agent gets worse with too many tools.** One operation that sets effects, and a tool that looks up what exists, is better than 100 tools.
- **Changing real people's faces and voices** (`FIX`, `SPK`, `GEN`) needs a rule about consent first.

## 3. The list

### CUT: Cutting and trimming

40 edits, 20 built. Main sources: Resolve, Final Cut, Avid.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| CUT-1 | Split at the playhead or a time | ✅ | – |
| CUT-2 | Trim the start or end of a clip | ✅ | – |
| CUT-3 | Ripple trim (later clips close up) | ✅ | – |
| CUT-4 | Ripple delete, extract a range | ✅ | – |
| CUT-5 | Make-room insert (later clips move away) | ✅ | – |
| CUT-6 | Move clips in time and between tracks | ✅ | – |
| CUT-7 | Snapping to edges and the playhead | ✅ | – |
| CUT-8 | Place many clips in one step | 🔨 | – |
| CUT-9 | Append to the end of the timeline | 🟡 | – |
| CUT-10 | Lift: remove a range and leave the gap | 🟡 | – |
| CUT-11 | Overwrite: put a clip over what is there | ✅ | – |
| CUT-12 | Replace: swap a clip's media, keep its place, length and effects | ✅ | – |
| CUT-13 | Fit to fill: change the speed so a source range fills a gap | 🟡 | Time map |
| CUT-14 | Place on top: put a clip on the next free track above | 🟡 | – |
| CUT-15 | Ripple overwrite: swap a clip for a longer or shorter one, the rest moves | ⬜ | – |
| CUT-16 | Three- and four-point edits with in and out marks | ⬜ | Links and markers |
| CUT-17 | Backtimed edit: line up the out points instead of the in points | ⬜ | Links and markers |
| CUT-18 | Roll: move a cut without changing the total length | ✅ | – |
| CUT-19 | Slip: other part of the source, same place and length | ✅ | – |
| CUT-20 | Slide: move a clip while its neighbours adjust | ✅ | – |
| CUT-21 | Ripple trim on several tracks at once, asymmetric trims | ⬜ | – |
| CUT-22 | Trim start or end to the playhead ("top and tail") | ✅ | – |
| CUT-23 | Extend an edit to the playhead | ✅ | – |
| CUT-24 | Trim by typing frames or a timecode | ⬜ | – |
| CUT-25 | Trim while playing (J-K-L trimming) | ⬜ | – |
| CUT-26 | Precision trim view (both sides of a cut enlarged) | ⬜ | – |
| CUT-27 | Duplicate a clip | ✅ | – |
| CUT-28 | Copy, cut and paste clips; paste-insert | 🟡 | – |
| CUT-29 | Paste only some attributes (look, sound, speed); remove attributes | 🟡 | – |
| CUT-30 | Swap two clips, or shuffle a clip along the track | ⬜ | – |
| CUT-31 | Join through edits (undo a split) | ✅ | – |
| CUT-32 | Close one gap, or all gaps in a range | ✅ | – |
| CUT-33 | Split every track at the playhead | ✅ | – |
| CUT-34 | Split at every scene change of a long file | ✅ | – |
| CUT-35 | Disable a clip without deleting it | ✅ | – |
| CUT-36 | J-cut and L-cut (sound leads or trails the picture) | ⬜ | Links and markers |
| CUT-37 | Detach the sound of a clip | ⬜ | Links and markers |
| CUT-38 | Slip sound against picture; show and repair lost sync | ⬜ | Links and markers |
| CUT-39 | Move all later clips together ("select forward") | ⬜ | – |
| CUT-40 | Subframe cuts for sound | ⬜ | – |

### STR: Tracks, structure and organising

25 edits, 6 built. Main sources: Resolve, Final Cut, Avid.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| STR-1 | Several video, audio and text tracks | ✅ | – |
| STR-2 | Add, remove, rename, reorder tracks | ✅ | – |
| STR-3 | Lock, hide, mute, sync lock | ✅ | – |
| STR-4 | Solo a track | ✅ | – |
| STR-5 | Link clips so they move together; unlink | ⬜ | Links and markers |
| STR-6 | Group and ungroup clips | ⬜ | Links and markers |
| STR-7 | Markers on clips and timeline, with name, colour, note, length | ⬜ | Links and markers |
| STR-8 | Chapters from markers | ⬜ | Links and markers |
| STR-9 | To-do markers and placeholder clips | ⬜ | Links and markers |
| STR-10 | Compound clip: many clips folded into one | ⬜ | Nested timelines |
| STR-11 | Nested timelines | ⬜ | Nested timelines |
| STR-12 | Take selector or audition: several candidates in one slot | ⬜ | Nested timelines |
| STR-13 | Adjustment layer: effects on everything below | ⬜ | Nested timelines, Effect list per clip |
| STR-14 | Multicam clip: sync cameras by sound, timecode or marks | ⬜ | Nested timelines, More analysis |
| STR-15 | Switch cameras while playing; change or roll a switch later | ⬜ | Nested timelines |
| STR-16 | Several timelines per project; duplicate a timeline as a version | ⬜ | Nested timelines |
| STR-17 | Compare two timelines or versions | 🟡 | Nested timelines |
| STR-18 | Subclips: named parts of a source file | ⬜ | Links and markers |
| STR-19 | Labels, ratings, keywords and favourites | ⬜ | Links and markers |
| STR-20 | Roles (dialogue, music, effects) that drive mixing and export | ⬜ | Links and markers, Sound chain |
| STR-21 | Bins and smart bins | ⬜ | Links and markers |
| STR-22 | Match frame: from the timeline to the source and back | ⬜ | – |
| STR-23 | Find reused footage and duplicate frames | ⬜ | – |
| STR-24 | Relink missing media | ✅ | – |
| STR-25 | Full undo history with agent edits as one step | ✅ | – |

### FRM: Framing and transform

27 edits, 5 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| FRM-1 | Position | 🔨 | – |
| FRM-2 | Scale and zoom | 🔨 | – |
| FRM-3 | Rotation | 🔨 | – |
| FRM-4 | Opacity | 🔨 | – |
| FRM-5 | Fit, fill or stretch | 🔨 | – |
| FRM-6 | Picture-in-picture | 🔨 | – |
| FRM-7 | Scale width and height separately | ⬜ | – |
| FRM-8 | Anchor point | ⬜ | – |
| FRM-9 | Flip horizontally or vertically | ✅ | – |
| FRM-10 | Crop each side, with a soft edge | ✅ | Masks and mattes |
| FRM-11 | Rounded corners and circle crop | ✅ | Masks and mattes |
| FRM-12 | Border, outline and shadow around a clip | ⬜ | Effect list per clip |
| FRM-13 | Corner pin (put a picture on a screen or sign) | ⬜ | Effect list per clip |
| FRM-14 | Tilt in 3D (pitch and yaw) | ⬜ | Effect list per clip |
| FRM-15 | Split screen, grid and collage layouts | 🟡 | – |
| FRM-16 | Blurred copy of the clip behind it (vertical in horizontal) | ⬜ | Effect list per clip |
| FRM-17 | Background colour, gradient or picture behind clips | ✅ | Pictures and generated layers |
| FRM-18 | Letterbox and cinema bars | ✅ | Pictures and generated layers |
| FRM-19 | Punch-in on emphasis | 🟡 | Keyframes |
| FRM-20 | Slow pan and zoom (Ken Burns) | 🔨 | Keyframes |
| FRM-21 | Move along a drawn path, with smooth curves | ⬜ | Keyframes |
| FRM-22 | Auto-reframe that follows the subject | ⬜ | Tracking and recognition, Keyframes |
| FRM-23 | Straighten a tilted horizon | 🟡 | More analysis |
| FRM-24 | Lens correction (fisheye, wide angle) | ⬜ | Effect list per clip |
| FRM-25 | Rolling shutter repair | ⬜ | Files made from originals |
| FRM-26 | Stabilise shaky footage; lock the camera completely | 🟡 | Files made from originals |
| FRM-27 | Safe-area guides, snapping and dragging on the preview | ⬜ | – |

### TIM: Speed and time

17 edits, 6 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| TIM-1 | Constant speed, slow or fast | 🔨 | – |
| TIM-2 | Sound at changed speed, pitch kept | ✅ | Time map, Sound chain |
| TIM-3 | Reverse | ✅ | Time map |
| TIM-4 | Freeze frame; hold the last frame | ✅ | Time map |
| TIM-5 | Speed ramps with curves | ✅ | Time map, Keyframes |
| TIM-6 | Speed ramps to the beat ("velocity edit") | ⬜ | Time map, Keyframes, More analysis |
| TIM-7 | Rewind and instant replay effects | 🟡 | Time map |
| TIM-8 | Jump cuts at an interval; time lapse from a long clip | 🟡 | Time map |
| TIM-9 | Slow motion with frame blending | ⬜ | Time map |
| TIM-10 | Slow motion with frames made by optical flow or AI | ✅ | Files made from originals |
| TIM-11 | Loop, boomerang | ✅ | Time map |
| TIM-12 | Strobe, stop motion, step printing | ⬜ | Effect list per clip |
| TIM-13 | Echo and motion trails | ⬜ | Effect list per clip |
| TIM-14 | Motion blur added to movement | ⬜ | Files made from originals |
| TIM-15 | Change speed without touching the clips behind it | 🔨 | – |
| TIM-16 | Conform frame rates (24, 25, 30, 60); reinterpret footage | 🟡 | – |
| TIM-17 | Remove flicker and duplicate frames | ⬜ | Files made from originals |

### TRN: Transitions

25 edits, 4 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| TRN-1 | Cross dissolve | 🔨 | – |
| TRN-2 | Dip to black | 🔨 | – |
| TRN-3 | Dip to white, flash | 🔨 | – |
| TRN-4 | Dip to any colour | ✅ | General transitions |
| TRN-5 | Audio crossfade | 🔨 | – |
| TRN-6 | Choose the fade curve; start, centre or end at the cut | 🟡 | General transitions |
| TRN-7 | Additive, film and blur dissolve | ✅ | General transitions |
| TRN-8 | Wipes: straight, clock, edge, barn door, bands, blinds | 🟡 | General transitions |
| TRN-9 | Shape wipes: iris, circle, diamond, star, heart | 🟡 | General transitions |
| TRN-10 | Gradient or picture-driven (luma) wipe | 🟡 | General transitions |
| TRN-11 | Push, slide, cover, split | 🟡 | General transitions |
| TRN-12 | Whip pan with motion blur | ✅ | General transitions |
| TRN-13 | Zoom in or out through the cut | ✅ | General transitions |
| TRN-14 | Spin, roll and flip | 🟡 | General transitions |
| TRN-15 | Stretch, warp and liquid | ⬜ | General transitions |
| TRN-16 | Glitch, VHS damage, RGB split | 🟡 | General transitions |
| TRN-17 | Light leak, film burn, glow flash, burn away | 🟡 | General transitions |
| TRN-18 | Page peel, cube and other 3D | ⬜ | General transitions |
| TRN-19 | Masked reveal: an object wipes the next shot in | ⬜ | General transitions, Masks and mattes |
| TRN-20 | Matte or stinger transition from a video file with transparency | ⬜ | General transitions, Pictures and generated layers |
| TRN-21 | Smooth cut that hides a jump cut in an interview | ⬜ | Files made from originals |
| TRN-22 | Morph or match cut between similar shapes | ⬜ | Files made from originals |
| TRN-23 | Transitions on titles and graphics | ⬜ | General transitions |
| TRN-24 | Apply one transition to many cuts | 🔨 | – |
| TRN-25 | Save a favourite; default transition | ⬜ | Presets |

### COR: Colour correction

31 edits, 4 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| COR-1 | Brightness | 🔨 | – |
| COR-2 | Contrast | 🔨 | – |
| COR-3 | Saturation | 🔨 | – |
| COR-4 | Temperature (warmth) | 🔨 | – |
| COR-5 | Tint (green to magenta) | ✅ | Effect list per clip |
| COR-6 | Exposure in stops | ✅ | Effect list per clip |
| COR-7 | Highlights, shadows, whites, blacks | 🟡 | Effect list per clip |
| COR-8 | Vibrance (protects skin) | ✅ | Effect list per clip |
| COR-9 | Lift, gamma, gain wheels; offset | ⬜ | Effect list per clip |
| COR-10 | Log wheels for shadows, midtones, highlights | ⬜ | Effect list per clip |
| COR-11 | HDR zone wheels | ⬜ | Effect list per clip, Colour management |
| COR-12 | Curves: brightness and each colour channel | ⬜ | Effect list per clip |
| COR-13 | Hue against hue, saturation and brightness curves | ⬜ | Effect list per clip |
| COR-14 | Brightness or saturation against saturation curves | ⬜ | Effect list per clip |
| COR-15 | RGB mixer, swap channels, monochrome mixer | ⬜ | Effect list per clip |
| COR-16 | Colour warper and per-colour sliders | ⬜ | Effect list per clip |
| COR-17 | Auto balance; auto white balance; eyedropper | ⬜ | Effect list per clip, More analysis |
| COR-18 | Match one clip's colour to another or to a reference picture | ⬜ | Effect list per clip, More analysis |
| COR-19 | Correct from a colour chart | ⬜ | Effect list per clip, More analysis |
| COR-20 | Correct only one colour (hue, saturation, brightness key) | ⬜ | Effect list per clip, Masks and mattes |
| COR-21 | Correct only inside a shape, or only outside it | ✅ | Effect list per clip, Masks and mattes |
| COR-22 | Correct only skin, sky, a person or an object | 🟡 | Effect list per clip, Tracking and recognition |
| COR-23 | Copy a grade; grade a group of clips together | ⬜ | Presets, Links and markers |
| COR-24 | Grade versions to compare; saved stills with a wipe | ⬜ | Presets |
| COR-25 | Scopes: waveform, parade, vectorscope, histogram | ⬜ | More analysis |
| COR-26 | Warn about clipped or illegal levels; limit them | ⬜ | Effect list per clip, More analysis |
| COR-27 | Dehaze | ⬜ | Effect list per clip |
| COR-28 | Camera RAW settings | ⬜ | Colour management |
| COR-29 | Log footage to normal colour (S-Log, V-Log, Apple Log) | ⬜ | Colour management |
| COR-30 | Colour management, wide gamut, ACES | ⬜ | Colour management |
| COR-31 | HDR (HLG, PQ, Dolby Vision) | ⬜ | Colour management |

### LOK: Looks and creative colour

11 edits, 2 built. Main sources: Resolve, Final Cut, CapCut.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| LOK-1 | Import a LUT file (.cube), with strength | ⬜ | Effect list per clip |
| LOK-2 | Library of looks and filters with previews | ⬜ | Effect list per clip, Presets |
| LOK-3 | Black and white, sepia, tint, duotone | 🟡 | Effect list per clip |
| LOK-4 | Split toning (cool shadows, warm highlights) | ✅ | Effect list per clip |
| LOK-5 | Teal and orange, bleach bypass, cross process, faded film | 🟡 | Effect list per clip, Presets |
| LOK-6 | Keep one colour, the rest black and white | ✅ | Effect list per clip |
| LOK-7 | Replace one colour by another | ⬜ | Effect list per clip, Masks and mattes |
| LOK-8 | Invert, solarise, posterise, threshold, false colour | 🟡 | Effect list per clip |
| LOK-9 | Film emulation: grain, halation, gate weave, dust, scratches | ⬜ | Effect list per clip |
| LOK-10 | Day for night | ⬜ | Effect list per clip, Presets |
| LOK-11 | Copy the look of a reference picture or film | ⬜ | Effect list per clip, More analysis |

### FX: Effects

29 edits, 8 built. Main sources: Resolve, Final Cut, Premiere, CapCut.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| FX-1 | Camera shake | 🔨 | – |
| FX-2 | Gaussian and box blur | ✅ | Effect list per clip |
| FX-3 | Directional, radial and zoom blur | ✅ | Effect list per clip |
| FX-4 | Lens blur with bokeh; tilt-shift | ⬜ | Effect list per clip |
| FX-5 | Background blur from estimated depth | ⬜ | Files made from originals, Effect list per clip |
| FX-6 | Sharpen, clarity, texture | 🟡 | Effect list per clip |
| FX-7 | Glow and bloom | ✅ | Effect list per clip |
| FX-8 | Vignette | ✅ | Effect list per clip |
| FX-9 | Light rays, lens flare, light leaks | ⬜ | Effect list per clip |
| FX-10 | Drop shadow, long shadow, bevel | ⬜ | Effect list per clip |
| FX-11 | Film grain and noise | ✅ | Effect list per clip |
| FX-12 | Pixelate and mosaic | ✅ | Effect list per clip |
| FX-13 | Mirror, kaleidoscope, tile | 🟡 | Effect list per clip |
| FX-14 | Edge detect, emboss, sketch, watercolour, cartoon | 🟡 | Effect list per clip |
| FX-15 | Halftone, dither, ASCII | ⬜ | Effect list per clip |
| FX-16 | Glitch, RGB split, datamosh | 🟡 | Effect list per clip |
| FX-17 | VHS, CRT, scan lines, old TV | 🟡 | Effect list per clip |
| FX-18 | Old film with dirt and flicker | ⬜ | Effect list per clip |
| FX-19 | Ripple, wave, vortex, bulge, heat haze | 🟡 | Effect list per clip |
| FX-20 | Free warp with points | ⬜ | Effect list per clip |
| FX-21 | Night vision, thermal, x-ray, viewfinder overlay | ⬜ | Effect list per clip |
| FX-22 | Strobe and flash in rhythm | ⬜ | Effect list per clip, More analysis |
| FX-23 | Echo of the subject, clones, outline around a person | ⬜ | Effect list per clip, Tracking and recognition |
| FX-24 | Effects that react to the sound | ⬜ | Effect list per clip, More analysis |
| FX-25 | Weather: rain, snow, fog, fire, confetti, particles | ⬜ | Effect list per clip, Pictures and generated layers |
| FX-26 | Several effects on one clip, reordered, switched on and off | ✅ | Effect list per clip |
| FX-27 | An effect on only part of a clip or of the picture | ✅ | Effect list per clip, Masks and mattes |
| FX-28 | Save a chain of effects as a preset | ⬜ | Presets |
| FX-29 | Third-party plugins (OpenFX) | ⬜ | Effect list per clip |

### CMP: Compositing, keying and masks

22 edits, 3 built. Main sources: Resolve, Final Cut, After Effects.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| CMP-1 | Transparency from the file (PNG, ProRes 4444) | 🟡 | Pictures and generated layers |
| CMP-2 | Blend modes: add, multiply, screen, overlay, soft light and others | ⬜ | Effect list per clip |
| CMP-3 | Green or blue screen key, with spill removal | ✅ | Effect list per clip, Masks and mattes |
| CMP-4 | Brightness key; key by any colour; difference key | ⬜ | Effect list per clip, Masks and mattes |
| CMP-5 | Garbage matte, matte shrink, grow and feather | 🟡 | Masks and mattes |
| CMP-6 | Shape masks: rectangle, ellipse, polygon, drawn curve, gradient | 🟡 | Masks and mattes |
| CMP-7 | Several masks combined; inverted masks | ✅ | Masks and mattes |
| CMP-8 | Animated masks (rotoscoping) | ✅ | Masks and mattes, Keyframes |
| CMP-9 | Track matte: one layer cuts out another; video inside text | ⬜ | Masks and mattes |
| CMP-10 | Remove the background without a green screen | 🟡 | Tracking and recognition, Masks and mattes |
| CMP-11 | Cut out any object with one click | ⬜ | Tracking and recognition, Masks and mattes |
| CMP-12 | Text or graphics behind a person | 🟡 | Tracking and recognition, Masks and mattes |
| CMP-13 | Replace the sky | ⬜ | Tracking and recognition, Masks and mattes |
| CMP-14 | Replace a screen or sign | ⬜ | Tracking and recognition, Effect list per clip |
| CMP-15 | Paint and clone; clean plate | ⬜ | Files made from originals |
| CMP-16 | Remove an object, wire, logo or person | ⬜ | Files made from originals |
| CMP-17 | Extend a set or widen the picture | ⬜ | Files made from originals |
| CMP-18 | Relight a scene or face | ⬜ | Files made from originals |
| CMP-19 | Depth map and depth-based effects | ⬜ | Files made from originals |
| CMP-20 | Lights, camera and layers in 3D space; 3D models | ⬜ | 3D space |
| CMP-21 | Particle systems | ⬜ | 3D space |
| CMP-22 | Node graph for effects | ⬜ | 3D space |

### TRK: Tracking

10 edits, 0 built. Main sources: Resolve, Final Cut, After Effects.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| TRK-1 | Track a point (position) | ⬜ | Tracking and recognition |
| TRK-2 | Track scale and rotation too | ⬜ | Tracking and recognition |
| TRK-3 | Track a flat surface (planar) or a bending one | ⬜ | Tracking and recognition |
| TRK-4 | Track the camera in 3D | ⬜ | Tracking and recognition, 3D space |
| TRK-5 | Follow a face, hand or body | 🟡 | Tracking and recognition |
| TRK-6 | Attach text, a sticker or a clip to something moving | ⬜ | Tracking and recognition, Keyframes |
| TRK-7 | Track a mask or a blur | 🟡 | Tracking and recognition, Masks and mattes |
| TRK-8 | Blur every face or number plate | 🟡 | Tracking and recognition, Masks and mattes |
| TRK-9 | Keep a moving subject centred | ⬜ | Tracking and recognition, Keyframes |
| TRK-10 | Match-move: give one clip the camera movement of another | ⬜ | Tracking and recognition, Keyframes |

### KEY: Animation

14 edits, 1 built. Main sources: Resolve, Final Cut, After Effects.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| KEY-1 | Keyframes for opacity, scale, position and volume | 🔨 | Keyframes |
| KEY-2 | Keyframes for every other property and effect value | ✅ | Keyframes, Effect list per clip |
| KEY-3 | Easing: linear, ease in, ease out, hold | 🔨 | Keyframes |
| KEY-4 | Free curves, overshoot, bounce, spring | 🟡 | Keyframes |
| KEY-5 | Curve editor and keyframe lanes in the timeline | ⬜ | Keyframes |
| KEY-6 | Move, copy, paste, reverse and stretch keyframes | ⬜ | Keyframes |
| KEY-7 | Ready-made in, out and loop animations | ⬜ | Presets, Keyframes |
| KEY-8 | Animate all letters, words or lines one after another | 🟡 | Rich text, Keyframes |
| KEY-9 | Motion path on the preview | ⬜ | Keyframes |
| KEY-10 | Parent layers and null objects | ⬜ | Links and markers, Keyframes |
| KEY-11 | Expressions, wiggle, link one value to another | ⬜ | Keyframes |
| KEY-12 | Animation driven by the sound's level | ⬜ | Keyframes, More analysis |
| KEY-13 | Motion blur on animated layers | ⬜ | Effect list per clip |
| KEY-14 | Puppet pins | ⬜ | 3D space |

### TXT: Titles and text

18 edits, 5 built. Main sources: Resolve, Final Cut, CapCut.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| TXT-1 | Title with size, colour, box, top/centre/bottom | ✅ | – |
| TXT-2 | Free position, rotation, alignment, width | ✅ | Rich text |
| TXT-3 | Fonts, weight, italic, spacing | ✅ | Rich text |
| TXT-4 | Outline, shadow, glow, gradient fill | 🟡 | Rich text |
| TXT-5 | Several styles inside one text | ⬜ | Rich text |
| TXT-6 | Box with colour, padding and round corners | ✅ | Rich text |
| TXT-7 | Text styles saved and applied to all titles | ⬜ | Rich text, Presets |
| TXT-8 | Fade a title in and out | 🔨 | Keyframes |
| TXT-9 | Typewriter, pop, slide, bounce, blur-in, scramble | 🟡 | Rich text, Keyframes |
| TXT-10 | Lower thirds and title templates | ⬜ | Rich text, Presets |
| TXT-11 | Title cards, end cards, subscribe reminders | ⬜ | Rich text, Presets |
| TXT-12 | Rolling and crawling credits | ⬜ | Rich text |
| TXT-13 | Text on a path; 3D text | ⬜ | Rich text, 3D space |
| TXT-14 | Highlight or underline words as they are said | ✅ | Rich text |
| TXT-15 | Counters, countdowns, timecode, date | ⬜ | Rich text |
| TXT-16 | Titles filled from a list or CSV | ⬜ | Rich text, Presets |
| TXT-17 | Find and replace in all titles; spelling check | 🟡 | Rich text |
| TXT-18 | Emoji and colour fonts; right-to-left scripts | 🟡 | Rich text |

### CAP: Captions and subtitles

14 edits, 5 built. Main sources: Resolve, Final Cut, Descript.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| CAP-1 | Captions from the transcript | ✅ | Rich text |
| CAP-2 | Several styles; position away from faces | ⬜ | Rich text, Tracking and recognition |
| CAP-3 | One, two or many words at a time | ✅ | Rich text |
| CAP-4 | Word-by-word highlight (karaoke) | ✅ | Rich text |
| CAP-5 | Emphasise key words, add emoji | ⬜ | Rich text |
| CAP-6 | Edit words and timing; split and merge captions | ✅ | Rich text |
| CAP-7 | Speaker names and a colour per speaker | ⬜ | Rich text, More analysis |
| CAP-8 | Translate captions; two languages at once | ⬜ | Rich text, Models that make media |
| CAP-9 | Import and export SRT, VTT, TTML | 🟡 | Output options |
| CAP-10 | Burn in, embed in the file, or save beside it | ✅ | Output options |
| CAP-11 | Closed captions for television (CEA-608/708) | ⬜ | Output options |
| CAP-12 | Reading speed and line length checks | 🟡 | Rich text |
| CAP-13 | Captions for sounds ("[door slams]") | ⬜ | Rich text, More analysis |
| CAP-14 | Censor words in captions | ⬜ | Rich text |

### GFX: Pictures, graphics and generators

17 edits, 3 built. Main sources: Resolve, Final Cut, CapCut.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| GFX-1 | Still pictures on the timeline (PNG, JPEG, HEIC) | ✅ | Pictures and generated layers |
| GFX-2 | Logo or watermark | ✅ | Pictures and generated layers |
| GFX-3 | Solid colour, gradient, noise, pattern | 🟡 | Pictures and generated layers |
| GFX-4 | Shapes, arrows, lines, brackets, callouts | 🟡 | Pictures and generated layers |
| GFX-5 | Stickers, GIFs and animated graphics (Lottie) | ⬜ | Pictures and generated layers |
| GFX-6 | Freehand drawing and annotations that draw themselves | ⬜ | Pictures and generated layers, Keyframes |
| GFX-7 | Progress bar and timers | 🟡 | Pictures and generated layers, Keyframes |
| GFX-8 | Spotlight, magnifier and dimmed surroundings | 🟡 | Masks and mattes, Effect list per clip |
| GFX-9 | Cursor zoom and click highlights for screen recordings | ⬜ | More analysis, Keyframes |
| GFX-10 | Device frames, browser frames, chat bubbles | ⬜ | Pictures and generated layers, Presets |
| GFX-11 | Charts, maps and animated routes | ⬜ | Pictures and generated layers, Keyframes |
| GFX-12 | Audio waveform or spectrum as a graphic | ⬜ | Pictures and generated layers, More analysis |
| GFX-13 | Quote cards, comparison and list layouts | ⬜ | Rich text, Presets |
| GFX-14 | Slideshow from pictures | ✅ | Pictures and generated layers, Keyframes |
| GFX-15 | Layered Photoshop files | ⬜ | Pictures and generated layers |
| GFX-16 | Bars, tone, test pattern, leader countdown | ⬜ | Pictures and generated layers |
| GFX-17 | Web pages or HTML as animated graphics | ⬜ | Pictures and generated layers |

### AUD: Sound: levels and editing

21 edits, 7 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| AUD-1 | Volume of a clip | 🔨 | – |
| AUD-2 | Mute a clip or track | 🔨 | – |
| AUD-3 | Fade in and out | 🔨 | – |
| AUD-4 | Choose the shape of a fade | ⬜ | Sound chain |
| AUD-5 | Volume of a track; master volume | ✅ | Sound chain |
| AUD-6 | Volume keyframes | 🔨 | Keyframes |
| AUD-7 | Pan left and right; balance | ✅ | Sound chain |
| AUD-8 | Fix one-sided sound; swap or mix channels | ✅ | Sound chain |
| AUD-9 | Show waveforms on the timeline | ✅ | – |
| AUD-10 | Normalise peaks or loudness of a clip | ✅ | Sound chain, More analysis |
| AUD-11 | Match loudness between clips and speakers | 🟡 | Sound chain, More analysis |
| AUD-12 | Loudness target for the whole video (-14, -16, -23 LUFS) | ✅ | Sound chain, More analysis |
| AUD-13 | Duck music under speech | ✅ | Sound chain, More analysis |
| AUD-14 | Bleep or mute words | ⬜ | More analysis |
| AUD-15 | Room tone under gaps | ⬜ | Sound chain, More analysis |
| AUD-16 | Tiny fades at every cut against clicks | ⬜ | Sound chain |
| AUD-17 | Sync separately recorded sound by waveform | ⬜ | More analysis, Links and markers |
| AUD-18 | Record a voice-over while the video plays | ⬜ | – |
| AUD-19 | Buses, sends and submixes | ⬜ | Sound chain |
| AUD-20 | Mixer with faders and meters; record fader moves | ⬜ | Sound chain |
| AUD-21 | Surround and spatial sound | ⬜ | Sound chain |

### AFX: Sound: repair and effects

19 edits, 2 built. Main sources: Resolve, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| AFX-1 | Noise reduction | ✅ | Sound chain |
| AFX-2 | Isolate the voice; remove music or crowd | ✅ | Files made from originals |
| AFX-3 | Studio-like speech enhancement in one click | ⬜ | Files made from originals |
| AFX-4 | Reduce room echo | ⬜ | Files made from originals |
| AFX-5 | Remove hum, clicks, crackle, clipping | 🟡 | Sound chain |
| AFX-6 | Reduce "s" sounds, breaths, plosives, mouth clicks | 🟡 | Sound chain |
| AFX-7 | Reduce wind noise | 🟡 | Files made from originals |
| AFX-8 | Equaliser, high-pass, low-pass | 🟡 | Sound chain |
| AFX-9 | Compressor, limiter, gate, expander, multiband | 🟡 | Sound chain |
| AFX-10 | Level out a voice automatically | ⬜ | Sound chain |
| AFX-11 | Reverb, delay, echo | 🟡 | Sound chain |
| AFX-12 | Pitch shift, formant, chipmunk, deep voice, robot | 🟡 | Sound chain |
| AFX-13 | Telephone, radio, underwater, next room | 🟡 | Sound chain, Presets |
| AFX-14 | Chorus, flanger, phaser, tremolo, distortion | ⬜ | Sound chain |
| AFX-15 | Stereo width | ⬜ | Sound chain |
| AFX-16 | Match the tone of one recording to another | ⬜ | Sound chain, More analysis |
| AFX-17 | Split speakers onto tracks; remove crosstalk | ⬜ | Files made from originals |
| AFX-18 | Split music into voice, drums, bass and rest | ⬜ | Files made from originals |
| AFX-19 | Audio plugins (Audio Units, VST) | ⬜ | Sound chain |

### MUS: Music and sound design

9 edits, 0 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| MUS-1 | Find beats and tempo | 🔨 | More analysis |
| MUS-2 | Cut to the beat | 🔨 | More analysis |
| MUS-3 | Snap clips and keyframes to beats | ⬜ | More analysis |
| MUS-4 | Change the length of a song without an audible cut | ⬜ | Files made from originals |
| MUS-5 | Fit the music's peak to a moment in the picture | ⬜ | More analysis |
| MUS-6 | Music and sound effect library with search | ⬜ | – |
| MUS-7 | Suggest music that fits the mood | ⬜ | Models that make media |
| MUS-8 | Add matching sound effects to actions and transitions | ⬜ | Models that make media |
| MUS-9 | Risers, hits, whooshes on cuts | ⬜ | Presets |

### SPK: Speech and transcript editing

16 edits, 4 built. Main sources: Descript, Resolve, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| SPK-1 | Transcript with word times | ✅ | – |
| SPK-2 | Cut silences | ✅ | – |
| SPK-3 | Cut "um", "uh" and other fillers | ✅ | – |
| SPK-4 | Search speech, silences and shots | ✅ | – |
| SPK-5 | Edit the video by deleting text in the transcript | ⬜ | – |
| SPK-6 | Rearrange the video by moving paragraphs | ⬜ | – |
| SPK-7 | Find repeated takes and keep the best | 🟡 | More analysis |
| SPK-8 | Rate takes by fluency, look and sound | ⬜ | More analysis |
| SPK-9 | Build a rough cut from a script | ⬜ | More analysis |
| SPK-10 | Shorten pauses to a set length instead of removing them | 🟡 | – |
| SPK-11 | Recognise speakers | ⬜ | More analysis |
| SPK-12 | Replace a wrong word with a cloned voice | ⬜ | Models that make media |
| SPK-13 | Dub in another language, with lip sync | ⬜ | Models that make media |
| SPK-14 | Text to speech; voice changer | ⬜ | Models that make media |
| SPK-15 | Eye contact correction | ⬜ | Models that make media |
| SPK-16 | Re-record a line in sync with the picture (ADR) | ⬜ | Links and markers |

### AGT: Edits an agent can do as a whole

20 edits, 0 built. Main sources: Descript, CapCut, Premiere, Resolve.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| AGT-1 | Find highlights | 🔨 | More analysis |
| AGT-2 | Highlight reel or trailer | 🟡 | – |
| AGT-3 | "Make it 30 seconds" | 🟡 | More analysis |
| AGT-4 | Strongest moment first (hook) | 🟡 | – |
| AGT-5 | Several short clips from one long video | ⬜ | Nested timelines, Output options |
| AGT-6 | Place B-roll where the speech mentions it | 🟡 | – |
| AGT-7 | Switch cameras to whoever is speaking | ⬜ | Nested timelines, More analysis |
| AGT-8 | Topics, chapters and titles | ⬜ | Links and markers, More analysis |
| AGT-9 | Remove dull, blurred, shaky or duplicate parts | 🟡 | More analysis |
| AGT-10 | Find a moment by description ("when the square falls") | 🟡 | More analysis |
| AGT-11 | Find a person or object in all footage | 🟡 | More analysis |
| AGT-12 | Sort footage into scenes and best takes | ⬜ | Links and markers, More analysis |
| AGT-13 | Edit in the style of an example video | ⬜ | More analysis |
| AGT-14 | Clean up a talking video in one request | 🟡 | Sound chain |
| AGT-15 | Apply a brand kit: logo, fonts, colours, intro, outro | ⬜ | Presets, Rich text |
| AGT-16 | Fill a template with the user's clips | ⬜ | Presets |
| AGT-17 | Look at the edited picture and correct itself | ⬜ | – |
| AGT-18 | Check the edit: gaps, flashes, black frames, cut words | 🟡 | More analysis |
| AGT-19 | Offer several versions to choose from | ⬜ | Nested timelines |
| AGT-20 | Write the title, description and thumbnail text | ⬜ | Models that make media |

### FIX: Repair and people

11 edits, 2 built. Main sources: Resolve, Premiere, CapCut.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| FIX-1 | Remove video noise | ✅ | Files made from originals |
| FIX-2 | Sharpen soft focus; remove motion blur | ⬜ | Files made from originals |
| FIX-3 | Enlarge to a higher resolution | ⬜ | Files made from originals |
| FIX-4 | Remove compression blocks and banding | ⬜ | Files made from originals |
| FIX-5 | Deinterlace old footage | ✅ | Files made from originals |
| FIX-6 | Remove dust, scratches and dead pixels | ⬜ | Files made from originals |
| FIX-7 | Remove colour fringes | ⬜ | Effect list per clip |
| FIX-8 | Smooth skin; remove blemishes; whiten teeth and eyes | ⬜ | Tracking and recognition, Effect list per clip |
| FIX-9 | Reshape face or body; make-up; age | ⬜ | Files made from originals |
| FIX-10 | Change focus after filming (Cinematic mode) | ⬜ | Files made from originals |
| FIX-11 | Colourise black-and-white footage | ⬜ | Models that make media |

### GEN: Generated media

9 edits, 0 built. Main sources: Premiere, CapCut, Descript, Resolve.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| GEN-1 | Extend a clip by a few frames | ⬜ | Models that make media |
| GEN-2 | B-roll or whole shots from a description | ⬜ | Models that make media |
| GEN-3 | Still pictures from a description | ⬜ | Models that make media |
| GEN-4 | Animate a still picture | ⬜ | Models that make media |
| GEN-5 | Fill a removed area | ⬜ | Models that make media |
| GEN-6 | Change style, clothes, weather or setting | ⬜ | Models that make media |
| GEN-7 | Avatars and presenters | ⬜ | Models that make media |
| GEN-8 | Music and sound effects from a description | ⬜ | Models that make media |
| GEN-9 | Script or storyboard from an idea | ⬜ | Models that make media |

### OUT: Project settings and output

19 edits, 4 built. Main sources: Resolve, Final Cut, Premiere.

| ID | Edit | Now | Needs first |
|---|---|---|---|
| OUT-1 | MP4 (H.264, AAC) in the project's size | ✅ | – |
| OUT-2 | Choose size and frame rate when the project is made | ✅ | – |
| OUT-3 | Change them later | ✅ | Output options |
| OUT-4 | Vertical, square and wide versions of one edit | 🟡 | Output options, Nested timelines |
| OUT-5 | HEVC, AV1, ProRes; quality and bitrate | 🟡 | Output options |
| OUT-6 | Presets for YouTube, TikTok, Reels, Shorts | ⬜ | Output options, Presets |
| OUT-7 | Export a range | ✅ | Output options |
| OUT-8 | Export only the sound (WAV, MP3, AAC) or stems | 🟡 | Output options |
| OUT-9 | Export a frame or thumbnail; choose the cover | 🟡 | Output options |
| OUT-10 | GIF, WebP; loops | 🟡 | Output options |
| OUT-11 | With transparency | ⬜ | Output options |
| OUT-12 | Chapters and metadata in the file | ⬜ | Output options, Links and markers |
| OUT-13 | Several exports in a queue, in the background | ⬜ | Output options |
| OUT-14 | Upload to YouTube, TikTok and others | ⬜ | Output options |
| OUT-15 | Exchange with other editors: XML, AAF, EDL, OTIO | ⬜ | Output options |
| OUT-16 | Package a project with its media; archive it | ⬜ | Output options |
| OUT-17 | Review links with comments at a time | ⬜ | Output options |
| OUT-18 | Broadcast and cinema delivery (MXF, IMF, DCP) | ⬜ | Output options |
| OUT-19 | 360-degree, VR and stereo video | ⬜ | 3D space |

## 4. Sources and how far to trust them

**Read directly** (tables of contents and selected chapters, not every page):

- [DaVinci Resolve 20 Reference Manual](https://documents.blackmagicdesign.com/UserManuals/DaVinci_Resolve_20_Reference_Manual.pdf), 4234 pages: the main source for `CUT`, `STR`, `COR`, `FX`, `CMP`, `AUD`, `AFX` and `OUT`. It names 29 blend modes and mattes, over 80 built-in picture effects and about 30 sound effects.
- [DaVinci Resolve 21 New Features Guide](https://documents.blackmagicdesign.com/SupportNotes/DaVinci_Resolve_21_New_Features_Guide.pdf)
- [Final Cut Pro User Guide](https://help.apple.com/pdf/final-cut-pro/en_US/final-cut-pro-user-guide.pdf), version 13
- [FFmpeg filters](https://ffmpeg.org/ffmpeg-filters.html), [Descript's tools](https://www.descript.com/tools), [CapCut Desktop](https://www.capcut.com/tools/desktop-ai-power)

**Only through search summaries** (Adobe refuses direct downloads):

- Premiere: [effects and transitions](https://helpx.adobe.com/premiere/desktop/add-video-effects/effects-and-transitions-library/list-of-effects-and-transitions.html), [modern effects](https://helpx.adobe.com/premiere/desktop/add-video-effects/types-of-effects/effects.html), [sound effects](https://helpx.adobe.com/premiere/desktop/add-audio-effects/apply-audio-effects/audio-effects-library.html), [version 27.0](https://www.4kshooters.net/2026/11/11/adobe-premiere-27-0-brings-color-mode-out-of-beta-and-adds-new-ai-tools/)
- [After Effects](https://www.adobe.com/products/aftereffects/features), [Avid Media Composer](https://www.avid.com/media-composer/timeline-editing), [CapCut's effects](https://capcutguide.com/capcut-effects/)

**From general knowledge, without a source:** the names of common styles (duotone, datamosh, velocity edit, chat bubbles), much of `GFX` and `AGT`, and the sizes in §1. "Main sources" names where a group mostly comes from, not proof for each entry.

**The "Now" column** comes from reading the operations, the document and plan 10, not from trying each edit in the app.
