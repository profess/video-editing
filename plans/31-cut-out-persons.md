# 31: Cut out persons; masks on stabilised clips

The last part of stage H of the [editing catalog](editing-catalog.md#stages). It was part 5 of [plan 28](28-masks-and-tracking.md) until 2027-01-01.

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none for this file. [Round 1 of plan 28](critiques/28-masks-and-tracking-goldfish-round-1.md) (finding B5) says what was missing. |
| blocked_by | [Plan 29](29-files-from-originals.md) has to pass its review and its step 1 be built; part 1 of plan 28 has to be built; the user decides §6. |
| next_action | Once plan 29 has passed: work out §4.1 against it, then a goldfish review |

**This is an outline, not ready to build.** §4.1 says what has to be worked out.

## 1. Problem

Without a green screen a person can't be separated from the background, so text can't stand behind them and the background can't be blurred (CMP-10, 12; COR-22 person). And when clips can be stabilised (plan 29), the picture moves, but masks and faces are measured in the original: a blur would lie beside its face.

**Not included:** objects picked by a click (CMP-11), sky (CMP-13), recognising who someone is.

## 2. Technical plan

1. **The cut-out is a second video,** grey, made once in the background by the mechanism of plan 29. Finding the person takes 21 ms per picture, too long while playing.
2. **For the document it is one more shape of a mask:** `MaskShape` gets `person`, an area without places.
3. **Moving masks and stabilising exclude each other** for now (§6).

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Finding persons while playing | 10 ms with the fast setting (mask of 256 × 192, visibly rough), 21 ms with the medium one (512 × 384), 66 ms with the best (2016 × 1512); measured on 2026-12-30. At 60 fps there are 16 ms for everything. |
| Stabilised clips convert places with the stored camera path | Better for the user, but plan 29 would have to keep its correction for every picture. Later, if people miss it. |

## 4. Detailed implementation

### 4.1 To work out once plan 29 has passed

- **A third kind of made file.** Plan 29 knows `MadeKind { picture, sound }`, and `recipe_of` reads only `Clip.processing`. A `person` file stands next to the made picture instead of taking its place, and its recipe comes from the masks on the clip and on its effects.
- **What it is made from:** the made picture if there is one, otherwise the original. So the outline fits a stabilised picture.
- **Its format:** grey, 512 × 384 stretched, the times of its source, H.264 quality 80; plan 29 makes HEVC at the original's size.
- **Where the clip block's "Preparing" comes from:** it is in step 5 of plan 29, not in step 1.

### 4.2 What is known already

- `VNGeneratePersonSegmentationRequest`, quality `balanced`, one request object for all pictures, so that it stays steady over time. 21 ms per picture: a minute at 30 fps takes about 40 s.
- At most one `person` area per mask; it can stand with others (the largest counts). `LayerPicture` gets `std::optional<Picture> person`; `Preview` and the export open the second file under the clip's id with `:person` added. The shader samples it at the place in the file's picture and uses `ss(0.3, 0.7, value)`.
- **Until the file is ready:** an effect with a `person` area isn't drawn, and a clip's mask cuts nothing. The export waits, as plan 29 says.
- **Text behind a person:** the clip, the text on an overlay track above it, and a muted copy of the clip with the mask `person` on a video track above that. An agent tool `text_behind_person(clip_id, text_id)` does copy (`copy_items`), mask and mute in one step.
- **Blurred background:** effect `blur` with the mask `person`, inverted.
- **Agent:** remove "removing a background" from what isn't supported. Evaluation case 13 ("Remove the background" changes nothing) turns around.
- **Window:** "Person" as a third choice in the mask editor.

### 4.3 Masks and stabilising

If proposal 1 of §6 is confirmed: a clip has either `stabilise_percent` or moving masks (an area with several places, or `searched`), never both. Setting the second one is refused with a message that names the first, whichever comes first; `copy_properties` too. Masks that don't move are allowed: they belong to the frame, not to something in the picture. A clip that follows a face has only ordinary keyframes for its place, which can't be told from others, so it isn't refused; stabilising then shifts the face a little from the place that is followed. **The rule is needed as soon as both part 4 of plan 28 and stabilising are built,** also if this plan isn't.

### 4.4 Tests

The shader with a made-up grey picture; missing file; the export refuses while the file isn't ready; each order of stabilising and a moving mask. By hand: a person who walks, hair, several people, 4K playback with two decoders for one clip (at most 1 % dropped at 1080p60; at 4K60 write it down).

### 4.5 Documents

`plans/results/31-cut-out-persons.md`; `DECISIONS.md`: "A person is cut out with a second video"; AGENTS.md of the changed folders; `evals/support/document.py`; the catalog's "Now" column and stage table; [README.md](README.md).

## 5. Risks

| Risk | What to do |
|---|---|
| Two decoders for one clip are too much at 4K60 | Measure; the grey file is small |
| Hair and hands look rough at 512 × 384 | Look at real footage before building the rest; the best setting takes 66 ms per picture, which is possible in the background |

## 6. Proposals to confirm

1. **Stabilising and moving masks (so also blurred faces) on one clip are refused** in the first version, instead of converting the places.
