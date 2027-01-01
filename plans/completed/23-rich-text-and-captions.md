# 23: Rich text and captions

Stage C of the [editing catalog](../editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | needs-retest |
| reviewed_revision | git blob `d4677aa48c4c3202913c125d7f9e368fa50ce77a` (before the changes from round 2) |
| review_evidence | [Round 1](../critiques/23-rich-text-and-captions-goldfish-round-1.md) and [round 2](../critiques/23-rich-text-and-captions-goldfish-round-2.md), both 2026-12-30: changes needed. All findings are worked in; no round has reviewed those of round 2 (round 3 was skipped: the user asked to implement). |
| blocked_by | none |
| next_action | None. [Results](../results/23-rich-text-and-captions.md). |

**Read first:** the root [AGENTS.md](../../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/footage`, `src/agent`, `src/timeline`, `src/app`, `tests` and `tests/cases`. All paths are from the repo root.

**Two meanings of "caption".** In `src/footage/` and `src/analysis/`, `captions` are the descriptions of shots that a model wrote. In this plan captions are the spoken words shown on the picture. New code for the second kind always says `caption track`, `add_captions` or `make_captions`, and nothing of it goes into `FootageLayers`.

## 1. Problem

A text has a size, a colour, one of three places and an optional box, all in one font. Short videos nearly always show the spoken words, and the transcript with a time for every word is already there. But today captions would be hundreds of single texts, made and styled one by one.

**Done when**

- a text can have another font, bold, italic, an outline, a shadow, a coloured box, a free place, rotation, alignment and automatic line breaks (TXT-2, 3, 4 without gradient and glow, 6; TXT-18 partly);
- texts can come in and go out with a ready-made movement (TXT-9; KEY-8 for words);
- "add captions" makes a caption track from the transcript, with 1 to 12 words at a time, and can highlight the word that is being said (CAP-1, 3, 4; TXT-14);
- captions can be corrected, split, joined and restyled all at once (CAP-6, 12; TXT-17), by the user and by the agent.

Texts of present projects look exactly as before.

**Not included:** several styles inside one text except for the word being said (TXT-5), saved styles, templates and lower thirds (TXT-7, 10, 11), credits, text on a path, counters, lists (TXT-12, 13, 15, 16), gradient and glow, speaker names (CAP-7, needs analysis), translation as a feature (CAP-8; the agent can do it by hand with `add_captions`), sounds and censoring (CAP-13, 14), caption files (CAP-9, 10: [plan 26](../26-export-options.md)), captions that move away from faces (CAP-2).

## 2. Technical plan

1. **`TextStyle` gets optional fields,** absent at today's look. So no project is converted and old texts stay as they are.
2. **A caption is an ordinary `TextItem`** with two additions: `words`, the time of each word, and its track says `captions: true`. Moving, ripple, undo, drawing and the timeline work without new code.
3. **The app groups the words, the model only chooses** how many words and which look (D-034). `make_captions` is an agent tool like `cut_silences`: it works out ordinary operations. The window uses the same function.
4. **The caption track is made anew after later cuts.** It is not live. `make_captions` replaces the caption track, and the agent is told to do it last.
5. **Fonts are 11 families that every Mac has,** by name, next to the bundled one. No font files are added.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Captions worked out live from the transcript, stored only as settings | The document would no longer say what is seen, a corrected word would have no place, and `playback/` would need `footage/` |
| One item that holds all captions | Cutting, moving and the timeline would need code of their own for it |
| Any installed font | A project would look different on another Mac without anyone noticing |
| Bundled fonts from Google Fonts | Possible later. It adds megabytes and licences without need. |
| Rich text as HTML or Markdown in `text` | The model would have to write markup, and old versions would show it as text |
| A style per caption track instead of per item | Two places would say how a text looks. `set_text_style` for a whole track does the same for the user. |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 1 | Style fields and drawing (§4.1, §4.2) |
| 2 | Movements (§4.3) |
| 3 | Words and captions: document, operations (§4.4, §4.5) |
| 4 | `make_captions`, the agent (§4.6) |
| 5 | The window (§4.7), documents (§4.9) |

### 4.1 Style

New optional fields of `TextStyle` (`rfl::Description<"…", std::optional<…>>`), after `background`. A field is absent at its usual value. New `src/document/text_style.hpp/.cpp` has an accessor for each, with the usual value, and `normal(TextStyle)`, which removes usual values. Nobody else unwraps the fields.

| Field | Values (usual) | Meaning |
|---|---|---|
| `font` | a literal of 12: `dejavu_sans` (usual), `helvetica_neue`, `avenir_next`, `futura`, `georgia`, `didot`, `american_typewriter`, `menlo`, `impact`, `arial_rounded`, `marker_felt`, `chalkboard` | the family |
| `bold`, `italic` | bool (false) | if the family lacks it, Qt makes one |
| `align` | `left` (usual), `center`, `right` | of the lines within the block |
| `x_percent`, `y_percent` | -100..100 (0) | moves the block away from `position`, in percent of the canvas width and height |
| `width_percent` | 10..100 (absent: no line breaks) | lines are broken at this part of the canvas width |
| `rotation_degrees` | -360..360 (0) | clockwise about the middle of the block |
| `letter_spacing_percent` | -20..100 (0) | of the font size |
| `line_spacing_percent` | 50..300 (100) | of the usual line distance |
| `uppercase` | bool (false) | only as shown; the text stays |
| `outline_percent` | 0..30 (0) | width of the line around letters, in percent of the font size |
| `outline_color` | `#RRGGBB` (`#000000`) | |
| `shadow_percent` | 0..30 (0) | black at 60 %, that far down and to the right, in percent of the font size, soft edge of the same size |
| `box_color`, `box_opacity_percent` | (`#000000`), 0..100 (50) | of `background` |
| `box_corner_percent` | 0..50 (0) | of the box's height |
| `highlight_color` | `#RRGGBB` (absent) | colour of the word being said (§4.4) |
| `highlight_box_color` | `#RRGGBB` (absent) | box behind that word |

The font names for Qt, in one table in `src/engine/drawing/text_painter.cpp`: Helvetica Neue, Avenir Next, Futura, Georgia, Didot, American Typewriter, Menlo, Impact, Arial Rounded MT Bold, Marker Felt, Chalkboard SE. All 11 were found on macOS 26.5 on 2026-12-30, some in `/System/Library/Fonts/Supplemental`. Check them once on macOS 13 if a machine is at hand; if a family is missing, the bundled font is used.

**Two patches.** `TextStylePatch` (`text_common.hpp`) keeps today's four fields and stays the one of `add_text` and `update_text`, so their schemas don't change. The new `FullStylePatch` has all fields and is only in `set_text_style` and `add_captions`: it costs about 900 tokens each time it is sent with every request. `add_text`'s and `update_text`'s descriptions stay; the prompt says that everything else about a text's look is `set_text_style`.

In `FullStylePatch` a `null` leaves a field as it is, like now. `width_percent` also takes 0: no line breaks, stored as absent; 1 to 9 is `value_out_of_range`, checked in the operation, because the document's own check would end the agent's whole run. To remove a highlight, `highlight_color` and `highlight_box_color` also take `"none"`; their type is therefore a string with a pattern, `^(#[0-9A-Fa-f]{6}|none)$`.

### 4.2 Layout and drawing

`src/playback/text_layout.*`:

- New `std::vector<std::string> break_lines(const std::string& text, double max_width, const std::function<double(const std::string&)>& width_of)`: keeps the text's own line breaks and adds one before the word that would make a line too wide. A word that is too wide alone stays whole.
- `text_layout` uses the accessors: `x` of a line by `align` within the block; the block moved by `x_percent` and `y_percent`; the line distance times `line_spacing_percent`. `TextBox` gets the `rotation`. The middle of rotation and scale stays what `paint_text` uses today: that of the box, or without a box that of the letters' ink, before outline and shadow are added. Another middle would move present texts with an animated scale. With all fields absent the result is the same as now, which the present cases check.

`paint_text` (`text_painter.cpp`):

1. Text to show: uppercase if set (`QString::toUpper`), then `break_lines` with `QFontMetricsF` if `width_percent` is set.
2. Measure and lay out as now. The ink rectangle grows by outline, shadow and highlight box, so that nothing is cut off. Today it is then limited to the canvas; for a text with a rotation, limit it instead to the square around `middle` that covers the canvas at any angle (half its side: the largest distance from `middle` to a corner of the canvas).
3. Paint in this order: box, shadow, highlight box, outline, letters. The outline is a `QPainterPath::addText` stroked with twice the width, round joins, under the letters. The letters are painted with `drawText`, so emoji keep their colours. The shadow is the text's alpha painted once in black, made soft with three box blurs on the `QImage`.
4. The word being said: its lines and x positions come from `QTextLine::cursorToX` of a `QTextLayout` with the same font, so that right-to-left text works too. Its letters are painted again in `highlight_color`, with a clip on the word's rectangle.

Rotation is done by the GPU, or a turning text would be painted anew: `image.vert` gets a rotation about a point (a new `vec4 turn`: cosine, sine, and the point). `place` there is a part of the canvas from 0 to 1, so the turn also needs the canvas size, or a wide canvas distorts it: it goes into the free values of `more`. `draw_image` gets it as an argument with a default of none. `TextImage` already carries `middle`. An animated scale and the rotation use the same middle.

`TextLayer` (`scene.hpp`) gets `std::optional<int> word` (the index being said), and the values of `TextMotion` (§4.3). The cache of text images in `FrameDrawer` compares by hand: `same_style` lists the four fields of today. It must compare all style fields except `rotation_degrees`, `enter` and `leave`, and also `word`, `letters` and `words`; not `rise`, opacity and scale. The scale of a movement is kept apart from that of keyframes and isn't part of `text_zoom`: the image is only drawn larger or smaller, so `pop` doesn't paint a text three times. A text with `pop` is painted for the area that is visible at scale 0.5 (`visible_area` in `text_painter.cpp`), or a text wider than the canvas would show cut edges while it is small.

### 4.3 Movements

`TextStyle` gets `enter` and `leave`, literals: `none` (usual), `fade`, `pop`, `rise`, `type`, `words`. `leave` has only `none`, `fade`, `pop`, `rise`. New `src/playback/text_motion.*`:

```cpp
/// `rise`: how much lower, as a part of the canvas height. `letters`, `words`: how many are shown.
struct TextMotion { double opacity = 1; double scale = 1; double rise = 0; std::optional<int> letters, words; };
/// `at` in ms from the start of the text; below 0 counts as 0 (§4.4).
TextMotion text_motion(const TextItem& item, double at);
```

With `p = clamp(at / T, 0, 1)`, `T = min(250, duration / 2)`; for `leave` `p = clamp((duration - at) / T, 0, 1)`:

| Movement | Result |
|---|---|
| `fade` | opacity `p` |
| `pop` | `b = 1 + 2.70158·(p−1)³ + 1.70158·(p−1)²`; scale `0.5 + 0.5·b`; opacity `min(1, 3p)` |
| `rise` | `rise = (1 − (1 − (1−p)²))·0.05` of the canvas height, downwards; opacity `p` |
| `type` | letters shown: `ceil(n · min(1, at / min(40·n, 0.6·duration)))`, at least 1 |
| `words` | words shown: up to the last one that has begun (§4.4), at least 1. Built in step 3, with `TextItem.words`. Without `words` in the item, the words are spread evenly over 60 % of its duration. |

Opacity and scale are multiplied with those from keyframes, `enter` with `leave`. Letters that aren't shown yet are left out when painting, but the layout is that of the whole text, so nothing jumps. `n` and `letters` count the code points of the stored text without white space. Uppercase can change their number (ß becomes SS), so the painter shows the part `letters / n` of the letters as drawn, rounded up.

### 4.4 Words and caption tracks in the document

```cpp
struct WordTime { Ms start_ms = 0; Ms end_ms = 0; };   // from the start of the text
```

- `TextItem.words`: optional, one `WordTime` per word of `text`, words being separated by white space. In order, not overlapping, each at least 1 ms, within the text's duration. `validate_document` checks this.
- `OverlayTrack.captions`: `optional<bool>`, absent instead of false. At most one track has it (checked by `validate_document`).
- **The word being said** at a frame is the last one whose `start_ms` is not after the time since the text's start. Before the first word: none. So the highlight stays through short pauses. **The time since the start counts as at least 0:** a text appears at the nearest frame, which can begin a few ms before its start, and its first word must be highlighted there already. `scene_at` sets `TextLayer.word` only if the style has `highlight_color` or `highlight_box_color`; otherwise the cache would hold many equal images.

**`words` when a text changes** (a helper `fit_words(TextItem& item, const TextItem& before)` in `text_common.cpp`, used by every operation that changes a text):

1. Another number of words: the times are spread over the whole span from the first start to the last end, by number of letters.
2. If the end stays and only the start changes (a trim), the words keep their time on the timeline; otherwise they move with the text.
3. Then limited to the text's duration. Words that fall outside are given 1 ms at the edge; if there isn't room for all, `words` is removed.

### 4.5 Operations

All in `src/operations/edits/`; checklist in `src/operations/AGENTS.md`.

| Operation | Params | Does |
|---|---|---|
| `add_captions` | `captions`: 1 to 500 of `{text, start_ms, duration_ms, words?}`; `style` (patch); `mode`: `replace` (default) or `add` | `replace`: makes a caption track on top of all tracks, or empties the present one. `add`: puts more onto it. |
| `set_text_style` | `text_ids` (1 to 500) or `track_id` (all texts on it); `style` | the patch for all of them |
| `split_text` | `text_id`, `at_ms` | two texts. With `words`: at the start of the word nearest to `at_ms`, the first word excepted. Without: the text is divided at the word boundary nearest to the same part of its letters. Movements: `enter` stays with the first, `leave` with the second. Keyframes: both keep all of them, those of the second moved by the time of the cut (they may lie before 0), so every value stays at its moment. |
| `join_texts` | `text_ids` (2 to 20, on one track) | one text from the first start to the last end, texts joined by a space, `words` if all have them; style and keyframes of the first. Another text of the track that starts between them: `texts_between` (new). |
| `replace_in_texts` | `find`, `replace` (may be empty), `track_id?`, `whole_words` (default true), `match_case` (default false) | in all texts or on one track. A text that would become empty is deleted. |
| `find_texts` (read only) | `find?`, `track_id?`, `start_ms?`, `end_ms?`, `limit` (default 50, at most 200) | id, start, duration and text, in order of time, and how many there are in all |

- Rules: `text_not_found`, `track_kind_mismatch`, `track_locked`, `too_short`, `negative_time` and the text checks of `check_text` as elsewhere. New: `words_mismatch` ("2 words in the text, 3 times", field `captions.<i>.words`), `words_invalid` (words of a caption out of order, overlapping, shorter than 1 ms or after its `duration_ms`; field `captions.<i>.words.<j>`; without it `validate_document` would throw an `InvariantViolation`, which ends the agent's run), `cannot_split_text` (only one word, or `at_ms` outside), `no_captions` (`add` without a caption track: "use mode replace first"), and `nothing_to_change` if `replace_in_texts` finds nothing.
- **Ids:** in `split_text` the first part keeps the id and the second gets a new one. `join_texts` keeps the id of the first and makes none.
- **Joined texts can overlap in time.** Then each word begins no earlier than the one before it ends; a word with less than 1 ms left makes `words` absent.
- `replace_in_texts` over all tracks refuses with `track_locked` only if a text on a locked track would change.
- `set_text_style` needs exactly one of `text_ids` and `track_id`, otherwise `params_invalid`.
- An `outline_color` without `outline_percent` gives a text that has no outline one of 8 percent. Otherwise the edit would change nothing that is seen (added after the evaluation).
- `add_captions` takes an id for the track first (if one is made), then one per caption. The track's name is "Captions", `sync_lock` true, so that later ripples move captions with their clips.
- **New titles must not land on the caption track,** which is on top and is emptied by the next `replace`: `overlay_track_for` without an id skips it. If there is no other overlay track: `no_overlay_track`, as today without any. Where the window adds a text without a track (`EditorSession::addText`), it makes one in the same group.
- **Texts don't move on or off the caption track:** `update_text` with another `track_id` and `add_text` with the caption track's id are refused with `caption_track` (new): "use add_captions with mode add". A title there would be deleted by the next `replace`, and a caption elsewhere would stay and be seen twice. A drag between them is refused in the same way, because it goes through `update_text`.
- `delete_track`: the agent may only delete empty tracks; the caption track is the exception, with and without `force`, so that "remove the captions" works. The description says so ("The caption track can always be deleted"); change it in the fixtures too. `move_track` and `update_track` work as on any other.
- `describe.cpp` gets a sentence for each operation and rule.

### 4.6 `make_captions` and the agent

New `src/agent/tools/caption_tools.hpp/.cpp`:

```cpp
struct CaptionOptions { std::string track_id; std::optional<int> max_words; std::optional<std::string> look; std::string position; };
struct CaptionPlan { std::vector<OperationRequest> requests; int count = 0; rfl::Generic::Object notes; };
CaptionPlan plan_captions(const ProjectDocument&, const FootageIndexes&, const CaptionOptions&);
```

It is offered as the tool `make_captions` next to the cut tools (extend `BulkCut` to a general "planned edit": `ranges` becomes `count`, `removed_ms` optional; rename the types to `PlannedEdit` and `PlannedEditTool`). Params: `track_id` (whose speech; default Main), `max_words` 1..12, `look`, `position` (`top`, `center`, `bottom`; default from the look). **Without them:** `highlight` with 3 words if the canvas is higher than wide, otherwise `plain` with 4. `plan_captions` decides that, so the window and the agent agree.

[D-040](../../DECISIONS.md) says to look again when such a tool needs something the three cut tools don't share, or is wanted in the window. Both are true here. Answer to log: one general type for all four, with functions such as `plan_captions` that the window can call too. The three cuts stay in `bulk_cuts.*`, captions get their own files.

**Grouping.** Take `map_to_timeline(track).words()`. Start a new caption before a word if

- the current one has `max_words` words, or
- the pause before the word is over 600 ms, or
- the word before ends with `.`, `!`, `?`, `…`, `。`, `！` or `？`, or
- one of the two words is from a language with spaces and the other isn't, or
- the caption would be longer than 84 letters.

A caption begins with its first word. Its end: the next caption's start if that is less than 200 ms after the last word's end; otherwise 300 ms after the last word, but not past the next start or the end of the last clip on the track. `text` is the words with single spaces, trimmed. Words shorter than 1 ms get 1 ms. Captions shorter than one frame are joined with the next, or with the one before if there is none; then `max_words` may be exceeded by that word. **Languages without spaces** (Chinese, Japanese, Thai): `is_spaced` is private to `src/analysis/transcript.cpp`, which `agent` may not include. Move it to `src/footage/tokens.*`, and give `Sentence` (`footage.hpp`) `bool spaced = true`, set from the file's language where `TimelineFootage` is made, because one track can hold files in several languages. For these the words are joined without spaces. Their word count wouldn't match the text, so they get no `words`. If the first caption is of this kind, `highlight` falls back to `plain` for all with a note if it was asked for, silently if it was the default.

**Looks.** `u` is the smaller side of the canvas. Sizes are rounded and at least 8.

| Look | Style |
|---|---|
| `plain` | `helvetica_neue`, bold, size `0.05u`, white, outline 8, centred, width 80, bottom |
| `box` | the same without outline, `background` with box opacity 70 and corner 20 |
| `highlight` | `avenir_next`, bold, uppercase, size `0.09u`, white, outline 12, `highlight_color` `#FFD60A`, centred, width 80, bottom, `enter` `pop`; `y_percent` -15 at the bottom, 0 in the centre, 15 at the top |

Up to 5000 captions, 500 per request: the first with `replace`, the others with `add`. More: an error result that says to use more words per caption. `cut_silences`, `cut_fillers` and `split_at_shots` keep their answer `cut: {ranges, removed_ms}`, also with a `removed_ms` of 0; this one answers `captions: {count, …}`: how many captions, from where to where, the first three texts, and notes: speech not indexed yet, or only partly. Without words: no requests and a note, as in `cut_silences`.

**The project as the agent sees it** (`src/agent/project_view.cpp`): a caption track appears without its items: `{"id", "kind", "name", "captions": true, "count": 214, "start_ms", "end_ms", "style"}`. They are found with `find_texts`. `style` is that of the first caption. Captions reach the model in more places, and must be left out of all: `texts` and `timeline` of `get_project` (`read_tools.cpp`, `format_timeline`), `first_item` and `last_item` of the outline, and `get_clips`. They don't count in `is_large` either, or 60 captions would hide the clips of a small project. In the list of changes after an edit (`changes_view`), captions are counted in `changed_captions`, not listed. A caption track has `count` but no `item_count`.

**The prompt for "Revise"** (`operation_lines` in `src/agent/prompts/revise_prompt.cpp`) writes the params of up to 50 earlier operations in full: 5000 captions would be about 1 MB, and the call would fail. There `add_captions` becomes `add_captions {"mode": …, "count": …, "start_ms": …, "end_ms": …, "style": …}`, and more than 10 ids in `text_ids` become their number. `evals/support/revise_prompt.py` mirrors this file.

**A proposal with captions must stay readable.** `ReviewCard.qml` shows every line of `compare_documents`, so 1000 captions would be 1000 rows above "Apply". `compare_documents` counts the texts of the caption track instead: one `DocumentChange` for each `ChangeKind`, with `Item::captions` and a new `int count`, shown as "412 captions added", "412 captions removed", "3 captions changed".

**Prompt** (`system_v4.md`), new part "Texts and captions": captions with `make_captions`, always as the last step, and again after cuts, because captions don't follow the speech by themselves; it replaces corrected captions, so say so; a wrong name in the captions is `replace_in_texts`; restyle all with `set_text_style` and the caption track's id; leave out `look` and `max_words` unless the user asks for something, because the app chooses them; after a cut, captions from the part that was removed stay and lie under the later ones until they are made again. For a translation: read all pages of `find_texts` first, because `add_captions` with `replace` deletes what is there; then `add_captions` with the same times and without `words`.

**Evaluations** (`evals/eval_agent.py`, cases 20 to 22; compare the older ones with the [run of plan 22](../results/22-agent-eval-2026-12-30.md), where only case 11 failed; `evals/support/document.py` gets the new fields):

| Request | Passes if |
|---|---|
| "Add captions" | one caption track; all spoken words of the main track are in it in order, 4 at most in each (the project is 16:9); clips unchanged |
| "Cut the silences and add captions with three words at a time" | no caption has over 3 words, and every caption lies over speech of the cut timeline (±400 ms) |
| "Make the title yellow with a black outline" on a project with a title | that text has a yellow colour (red and green over 200, blue under 100) and an outline above 0; its text is unchanged |

`Case` and `run_once` have no footage today, but `run_agent` takes it: `Case` gets `footage`, with a made-up transcript for case 20 and silences too for case 21. Its first line and `evals/AGENTS.md` say "19 requests": now 22.

### 4.7 The window

- The text section of `InspectorPanel.qml` moves to a file of its own, `src/app/qml/panels/TextProperties.qml`, and gets: font (`ComboBox`, each name in its own font), bold and italic buttons, alignment, sliders for size, place, rotation, width, outline and shadow, colours with the present colour control, box, movements. `EditorSession::changeText` already takes a map: it sends the text and its times through `update_text`, and everything of the style through `set_text_style`.
- **Captions:** a button "Captions…" next to "Add text" opens `CaptionsDialog.qml`: words at a time, look with a small preview picture each (both start at the default of §4.6), whose speech (only if there are several tracks with speech). If a caption track exists: "This replaces the present captions, also those you corrected." It calls `EditorSession::makeCaptions(track, words, look)`, which uses `plan_captions` (`app` may include `agent/`) and applies all requests as one group. The footage comes from the project as for the agent (see `agent_controller.cpp`). Without a finished transcript the button is off and says why; it is also off while a proposal is shown (`can` gets `captions`).
- A caption selected: the panel also has "Style all captions like this" (`set_text_style` with the track). Splitting and joining need no buttons of their own (see below).
- **The commands of plan 22 also work on texts.** They are worked out in `src/timeline/quick_edits.*`, where this belongs too, and `can` in `EditorSession` says when they are possible:
  - `S`: `split_text` if a text is selected and the playhead is inside it; otherwise the clip, as now.
  - "Join with the one before" (menu, now for clips only): `join_texts` for the selected text and the one before it on its track, or for all selected texts of one track.
  - Paste properties (⌥⌘V) from a copied text to the selected texts: `set_text_style` with every field, usual values too and `"none"` for an absent highlight, because a field that is left out stays as it is. From a clip to texts, or the other way round: nothing.
- **Several texts selected:** today only "Delete" is shown. Now the style controls show the values of the last one and change all, with `set_text_style`. The text itself and its times are hidden. With clips and texts selected it stays at "Delete". More than 500 texts: several requests in one group. More than 20: "join" is off.
- The timeline shows a caption track like any overlay track. `TimelinePanel.qml` makes a `ClipBlock` for every item and hides those out of view. Measure with 2000 captions: opening the project at most 1 s longer, scrolling and zooming without visible stutter. If that fails, give the `Repeater`s a `QSortFilterProxyModel` that only holds the items in view plus one screen on each side.

### 4.8 Tests

**`tests/cases/operations/`:** a file per operation, with every rule of §4.5.

**Playback, by hand:**

| Case | Expected |
|---|---|
| `break_lines("one two three four", 90, 10 per letter)` | `one two`, `three`, `four` (`three four` would be 100) |
| the same with `"a\nbb ccccccccccc"` at 50 | `a`, `bb`, `ccccccccccc` |
| line of width 100 in a block of 300 on 1920 | x = 810 left, 910 centre, 1010 right |
| `y_percent` -15 on 1080 | the block 162 px higher |
| words at 0-400, 450-600; time 420 | word 0; at 450 word 1 |
| a text at 1340 ms, 60 fps, first word at 0, frame 80 (1333.3 ms) | word 0 |
| `fade`, duration 1000, at 125 | opacity 0.5 |
| `fade` both ways, duration 300, at 75 | `T` = 150: opacity 0.5 |
| `rise` at 125 of 250 | `(1−p)²` = 0.25: `rise` 0.0125 (13.5 px of 1080), opacity 0.5 |
| `pop` at `T` | scale 1, opacity 1 |
| `type`, 10 letters, duration 1000, at 200 | 5 letters |

**Grouping,** `look` `plain`, words in ms: Hello 0-400, and 450-600, welcome 600-1000, back 1050-1300, to 1350-1450, the 1450-1550, show. 1550-2000, Today 2900-3200; the last clip ends at 5000; `max_words` 4:

| Caption | From | To |
|---|---|---|
| Hello and welcome back | 0 | 1350 (the pause to the next is 50) |
| to the show. | 1350 | 2300 |
| Today | 2900 | 3500 |

Its first `words`: 0-400, 450-600, 600-1000, 1050-1300; those of the second begin with 0-100.

**`fit_words`:** "Helo and" → "Hello and": times stay. "Hello and" (0-400, 450-600) → "Hello": one word 0-600. Start trimmed from 0 to 100 with the same end: 0-300, 350-500.

**Drawing** (`tests/drawing_test.cpp`): a text with only today's fields gives the same pixels as before; outline pixels outside the letters have the outline's colour; the highlighted word's box covers that word and not its neighbour; rotation 90° makes a wide text high, also one of 1500 px at `position` `center` on a canvas of 1080 × 1920, whose ends (210 and 1710) must be there; the same text at another `rise` uses the same image (`FrameDrawer` gets `int texts_painted() const` for this).

**Agent and window:** `make_captions` with a scripted model, on a project with a speech gap and with a half-made transcript; the views of a project with 10 and with 300 captions have none of their texts, and the clips of both are listed; `add_text` after `make_captions` goes to another track; `add_captions` with a word at 400-600 in a caption of 500 ms is `words_invalid` and the run goes on; joining 0-1000 and 500-1500 gives a valid text; the prompt for "Revise" after 1000 captions is under 20 KB; the comparison after 1000 captions has one line for them; without `look` and `max_words`, 1080 × 1920 gives `highlight` with 3 and 1920 × 1080 `plain` with 4. In `window_test.cpp`: captions from the dialog are one undo step; a slider changes two selected texts in one step; ⌥⌘V from a plain text to a highlighted one takes the highlight away. In `timeline_test.cpp`: `S`, join and paste for texts.

**Present tests that change:** `ToolSchemas.AreExactlyTheWebApps` and `OffersTheWebAppsTools` compare the tools with fixtures and count them. `add_text` and `update_text` stay as they are; only the description of `delete_track` changes, in `tests/fixtures/agent_tools.json` and `tools.json`, by hand. The number of tools beyond the web app's grows in `tests/operations_test.cpp` from 11 to 17 (step 3) and in `tests/agent_test.cpp` from 19 to 25 (step 3) and 26 (step 4).

**Measure** with a new option `--captions` of `editor --measure-cuts` (`src/app/main.cpp`, `src/app/playback_test/measure_project.*`, next to `--dissolve`; part of step 4): captions with `highlight`, two words per second, over the 4K60 clip: at most 1 % of the pictures dropped. If more: paint the next word's image ahead of time.

### 4.9 Documents

`plans/results/23-rich-text-and-captions.md`; `DECISIONS.md` ("Captions are texts with word times", "Fonts are those of macOS"), next free numbers; AGENTS.md of the changed folders (in `src/footage` and `src/analysis` one line on the two meanings of caption); the catalog's "Now" column and stage table; [README.md](../README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Captions don't match after later cuts | Sync lock moves whole captions. **Those that start inside a removed range stay where they are,** and the later ones move on top of them: after a cut from 10 to 20 s, two captions are seen at once. The prompt and the dialog say to make them again. A check in `find_issues` ("captions out of date") can follow if it happens often. |
| Corrected captions are lost when made again | The dialog and the agent say so. Corrections of names can be repeated with `replace_in_texts`. |
| The two full patches and seven tools make every request to the model more expensive | Only `set_text_style` and `add_captions` have the full patch (§4.1). Measure the tokens of all tool definitions before and after, and write them into the results. |
| Seven more tools make the agent worse at the old cases | Run `evals.eval_agent` after step 4 with 5 runs and `gemma4-12b`. If an old case other than 11 falls below 4 of 5: offer `split_text` and `join_texts` to the window only, which needs a flag in `OperationSpec` and a decision. |

## 6. Decided by the user on 2026-12-30

1. **Captions aren't live.** They are made again after cuts, and corrections are lost then.
2. **One caption track per project, for now.** A second language would need a change.
3. **The 12 fonts, and the 3 looks** with their colours.
4. **Vertical videos start with `highlight` and 3 words,** others with `plain` and 4.
5. **Movements are part of the style,** with a fixed length of 250 ms.
