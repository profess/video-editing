# 25: Sound: effects, mixing and loudness

Stage E of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | passed |
| reviewed_revision | git blob `76e3c0b7a63ab9eafd3188facd97738577c2af35` (round 3 and its follow-up check; after it only this block and where one test puts its burst changed) |
| review_evidence | [Round 1](critiques/25-sound-goldfish-round-1.md), 2026-12-30: changes needed, all worked in. [Round 2](critiques/25-sound-goldfish-round-2.md), 2027-01-01: changes needed (two places that weren't named), all worked in. [Round 3](critiques/25-sound-goldfish-round-3.md), 2027-01-01, on what had changed: changes needed (two sentences), worked in and confirmed by the same reviewer in a follow-up check. |
| blocked_by | none |
| next_action | Listen to it (§4.9, by ear), then move this file to `completed/` and update the catalog |

**Read first:** [plan 21](completed/21-effect-list.md) §4.2, §4.4 and §4.6, whose pattern this plan repeats; the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/media`, `src/engine`, `src/export`, `src/footage`, `src/agent`, `src/app`, `tests` and `tests/cases`. All paths are from the repo root.

## 1. Problem

A clip has a volume, fades and volume keyframes. The mixer adds all clips up and cuts off what is too loud, which crackles. Noise, hum, a dull voice, clips of different loudness and music that covers the speech can't be repaired. A clip whose speed isn't 100 % is silent.

**Done when**

- a clip can have up to 8 sound effects of the 14 in §4.1 (AFX-1; AFX-5 hum only; AFX-6 "s" sounds only; AFX-8, 9, 11, 12, 13 in part);
- clips and tracks have pan, a clip can use one channel for both sides (AUD-7, 8), tracks have a volume (AUD-5);
- a music track can go down by itself while others speak (AUD-13);
- the app can bring clips to the same loudness, and the whole video to a target such as -14 LUFS (AUD-10, 11, 12);
- the sum never crackles: a limiter replaces the cut-off;
- clips with a speed from 25 to 400 % are heard, with their pitch kept (TIM-2).

**Not included:** shapes of fades (AUD-4), room tone (AUD-15), automatic fades at cuts (AUD-16), buses and meters (AUD-19, 20), surround (AUD-21), bleeping words (AUD-14), removing clicks (rest of AFX-5), chorus and the like (AFX-14), stereo width (AFX-15), matching tone (AFX-16), plug-ins (AFX-19), effects on a whole track or on the master. Voice isolation and echo removal need a new file: [plan 29](29-files-from-originals.md).

## 2. Technical plan

1. **`Clip` gets `sound_effects`,** an optional list built like the list of picture effects in [plan 21](completed/21-effect-list.md): a type, on or off, a few whole numbers, one table that everything reads. The two lists are separate, because a clip on an audio track has only this one.
2. **The effects are FFmpeg filters** that our build has already. One new class, `SoundFilter`, puts a filter chain between a reader and the mixer. It hides that some filters are late, and it starts early after a jump, so that preview and export sound the same.
3. **Ducking happens in the mixer,** live: a track with `duck_percent` gets quieter while other tracks are heard. So it stays right after every edit.
4. **Loudness is worked out from the loudness layer of the footage index,** by a pure function. The result is a volume in the document, set by an operation. Nothing happens secretly at export.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Own code for equaliser, compressor and noise reduction | FFmpeg's are tested, LGPL and fast: every chain of §4.1 took 3 to 25 ms for 6 s of sound (2026-12-30) |
| Apple's Audio Units | Good, but asynchronous and harder to test. FFmpeg's filters are the same in every macOS version. |
| Ducking as volume keyframes made by a tool | 64 keyframes per clip aren't enough for a long video, and they are wrong after the next cut |
| `loudnorm` at export | The export would sound different from the preview, and it changes the dynamics |
| One list for picture and sound effects | Two kinds of clips, two places where they run, one confusing tool |
| Keeping clips with a speed silent | People expect slow and fast sound. Whoever doesn't want it mutes the clip. |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 1 | `SoundFilter`, limiter, sound of clips with a speed (§4.2, §4.3). `chain_of` only gets the speed here. |
| 2 | Effects, pan, channels: document, operations, mixer (§4.1, §4.4). `chain_of` also gets the effects. |
| 3 | Track volume, pan and ducking (§4.5) |
| 4 | Loudness tools, the agent (§4.6, §4.7) |
| 5 | The window (§4.8), documents (§4.10) |

### 4.1 The effects

`a` = `amount_percent`, `f` = `frequency_hz`, `t` = `time_ms`, `n` = `semitones`. Table row: type, label, settings as `least..most (usual)`, the filter chain, the delay in samples.

| Type | Label | Settings | Chain | Delay |
|---|---|---|---|---|
| `reduce_noise` | Reduce noise | a 0..100 (50) | `afftdn=nr={1 + 0.29a}:nf=-50:tn=1` | 1200 |
| `remove_hum` | Remove hum | a 0..100 (80), f 45..65 (50) | for k = 1 to 4: `equalizer=f={f·k}:t=q:w=8:g={-0.4a}` | 0 |
| `high_pass` | Low cut | f 20..2000 (80) | `highpass=f={f}` | 0 |
| `low_pass` | High cut | f 200..20000 (8000) | `lowpass=f={f}` | 0 |
| `bass` | Bass | a -100..100 (30) | `bass=g={0.15a}:f=120` | 0 |
| `presence` | Presence | a -100..100 (30) | `equalizer=f=3000:t=q:w=1:g={0.12a}` | 0 |
| `treble` | Treble | a -100..100 (30) | `treble=g={0.15a}:f=6000` | 0 |
| `deess` | Soften "s" | a 0..100 (40) | `deesser=i={a/100}` | 0 |
| `compress` | Compressor | a 0..100 (40) | `acompressor=threshold={10^(-(6 + 0.24a)/20)}:ratio={1 + 0.05a}:attack=10:release=200:makeup={10^(0.08a/20)}` | 0 |
| `gate` | Gate | a 0..100 (30) | `agate=threshold={10^((-70 + 0.4a)/20)}:ratio=4:range=0.06` | 0 |
| `echo` | Echo | a 0..100 (30), t 50..1000 (250) | `aecho=1:1:{t}\|{2t}:{0.006a}\|{0.003a}` | 0 |
| `room` | Room | a 0..100 (30) | `aecho=1:1:23\|41\|67\|97:{0.0035a}\|{0.0028a}\|{0.002a}\|{0.0014a}` | 0 |
| `telephone` | Telephone | – | `highpass=f=300,lowpass=f=3400` | 0 |
| `pitch` | Pitch | n -12..12 (4) | `r = 2^(n/12)`: `asetrate={round(48000r)},aresample=48000,atempo={1/r}` | 0 |

- `\|` in this table stands for a plain `|`.
- Every number is written with a fixed point and 6 digits, independent of the system's language, because a decimal comma would end the filter. Not with `std::format`, which needs macOS 13.3, and not with `std::to_string` or `snprintf`, which follow the language: round to millionths and write the whole and the fractional part as integers, with the sign in front (-0.5 has the whole part 0).
- **FFmpeg also reads numbers in the process's language,** and Qt sets that from `LANG`: with a decimal comma there, it refuses `bass=g=4.500000`. So `SoundFilter` builds its graph while its thread uses the number format of the "C" locale: `newlocale(LC_NUMERIC_MASK, "C", …)` and `uselocale`, put back afterwards, also if building fails.
- All chains were run on 2026-12-30 with our FFmpeg build. Measured: the delay of `afftdn` is 1200 samples and it doesn't correct its times; `bass` at 100 gives +14.7 dB at 40 Hz and 0 at 1 kHz; `remove_hum` at 80 gives -33 dB at 50 Hz and -1.4 dB at 440 Hz; `telephone` -19 dB at 100 Hz and 0 at 1 kHz; `pitch` keeps the length but is up to 40 ms early (at 12). That is accepted.
- `pitch` 0 and `amount_percent` 0 do nothing (`does_nothing`), so no chain is made for them.
- An echo or room ends with the clip. `aecho` cuts off at ±1 inside the chain, before the limiter, so a very loud voice with an echo can still crackle; accepted.

New `src/document/sound_effects.hpp/.cpp`, built like `effects.*` in plan 21 (§4.2 there): `SoundEffectType` (a literal of the 14), `struct SoundEffect { type, enabled, amount_percent, frequency_hz, time_ms, semitones }` with optional fields absent at their usual value, the table `sound_effect_kinds()`, `values_of`, `normal`, `does_nothing`, `sound_effects_of(clip)`, `kMaxSoundEffects = 8`. Plan 21 is built: share what is equal (`SettingRange`, and the check of settings against the table, `check_settings` in `set_effects.cpp`) instead of copying it. The chains are not here but in the engine (§4.2); a test checks that every type has one.

`Clip.sound_effects`: optional list, before `transition_in`; allowed on both track kinds. `validate_document` as in plan 21.

### 4.2 `SoundFilter`

New `src/engine/sound/sound_filter.hpp/.cpp` and `sound_chain.hpp/.cpp`.

```cpp
/// Sound, 48 kHz stereo float, from any sample on. Silence outside.
using SoundSource = std::function<void(std::int64_t from, float* out, std::int64_t frames)>;

/// `run_in`: samples to feed before what is wanted, so that the chain has settled.
struct SoundChain { std::string filters; std::int64_t delay = 0; std::int64_t run_in = 24000; };
SoundChain chain_of(const std::vector<SoundEffect>& effects, int speed_percent);

class SoundFilter {
 public:
  /// `rate`: source samples per sample that comes out; 2 at 200 % speed. Throws MediaError.
  SoundFilter(SoundChain chain, double rate, SoundSource source);
  /// Quick in order. A jump builds the chain anew and lets it run in.
  void read(std::int64_t from, float* out, std::int64_t frames);
};
```

- A graph with one `abuffer` (48 kHz, `flt`, stereo) and one `abuffersink`, the chain, then `aformat=sample_fmts=flt:channel_layouts=stereo:sample_rates=48000`. `run_filters` in `media/` can't be used: it reads whole files. Use the owners in `media/libav.hpp`.
- **A jump** (`from` isn't where the last read ended): a new graph; feed from source sample `round((from − run_in) · rate)` and throw away what comes out before `from`, plus `delay` samples.
- **`run_in`** is half a second plus `2t` for each `echo` and 97 ms for each `room`: along a chain the repeats add up.
- **Nothing that was cut out may be heard again.** With `echo` or `room` in the chain, the source is silent before the entry's `source_start_sample` (with a crossfade that lies before the in point, and that part must be heard); otherwise a filler word cut away just before would echo in the next clip. Exception: a clip that was only split goes on sounding. If the clip before it on the track touches it, comes from the same file, ends there where this one begins, has the same speed and is heard itself (not muted, switched off or at volume 0), the two belong together, and so on backwards: the source is open back to the start of this unbroken row of clips, and silent before that. `AudioPlanEntry` gets `std::int64_t source_from_sample`: the `source_start_sample` of the first clip of the row, or the entry's own if nothing continues into it. Looking at one clip only isn't enough: an echo reaches back up to 2 s, past a short piece to a word that was cut out or muted before it.
- Feed blocks of 1024 until enough has come out. Filters that hold sound back need nothing special, because the source never ends: outside the file it is silence.
- Speed: `atempo` in the chain, first of all effects. Under 50 %: `atempo=0.5,atempo={rate / 0.5}`. Up to 400 % one is enough. A short sound can begin up to 60 ms early at 50 % and up to 150 ms at 25 %, while its middle is a little early too: for a sound of 50 ms up to 24 ms at 50 % and 57 ms at 25 %, for shorter ones more (39 ms and 95 ms for 20 ms). For the same reason up to 53 ms (50 %) or 137 ms (25 %) of a word that begins right after the out point can be heard at the end of the clip. Accepted.
- Errors: the clip is silent, like an unreadable file today; the export names the file: `check_sound` (`src/export/export_video.cpp`) only opens a `SoundReader` today and must also build each entry's chain.

### 4.3 Mixer, plan and limiter

- **`AudioPlanEntry`** gets `double rate = 1`, `std::vector<SoundEffect> effects`, `double left = 1, right = 1` (pan), `Channels channels`, `int track` (index into `AudioPlan::tracks`). `is_unchanged` is false if any is set. **`AudioPlan`** gets `std::vector<TrackMix> tracks` (volume, pan, duck) and `double master = 1`. An entry whose track isn't in `tracks` is mixed as if its track had the usual values: the present mixer tests make plans with entries only.
- **Speed:** `is_silent` (`properties.cpp`) is now: muted, volume 0, or a speed under 25 or over 400 %. That last rule is a function of its own, `is_speed_heard(clip)` in `properties.*`, because three places need it. `audio_plan`: with a rate, `source_start_sample` is worked out as today (speeds exist only on video tracks and crossfades only on audio tracks, so then it is the in point), `length_samples` that of the timeline. `gain_at` looks up volume keyframes at source times: multiply the position in the entry by `rate`.
- **`Mixer::Voice`** gets an optional `SoundFilter` whose source is its `SoundReader`. Clips without effects and speed go the way they go today.
- **Order for one clip:** reader, channels, speed, effects, volume with fades and keyframes, pan. Then into its track, track volume, ducking, track pan, into the sum; master volume; limiter.
- **Pan** `p` from -1 to 1: left `min(1, 1 − p)`, right `min(1, 1 + p)`. The middle doesn't change anything. **Channels:** `stereo`, `left` (the left one on both sides), `right`, `mono` (half of both on both sides), `swapped`.
- **Limiter:** the sum goes through a `SoundFilter` with `alimiter=limit=1:level=0:latency=1`, whose source is the present sum. The `clamp` stays as the last guard. Measured on 2026-12-30: below the limit every sample stays exactly the same, so tests that compare samples stay valid. `latency=1` matters: without it the sound comes 239 samples late.
- `Mixer::render` is called in order; a jump works as in `SoundFilter`. `mixed_sound` makes a new `Mixer` for each start, so the running in (§4.2) is spent there: measure that starting to play takes at most 50 ms longer with five clips that have effects, one of them an `echo` at 1000 ms, and also with a ducked track (1.5 s of key, §4.5) over twenty short clips. The times add up.

**Words of clips with a speed:** `map_to_timeline` (`footage.cpp`) leaves out silences and words of every clip whose speed isn't 100 %. Now only of those for which `is_speed_heard` is false. **`speech_on`** (`src/agent/tools/caption_tools.cpp`) repeats this rule to tell the window whether captions can be made, and must use the same function; otherwise the window says that no speech was found on a talking clip at 125 %. Check that `add_silences` and `add_sentences` convert with `timeline_at`; then cutting silences works there too. **`find_issues` doesn't use it:** `find_cut_words` (`src/footage/edit_issues.cpp`) moves the word's source times by a plain offset, and skipped clips with a speed because they were silent. Now it must convert them: `timeline_start_ms + (word time − source_in_ms) · 100 / speed`, without limiting them to the clip, because a cut word reaches past it.

### 4.4 Operations for clips

- **`set_sound_effects`**: the same as `set_effects` in plan 21 (§4.4 there), with the same params (`clip_ids`, `effects`, `mode` `add`, `replace`, `remove`), rules (`setting_not_available`, `value_out_of_range`, `too_many_effects`, `nothing_to_change`) and texts, for clips on both kinds of tracks. A clip whose file has no sound: `no_sound` (new), field `clip_ids.<i>`.
- **`set_clip_properties`** gets `pan_percent` (-100..100, usual 0) and `channels` (literal of the five, usual `stereo`), absent at the usual value, for both kinds of tracks. The text of `speed_percent` changes: "from 25 to 400 the sound keeps its pitch; outside it is silent".
- **`copy_properties`:** the part `sound` also copies `sound_effects`, `pan_percent` and `channels`, on both kinds of tracks, and its description names them. The part `effects` stays for the picture. A target whose file has no sound gets them too, without an error, or pasting onto mixed clips would fail; they have no effect there. "Paste properties" in the window uses this operation and needs nothing more.
- `properties_view.cpp`, `describe.cpp` and `plain_message` as usual.

### 4.5 Tracks and master

- `VideoTrack` and `AudioTrack` get optional `volume_percent` (0..400, 100), `pan_percent`, `duck_percent` (0..100, 0). `update_track` gets them; on an overlay track `track_kind_mismatch`.
- `ProjectDocument` gets optional `sound: { volume_percent }` (0..400), with the operation `set_master_volume { volume_percent }`.
- **Showing the changes:** `settings_of` in `src/operations/compare.cpp` lists a track's settings by hand: add the three. Nothing compares fields of the project yet: a new `DocumentChange::Item::project`, "Volume of the video", or a proposal that only changes this would look empty. `get_project` (`read_tools.cpp`) and in `src/agent/project_view.cpp` the outline and the view of changes copy named fields: add `sound` to all three, if it is set.
- **Ducking.** In the mixer, first the tracks with `duck_percent` 0 are added up. That sum, before the master, is the key. For each 480 samples (10 ms, counted from the project's start): *on* if its RMS over both channels is above 0.01 (-40 dBFS). The gain of a ducked track goes to `1 − duck/100` while on and for 500 ms after, otherwise to 1. The gain (a factor, not decibels) moves linearly: the whole way from 1 to 0 takes 150 ms down and 600 ms up, so a smaller way takes less. Within a block it is interpolated. After a jump the key is worked out from 1.5 s earlier.
- Two ducked tracks don't duck each other. A muted track is no key.

### 4.6 Loudness

New `src/footage/mix_loudness.hpp/.cpp`, pure:

```cpp
/// Loudness of a part of a file, in tenths of LUFS; null if there is nothing above -70.
std::optional<int> loudness_of(const LoudnessData&, Ms source_in, Ms source_out);
/// Estimate for the whole timeline with volumes and fades, without effects, ducking and limiter.
std::optional<int> mix_loudness(const ProjectDocument&, const FootageIndexes&);
```

Each window of the layer is a block of 400 ms, one every 100 ms: just what ITU-R BS.1770 uses. **Window `i` is about the 400 ms around `i · 100` ms**, from `i · 100 − 200` to `i · 100 + 200`. `loudness_of` counts the windows that lie wholly inside the range; if there are none, the one nearest to its middle. Otherwise loud sound that was cut off would count. For the mix, a clip at timeline time `T` has the window nearest to its source time there. Power of a block `10^(L/10)`. Gating: leave out blocks under -70; take the mean power; leave out those more than 10 LU under it; the mean of the rest. For the mix, the powers of all heard clips at a timeline window are added, each times its gain squared (clip, track, master).

Two agent tools in the new `src/agent/tools/loudness_tools.cpp`, planned edits like `cut_silences`:

| Tool | Params | Requests |
|---|---|---|
| `level_clips` | `clip_ids` or `track_id` (default: all clips with speech on the main track), `target_lufs` -40..-5 (-16) | a `set_clip_properties` with `volume_percent` per clip: `round(100 · 10^((target − loudness_of its source range)/20))`, limited to 1..400, whatever its volume is now, so calling it twice changes nothing. Track and master volume don't count. Clips that are muted, at volume 0, without a loudness or with an animated volume are skipped, with a note. |
| `set_loudness` | `target_lufs` -40..-5 (-14) | one `set_master_volume`: `round(master now · 10^((target − mix_loudness)/20))`, because that estimate includes the master |

A clip "with speech" has words in `map_to_timeline`; without a transcript: no requests, and a note. If 400 % isn't enough, a note says how loud it gets. If clips have sound effects, `channels` or pan, or a track ducks, a note says that the result can be 2 LU or more off: "clean up" (§4.7) alone made speech 2 LU louder.

**What they answer.** `ToolRunner::planned_edit` puts every planned edit that isn't a cut under the key `captions`. `PlannedEdit` gets `std::string made = "captions"`, the key to use; `removed_ms` still means a cut. The two tools set it to `loudness`:

- `level_clips`: `loudness: {count, target_lufs}`;
- `set_loudness`: `loudness: {before_lufs, target_lufs, volume_percent}`, with `before_lufs` from `mix_loudness` in LUFS with one decimal. It has no `count`: `PlannedEdit::count` becomes optional, still 0 unless set otherwise (captions without words answer 0), and `set_loudness` leaves it empty.

Without the loudness layer: no requests, and a note which files are missing.

### 4.7 The agent

Take out what is no longer true: in `system_v4.md` the line "Make the music quieter while someone speaks: volume_percent on the music clip, with keyframes …"; that clips with a speed are silent, in two descriptions in `set_clip_properties.cpp` and in the caption under the speed in `ClipProperties.qml`. New part "Sound" in `system_v4.md`:

- noise: `reduce_noise` 50, more only if asked; hum: `remove_hum`, 50 Hz in Europe and 60 Hz in America; a dull voice: `presence` 30; a boomy one: `high_pass` 100. "Clean up the sound" is `high_pass` 80, `reduce_noise` 50, `compress` 40 on the speech clips, then `level_clips`.
- music under speech: `duck_percent` 70 on the music's track with `update_track`. Mute B-roll tracks, or their noise ducks the music too.
- loudness last: `set_loudness` -14 for the internet, -16 for podcasts, -23 for television.
- slowed or sped-up clips are heard now: in a music video mute them.

`evals/support/document.py`: the new fields. New cases, next free numbers: "The clips are not equally loud, fix that" (volumes set so that the estimate of all clips is within 1 LU); "Make the music quieter while someone speaks" (the music's track ducks 40 to 90; no volume keyframes); "Remove the background noise" (`reduce_noise` on all clips of Main, nothing cut).

### 4.8 The window

- New `ClipSound.qml` in the inspector, for clips with sound: volume and fades move here from `ClipProperties.qml`, then pan, channels, and the list of effects with the same controls as `ClipEffects.qml` of plan 21 (switch, order, sliders, "Add effect"). Plan 21 is built: make one component for both lists.
- Track header: a click on the speaker icon still mutes; a new button opens a small popover with volume, pan and "Quieter while others are heard" (`duck_percent`).
- Menu Clip: "Match loudness" (`level_clips` for the selected clip or the main track). Menu File, above Export: "Loudness…", a dialog with the estimate now, three targets and "Apply". `app` may not include `footage/`, so `src/agent/tools/loudness_tools.hpp` offers `std::optional<int> loudness_now(const ProjectDocument&, const FootageIndexes&)` and `plan_loudness(…, target)`, which the tool uses too.
- Sliders apply when let go. While playing, the sound then starts anew from the same place, as today with the volume.

### 4.9 Tests

"Burst" below means 50 ms of 1 kHz with soft edges of 5 ms. The length matters: `atempo` moves shorter sounds further.

| Test | Expected |
|---|---|
| numbers in chains with a system language that writes a decimal comma (`de_DE`) | still a point; -0.5 is `-0.500000`; and `SoundFilter` builds `bass` 30 at a speed of 125 % and gives sound. Set the language with `setlocale` and put it back; skip if the Mac doesn't have it. |
| each type of the table | has a chain that FFmpeg accepts at its least, usual and greatest values (for an amount from 0 on: at 1 instead of 0); usual values within limits |
| tone of 40 Hz, `bass` 100 | +14.7 dB ±0.5; 1 kHz: 0 ±0.2 |
| 100 Hz and 1 kHz with `telephone` | -19 dB ±1; 0 ±0.3 |
| a short burst through each effect with a delay, `pitch` excepted | its middle moves by at most 48 samples |
| `pitch` 12 on 440 Hz | 880 Hz ±5, counted by zero crossings |
| `SoundFilter::read` in one go, and in pieces of 1000 | equal samples |
| a jump to 5 s against playing from 0, steady tone | equal within 0.001 for all but `pitch`, `reduce_noise` and a speed; also for `echo` at 1000 ms, twice in one chain, and together with `room` |
| the same for `pitch` and speeds, with a burst | the burst's middle within 30 ms: `atempo` aligns itself anew after each start, so samples can't be equal |
| `echo`, a burst just before the clip's in point | not heard; heard again if the clip before continues into it, but not if that one is muted |
| three clips from two splits: the first muted, the second 200 ms long, the third with an echo of 400 ms; a burst in the last 200 ms of the first | not heard in the third; with the first not muted it is |
| `echo` with a crossfade of 1 s | the 500 ms before the in point are heard |
| speed 200 on a burst at source 2.0 s | its middle at 1.0 s ±30 ms; at 50: at 4.0 s ±30 ms |
| two clips at 0.8 each, the same tone of 440 Hz | no sample above 1 and no flat tops: at most 2 equal neighbours at the peak |
| the present mixer tests | unchanged, also with plans that have no `tracks`, except those that expect clips with a speed to be silent: `c3` in `tests/cases/playback/audio_plan.json`, two in `tests/footage_test.cpp`. Look at the 200 % clip in `tests/export_test.cpp` too. |
| a word cut at the end of a clip at 200 % | `cut_in_word` at the right timeline time |
| pan 50 on (0.4, 0.4) | (0.2, 0.4) |
| `channels` `left` on (0.4, 0) | (0.4, 0.4) |
| duck 75, key from 1 s to 2 s | music gain 1 before 1.0 s; 0.25 from 1.12 s to 2.5 s; 1 again from 2.96 s |

The ducking times: 0.75 of the way takes 0.75 · 150 = 113 ms down and 450 ms up, plus 500 ms of waiting, each ±10 ms.

| Loudness | Expected |
|---|---|
| a file of constant -20.0 LUFS, target -14 | volume 200 |
| two tracks with such files | the mix -17.0; `set_loudness` -14 gives 141 |
| half of it at -20, half silence | -20.0 (gating) |
| volume 50 | -26.0 |
| a passage at -26 from 3 s to 6 s between loud ones at -10, made with `ebur128` from a real tone | `loudness_of` 3000-6000 is -26.0 ±0.3 |

**Against the real thing:** export `tests/fixtures/media` with two sounds, measure the file with `ebur128` through `measure_loudness`: at most 1.5 LU from the estimate.

Also: cases for the operations and rules, with `copy_properties` from a clip with an effect and pan to a clip on each kind of track; captions are possible for a clip at 200 % and not for one at 500 %; the answers of `level_clips` and `set_loudness` have `loudness` and not `captions`; `words` of a clip at 200 % at half their times; a project from before with a clip at 50 % opens and is now heard; window test for the effect list. **By ear:** a word cut off right behind a slow clip; each effect at its usual value on real speech; ducking on a talking video with a song; slow and fast speech.

### 4.10 Documents

`plans/results/25-sound.md` with the measurements; `DECISIONS.md` ("Clips with a speed are heard", which ends the rule from the web app that `is_silent` names; "Ducking is live"; "Loudness is a volume in the document"), next free numbers; AGENTS.md of the changed folders (in `src/engine`: how to add a sound effect, that a filter's delay must be measured); the catalog's "Now" column and stage table; [README.md](README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Old projects sound different: clips with a speed are heard | Confirmed by the user (§6). Whoever doesn't want it mutes the clip. |
| Noise from B-roll ducks the music | The threshold, the prompt; a choice of the key tracks can come later |
| `reduce_noise` learns the noise while it plays, so a jump sounds a little different from playing through | The running in. If it is audible: 2 s for this effect. |
| Effects cost so much that playback stutters | 14 effects at once need under 5 % of one core by the measurements; the mixer has its own thread |
| Four more tools for the agent | `set_master_volume` is only useful with `set_loudness`; if the old evaluation cases suffer, offer it to the window only |

## 6. Decisions

Confirmed by the user, the first on 2026-12-30, the others on 2027-01-01:

1. **Clips between 25 and 400 % speed are heard,** also in present projects.
2. **Ducking by level,** not by recognised speech: any sound on the other tracks counts.
3. **These 14 effects.**
4. **The limiter is always on** and has no setting.

## 7. Changes while building

Built on 2027-01-02, all steps; numbers in [results/25-sound.md](results/25-sound.md).

**Decided while building, not confirmed by the user:**

- `level_clips` with a `track_id` levels all clips of that track, not only those with speech. Clips that have the right volume already get no request; if that is all of them, the answer says so.
- If the loudness of one of the clips isn't measured, `level_clips` changes nothing and names the files. A layer that failed counts as not measured.
- `set_sound_effects` refuses a clip whose file has no sound in every mode, also `remove`. With several clips selected the window leaves such clips out.
- Several notes of one answer are joined in its one field `note`.
- "Match Loudness" works on all selected clips on the kind of track of the last one, not only on one clip.
- The header of a track has no speaker icon, but a button "Mute". It stays; the new button with a speaker opens volume, pan and ducking.
- What the window says when something couldn't be done is the note that the agent gets, in the same words.

**Different from the plan:**

- `set_effects` and `set_sound_effects` share their checks in the new `src/operations/support/effect_list.hpp`.
- The description of `update_track` names the sound; `tests/fixtures/tools.json` and `agent_tools.json` were changed by hand for it.
- The project from before with a clip at 50 % is tested as the case `c3` of `tests/cases/playback/audio_plan.json`, not with a project file of its own: the format of the file didn't change.
