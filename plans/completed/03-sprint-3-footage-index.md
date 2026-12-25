# Sprint 3: footage index and look tools

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

Status: **implemented** (2026-11-12); see §6 for where the implementation differs from the design. Research and measurements: [results/2026-11-12-agent-vision-research.md](../results/2026-11-12-agent-vision-research.md).

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/agent/AGENTS.md`, `app/media/AGENTS.md`, `app/jobs/AGENTS.md`, `app/db/AGENTS.md`, `app/api/AGENTS.md`; [frontend/AGENTS.md](../../frontend/AGENTS.md) and `frontend/src/features/library/AGENTS.md` for step 6.

## 1. Problem

The agent edits blind. It knows each asset's duration and resolution, but nothing about what is in the footage. It can do "trim the first 5 seconds" but not "cut the silences", "remove the ums", "cut from where I say 'okay so'", or "cut the part where the mug falls".

Sending whole videos to a vision model on every request is slow, costly, re-sent each turn, and only as precise as the frame sampling (we measured errors of half a second to a second at 2 fps).

## 2. Technical plan

Two parts, modelled on how a film editor works with an assistant editor.

**A. The footage index (the "log").** When an asset is uploaded, a background `analyze` job builds an index of the source file in four layers:

| Layer | What | How |
|---|---|---|
| `silences` | Ranges of near-silence | FFmpeg `silencedetect` |
| `transcript` | Sentences, each with word-level timings | `faster-whisper` model `small`, CPU, int8 (NRP has no speech-to-text endpoint) |
| `shots` | Shot boundaries; long shots split into chunks of 10 s or less | FFmpeg `scdet` |
| `captions` | One sentence per shot describing what is visible | 2×2 keyframe grid sent to a vision model on NRP |

Each layer is stored and tracked separately, so a failed or slow layer does not block the others. All index times are **source** milliseconds (positions in the asset file).

**B. The agent sees the index, and can look.**
- **Timeline mapping.** A pure function maps the index of every clip's source range onto the **timeline**. The agent only ever sees timeline times. It never converts source time; earlier evals showed models get this conversion wrong.
- **Footage log in the system prompt.** Shots with captions, sentence-level transcript and silences, in timeline order, within a size budget.
- **Three new read-only perception tools:**
  - `get_transcript(start_ms, end_ms)` returns word-level timings.
  - `find_in_transcript(query)` finds a phrase.
  - `view_frames(start_ms, end_ms, count)` returns labeled frames as images.

  The agent zooms from coarse to fine with `view_frames` before cutting on a visual event.
- **Rule 3 still holds.** Perception tools only read, so the agent still changes the document only through operations.

**Model:** the agent becomes a single vision-capable model, **`gemma4-12b`**. It accepted video, frames and tools in our probe, and was faster than `qwen3-vl`. Switching `LLM_AGENT_MODEL` is gated on passing both evals in step 5. The same model writes captions (`LLM_VISION_MODEL`).

**Frontend:** a per-asset index status badge (Indexing / Indexed / Index failed with Retry) in the media library. No transcript panel this sprint.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Send the whole video (`video_url`) with every agent request | Cost and latency grow with length and are paid every request. Cut precision is limited to the sampling rate. Measured: 32–260 s per request on an 8 s clip. |
| Frames only, no index | The agent would have to scan the whole video visually to find anything. Speech edits, the most common kind, need exact word timings that frames can't give. |
| Index only, no `view_frames` | Captions are coarse (one sentence per shot of up to 10 s). Visual cuts need frame-level checking. |
| Two models: text planner (`qwen3-small`) plus a vision model as a "describe" tool | An extra model hop per look, and a lossy text handoff. **Kept as the fallback** if `gemma4-12b` fails the evals (§4.9). |
| PySceneDetect for shots | Better detector, but pulls in OpenCV. FFmpeg `scdet` is already installed and good enough for cuts. Revisit if shot quality is poor. |
| Whisper `base` / `large-v3-turbo` | `base` makes noticeably more mistakes. `large-v3-turbo` runs near real time on CPU (a 10-minute video takes about 10 minutes). `small` is the chosen balance and the model name is configurable. |
| Store the index as files in storage | Per-layer status and partial updates are simpler as rows. Sizes are fine for MySQL JSON (a 1-hour transcript is roughly 0.5–1 MB). |
| Transcript panel in the frontend now | Useful, but a bigger step. Badges are enough to see indexing progress. |

## 4. Detailed implementation

### 4.1 Domain models: `backend/app/domain/footage.py` (new, pure)

Plain Pydantic data. All `*_ms` fields are integer **source** ms, with `start_ms < end_ms`.

```python
class Silence(BaseModel): start_ms: Ms; end_ms: Ms
class Word(BaseModel): start_ms: Ms; end_ms: Ms; text: str          # text as Whisper wrote it, incl. leading space/punctuation
class Sentence(BaseModel): start_ms: Ms; end_ms: Ms; text: str; words: list[Word]   # a Whisper segment
class Shot(BaseModel): start_ms: Ms; end_ms: Ms; caption: str | None = None

class SilencesData(BaseModel): items: list[Silence]
class TranscriptData(BaseModel): language: str; sentences: list[Sentence]
class ShotsData(BaseModel): items: list[Shot]          # contiguous, covers 0..duration
class CaptionsData(BaseModel): captions: list[str | None]  # same length/order as shots; None = failed for that shot

LayerName = Literal["silences", "transcript", "shots", "captions"]
LayerStatus = Literal["pending", "running", "ready", "failed", "skipped"]

@dataclass(frozen=True)
class FootageIndex:      # what the agent side receives for one asset; layers that aren't ready are None
    asset_id: AssetId
    silences: SilencesData | None
    transcript: TranscriptData | None
    shots: list[Shot] | None          # shots merged with captions
    status: dict[LayerName, LayerStatus]
```

**Timeline mapping (pure).** It lives in the same module:

```python
@dataclass(frozen=True)
class TimelineFootage:
    silences: list[Silence]       # timeline ms
    sentences: list[Sentence]     # timeline ms; words likewise
    shots: list[Shot]             # timeline ms
    pending: dict[AssetId, list[LayerName]]   # layers not ready, per asset used on the timeline

def map_to_timeline(doc: ProjectDocument, indexes: Mapping[AssetId, FootageIndex]) -> TimelineFootage
```

For each video clip in timeline order, take the items of that clip's asset that overlap `[source_in_ms, source_out_ms)` and convert each time with `t_tl = clip.timeline_start_ms + (t_src - clip.source_in_ms)`. Rules:
- **Silences and shots:** clamp to the clip's source range, then convert. Drop any that end up shorter than 1 ms.
- **Words:** keep a word if its midpoint falls inside the range (no clamping; a word is never cut in half).
- **Sentences:** keep a sentence if it keeps at least one word. Its start and end become those of its first and last kept words, and its text becomes the concatenation of the kept words.
- **Combining clips:** results from all clips are concatenated in timeline order. Two adjacent clips of the same asset that are contiguous in both timeline and source time produce adjacent silences or shots; merge silences that touch (`a.end_ms == b.start_ms`). Shots are not merged.
- **Pending layers:** if an asset's index is missing or a layer isn't ready, contribute nothing for that layer and record it in `pending`.
- **Gaps** contribute nothing.

The index of an asset that isn't on the timeline is irrelevant to the agent.

### 4.2 Database: migration `0002_footage_index.py`

New table `asset_analyses`:

| Column | Type | Notes |
|---|---|---|
| `asset_id` | `String(36)` FK `assets.id` ON DELETE CASCADE | PK part 1 |
| `layer` | `Enum("silences","transcript","shots","captions", name="analysis_layer")` | PK part 2 |
| `status` | `Enum("pending","running","ready","failed","skipped", name="analysis_status")` | |
| `analyzer_version` | `Integer` | the layer module's `VERSION` constant when the data was produced |
| `data` | `JSON`, nullable | the layer's `*Data` model as JSON; set only when `ready` |
| `error` | `String(500)`, nullable | short message when `failed`, reason when `skipped` |
| `updated_at` | `DateTime6` | |

Also extend the `job_kind` enum with `"analyze"`, both in `JobRow` and in the API `JobOut.kind` Literal.

Add `AnalysisRow` to `app/db/models.py`. Deleting an asset or project already cascades.

**Startup recovery:** in the same place `fail_interrupted_jobs` runs, also set every `running` analysis row to `failed` with `error="interrupted by restart"`.

### 4.3 Analyzers: `backend/app/media/analysis/` (new package)

Each module has a `VERSION = 1` constant, a **pure** part (argument building and parsing; unit-tested) and a thin async runner. All file access goes through `storage.local_path(asset.original_key)`, and temporary files go through `tempfile.TemporaryDirectory()`.

**`silences.py`**
- Pure `silence_args(path) -> list[str]`: `-hide_banner -nostdin -i <path> -vn -af silencedetect=noise=-35dB:d=0.5 -f null -`.
- Pure `parse_silences(stderr: str, duration_ms) -> SilencesData`: reads `silence_start: X` / `silence_end: Y` pairs. A trailing `silence_start` with no end closes at `duration_ms`. Floats are rounded to ms; anything under 500 ms is dropped.
- An asset with `has_audio == False` gets status `skipped`, reason `"no audio"`.

**`transcript.py`**
- Extract audio first: `-i <path> -vn -ac 1 -ar 16000 -f wav <tmp>/audio.wav`. Then run faster-whisper in a worker thread (`asyncio.to_thread`):
  ```python
  WhisperModel(settings.whisper_model, device="cpu", compute_type=settings.whisper_compute_type,
               cpu_threads=settings.whisper_cpu_threads, download_root=str(settings.whisper_model_dir))
  model.transcribe(wav, word_timestamps=True, vad_filter=True, beam_size=5)
  ```
- Cache the loaded `WhisperModel` in a module-level holder keyed by (name, compute_type), so it loads once per process.
- Pure `to_transcript(segments, info) -> TranscriptData` converts seconds to ms, drops words with `end <= start`, and drops segments left with no words.
- Behind a `Transcriber` protocol (`async transcribe(wav_path) -> TranscriptData`); tests use a fake.
- An asset with no audio gets `skipped` "no audio". An empty result is `ready` with no sentences.

**`shots.py`**
- Pure `scene_args(path)`: `-hide_banner -nostdin -i <path> -an -vf scale=320:-2,scdet=threshold=10 -f null -`.
- Pure `parse_cuts(stderr) -> list[int]` reads `lavfi.scd.time: X` and returns ms cut times.
- Pure `build_shots(cuts, duration_ms, max_ms=10_000, min_ms=1_000) -> list[Shot]`:
  1. Boundaries are `[0, *sorted(cuts), duration_ms]`.
  2. Merge any shot shorter than `min_ms` into its previous shot (into the next one if it is first).
  3. Split any shot longer than `max_ms` into equal parts, each `max_ms` or less.
  4. The result is contiguous and covers `[0, duration_ms)`.

**`captions.py`** (depends on `shots` being `ready`; otherwise `skipped` "shots not available")
- For each shot, extract 4 frames at 1/8, 3/8, 5/8 and 7/8 of the shot.
- Tile them into one 2×2 JPEG: each tile 384 px wide, made with one FFmpeg command per shot (`-ss` per input, `xstack` or `tile`).
- Send it to the vision model with this fixed prompt: *"These are 4 frames in time order from one shot of a video. In one sentence of at most 25 words, describe what is visible and what happens. No preamble."*
- At most `caption_concurrency` (4) shots at a time, and at most `caption_max_shots` (200) per asset. Shots beyond the cap get `None`.
- A single failed shot gets `None` and does not fail the layer. The layer is `failed` only if every shot fails.
- The model call goes through the existing `LLMClient`, using a second `NRPClient` instance built with `llm_vision_model`, so tests use `FakeLLMClient`.

**`LLMClient.complete` change:** make `tools` optional (`tools: Sequence[ToolDef] = ()`). When it is empty, omit both `tools` and `tool_choice` from the request. Update `FakeLLMClient` to match.

### 4.4 The analyze job: `jobs/handlers.py`

**Creating the job**
- `run_analyze_job(deps, ctx)`, with input `{"asset_id": str, "layers": [LayerName, ...]}`, registered in `make_handlers` as `"analyze"`.
- Runner concurrency: `analyze_concurrency` (default 1).
- Upload creates the job. After `ingest_upload` commits, the upload route (`api/projects.py` `upload_asset`) does three things:
  - creates `pending` rows for all four layers;
  - creates an analyze job with all four layers;
  - schedules it with `BackgroundTasks`, exactly like export.

  It does this through a service function `services/analysis.py: start_analysis(session, asset, layers) -> JobRow`. The route stays thin.

**Running the layers**
- Run the requested layers in fixed order: silences, transcript, shots, captions.
- For each layer:
  1. Set its row to `running` (short session).
  2. Run the analyzer.
  3. Write `ready` with data and version, or `skipped`, or `failed` with the error. Truncate the error to 500 chars; never include file system paths or secrets.
- A layer failure doesn't stop later layers, except that captions skip when shots aren't `ready`.
- Progress is `layers_done / layers_total`.

**Job outcome:** `succeeded` if no requested layer failed. Otherwise `JobFailed("analysis_failed", "<layer> failed: <error>; ...", {"layers": {name: status}})`.

**Re-analysis:** `POST /assets/{asset_id}/analyze` with optional body `{"layers": [...]}`.
- Default layers: every layer whose status is `failed`, or all four if `force=true`.
- Returns `409 analysis_running` if an analyze job for this asset is `queued`/`running`.
- Otherwise sets those rows to `pending`, starts the job, and returns `202` with the `JobOut`.

**Never hold a DB session across the analyzer run.** This matches the existing jobs rule.

### 4.5 API and schemas

- **`AssetOut` gains `analysis: dict[LayerName, LayerStatus]`**, always containing all four keys. Assets uploaded before this sprint have no rows; treat missing as `"pending"`. Re-analysis creates the rows. `services/projects.list_assets` loads the analysis rows in one query.
- **`GET /assets/{asset_id}/index`** returns the asset's source-time index: `{asset_id, layers: {name: {status, error, data}}}`. Used for debugging and later for a transcript panel.
- **`POST /assets/{asset_id}/analyze`** as in §4.4.
- **`services/analysis.py`** is new. It holds `start_analysis`, `load_indexes(session, asset_ids) -> dict[AssetId, FootageIndex]` (merges shots with captions), and `fail_interrupted_analyses`.

### 4.6 Footage log in the system prompt: `backend/app/agent/footage_log.py` (new, pure)

`format_footage_log(tl: TimelineFootage, budget_chars: int = 12_000) -> str` produces lines sorted by start time. Ties go in the order shot, then sentence, then silence. Times are `mm:ss.mmm` with the exact ms in brackets, because the model must reuse exact ms values:

```
[00:12.340 = 12340 → 00:15.900 = 15900] SHOT: a person at a desk talks to the camera
[00:12.400 = 12400 → 00:14.100 = 14100] SAID: "So today we're going to"
[00:14.100 = 14100 → 00:14.900 = 14900] SILENCE
```

**Budget:**
- If the full log is longer than `budget_chars`, drop all `SAID` lines and add: `Transcript omitted for length: use get_transcript or find_in_transcript.`
- If it is still too long, keep the first lines that fit and add: `Log truncated at <time>: use view_frames and get_transcript for later parts.`

**Pending layers:** if `tl.pending` is non-empty, add one line per asset, e.g. `Still indexing clip.mp4: transcript, captions`. The agent can then tell the user what it couldn't see.

**Empty log:** if no layer of any asset on the timeline is ready, the section reads `No footage index available yet.`

**New prompt `prompts/system_v2.md`.** It is `system_v1.md` plus a `{footage}` section ("Footage log (timeline times)") and these rules:
- Use SAID and SILENCE times for speech edits. They are exact, so cut at the given ms values.
- To act on something visual, find the candidate SHOT in the log, then call `view_frames` on it. Keep narrowing the range until neighbouring frames are at most 500 ms apart before you cut.
- Frames show the source video only, without the project's text overlays.
- After any edit, times in the log are stale. Tool results include the updated project, and perception tools always use the current timeline.

Keep every v1 rule unchanged, including the source/timeline conversion rule and the list of unsupported features. This sprint adds no new edit capabilities.

`loop.system_prompt()` switches to v2 and renders `{footage}` with `format_footage_log(map_to_timeline(doc, indexes))`.

### 4.7 Perception tools: `backend/app/agent/perception.py` (new)

Perception tools are not operations. They are not in `operations/registry.py`, because they do I/O and do not take `(doc, params)` purely.

```python
@dataclass
class PerceptionContext:
    indexes: Mapping[AssetId, FootageIndex]
    frames: FrameSource          # Protocol: async def frame(asset_id, source_ms, width) -> bytes (JPEG)
    view_calls_left: int         # starts at settings.agent_max_view_calls (6)

@dataclass
class PerceptionResult:
    data: dict[str, Any]                         # goes into the tool message as JSON
    images: list[tuple[str, bytes]] = field(default_factory=list)   # (label, jpeg) shown in a follow-up user message

PERCEPTION_TOOLS: dict[str, PerceptionSpec]   # name -> (Pydantic params model, async handler(doc, params, pctx))
```

`tools.tool_definitions()` returns the operation tools plus these, with the same flattened-schema treatment. Every handler computes `map_to_timeline(doc, pctx.indexes)` from the **current working document**, so results are always in current timeline time.

**`get_transcript`**
- Params: `start_ms: Ms`, `end_ms: Ms` (`end > start`, span ≤ 600 000).
- Returns `{"words": [{"start_ms","end_ms","text"}...]}` for words whose midpoint is in range, capped at 2 000 words. When capped, also returns `"truncated_at_ms"`.
- If the transcript is pending for any asset in range, it adds `"pending": [...]`.

**`find_in_transcript`**
- Params: `query: str` (1–200 chars).
- Normalize words and query: lowercase, strip punctuation, split on whitespace. Find every position where the query's word sequence occurs in the timeline word sequence.
- Returns `{"matches": [{"start_ms","end_ms","text"}]}` (first word's start to last word's end), at most 20.

**`view_frames`**
- Params: `start_ms: Ms`, `end_ms: Ms` (`end ≥ start`), `count: int = 6` (1–8).
- Sample times are `count` evenly spaced points including both ends, rounded to ms; with `count == 1`, use `start_ms`. All times must be within `[0, doc.duration_ms]`.
- For each time, find the clip covering it using the timeline geometry already used by operations. Then:
  - **Clip:** call `pctx.frames.frame(asset_id, source_ms, 384)`.
  - **Gap:** emit no image; the label says `gap (black)`.
- Labels: `"Frame at 46500 ms"` / `"Frame at 46500 ms (gap, black)"`.
- Decrements `view_calls_left`. At 0 it returns error rule `view_limit`, with the message "no view_frames calls left in this request; decide from what you have".
- Returns `data={"frames": [{"at_ms", "kind"}], "spacing_ms": int, "note": "images follow in the next message"}`.

**`FrameSource` implementation** lives in `media/frames.py`:
- `ffmpeg -ss <s> -i <original> -frames:v 1 -vf scale=<w>:-2 -q:v 5 -f image2 pipe:1`, with `-ss` before `-i` (fast seek; accurate enough in recent FFmpeg).
- Uses `storage.local_path`.
- An LRU cache holds 256 frames, keyed by (asset_id, source_ms, width), for one agent run.

**Loop changes in `agent/loop.py`**
- `_Session.execute` becomes `async`. Order of checks:
  1. If the name is in `PERCEPTION_TOOLS`, parse the params (invalid becomes `{ok:false,error}` like operations), await the handler, and return `{"ok": True, "data": result.data}` plus the images.
  2. Otherwise, the existing registry path.
- After appending all tool messages for one model turn, if any images were produced, append **one** user message:
  ```python
  {"role": "user", "content": [
      {"type": "text", "text": "Frames requested by view_frames (call <id>):"},
      {"type": "text", "text": "Frame at 46500 ms"}, {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,..."}},
      ...]}
  ```
- **Image retention:** before each `llm.complete`, any image-bearing user message older than the 2 most recent ones is replaced by `{"role":"user","content":"[frames from an earlier view_frames call omitted]"}`.
- `run_agent` gains a `perception: PerceptionContext` parameter. `run_agent_job` builds it with `load_indexes` (same short session as the document load) and a `FfmpegFrameSource`.
- Defaults change: `agent_max_llm_calls` 10 → 16, `agent_timeout_s` 180 → 300.
- `AgentResult`/job details gain `"looked_at": [{"tool","args"}]` for perception calls. Nothing renders it yet; it is useful for evals and debugging.

### 4.8 Configuration (`config.py`, `.env.example`, `docker-compose.yml`, `Dockerfile`)

| Setting | Default | Notes |
|---|---|---|
| `LLM_VISION_MODEL` | `gemma4-12b` | captions |
| `WHISPER_MODEL` | `small` | |
| `WHISPER_COMPUTE_TYPE` | `int8` | |
| `WHISPER_CPU_THREADS` | `4` | |
| `WHISPER_MODEL_DIR` | `/models/whisper` | Docker volume `whisper-models:/models`. The first transcription downloads the model (~460 MB); later ones reuse it. |
| `ANALYZE_CONCURRENCY` | `1` | |
| `CAPTION_CONCURRENCY` | `4` | |
| `CAPTION_MAX_SHOTS` | `200` | |
| `AGENT_MAX_VIEW_CALLS` | `6` | |
| `AGENT_MAX_LLM_CALLS` / `AGENT_TIMEOUT_S` | `16` / `300` | changed defaults |
| `LLM_AGENT_MODEL` | stays `qwen3-small` until §4.9 passes, then `gemma4-12b` | |

Dependencies:
- Add `faster-whisper` to `pyproject.toml` and lock it. Wheels exist for linux x86_64 and aarch64; check with `docker compose build backend`.
- No new system packages: `scdet` and `silencedetect` ship with Debian's FFmpeg. Confirm with `ffmpeg -filters | grep -E "scdet|silencedetect"` in the image and record the result in `media/AGENTS.md`.

CI: the media and unit tests use fakes for Whisper and the LLM. No test downloads a model.

### 4.9 Model switch and evaluation

**1. Text regression.** Run `scripts/eval_agent.py --model gemma4-12b --runs 5`, with no footage indexes (empty `PerceptionContext`). Pass bar as before: every case 4/5 or better.

**2. New footage eval** `scripts/eval_footage.py` (manual, never in CI). It runs the real analyzers and the real agent on fixture files under `data/eval/`, which are git-ignored and recorded by the team, described in `scripts/AGENTS.md`:

| Fixture | Content |
|---|---|
| `talk.mp4` | About 60 s talking to the camera, with at least 4 pauses of 1 s or more, at least 3 "um"/"uh" fillers, and the phrase "okay so" said once near the middle |
| `event.mp4` | About 30 s, 3–4 visually distinct shots, one with a clear single event (an object dropped) |

The ground truth (pause ranges, filler times, phrase time, event start/end) is written by hand into `scripts/eval_footage_truth.json` by whoever records the fixtures.

| Case | Request | Check on the resulting document |
|---|---|---|
| F1 | "Cut all the silences" | Every true pause of 1 s or more is gone (the remaining timeline has no 1 s+ span mapped to a pause); total duration shrinks by ≥ 80 % of their sum |
| F2 | "Remove the ums and uhs" | Each filler's source range is no longer on the timeline (±100 ms) |
| F3 | "Cut everything before I say 'okay so'" | The first clip starts within ±150 ms of the phrase start (source time) |
| F4 | "Delete the shot where <event description>" | The event shot's source range is gone (±300 ms); other shots are intact |
| F5 | "Split the clip right when the <object> starts falling" | A cut exists within ±300 ms of the event start |
| F6 | "Add a title 'Intro' over the first shot" | A text item exists covering the first shot (±300 ms) |

- **Pass bar:** each case 4/5. Report in `plans/results/footage-eval-<date>-<model>.md` with median latency and the `looked_at` counts.
- **If `gemma4-12b` fails either eval:** try `gemma-vl` (Gemma 4 31B). If that also fails, stop and write `plans/04-...` for the two-model fallback (§3). Do not switch `LLM_AGENT_MODEL`.
- **On success:** set the default, and update `backend/AGENTS.md` "Model" and the open-decisions "Decided" table.

### 4.10 Frontend: index status badges (step 6)

- Run `npm run gen:api` after the backend changes; `Asset.analysis` becomes typed.
- `features/library/` gets a pure helper `indexState(analysis) -> "indexing" | "indexed" | "failed"`:
  - `failed` if any layer is `failed`;
  - otherwise `indexing` if any layer is `pending` or `running`;
  - otherwise `indexed` (`ready` and `skipped` both count as done).

  Table-driven unit test.
- `LibraryPanel` asset row shows a small shadcn `Badge`:
  - "Indexing…" with a spinner;
  - "Indexed" (muted);
  - "Index failed" (destructive) plus a Retry icon button (`aria-label="Retry indexing <filename>"`) that calls `POST /assets/{id}/analyze` and invalidates the assets query.

  Tooltip on the badge: per-layer statuses ("Transcript: ready · Captions: indexing").
- Polling: the assets query uses `refetchInterval: (q) => q.state.data?.some(a => indexState(a.analysis) === "indexing") ? 2000 : false`.
- MSW fake backend: assets get `analysis` (default all `ready`), plus a handler for `POST /assets/:id/analyze`.
- Component test: the three states render, Retry posts and refetches.
- The agent panel needs no change. While indexing, the agent says what it couldn't see (§4.6).

### 4.11 Tests (backend)

Testing philosophy from `backend/AGENTS.md`: local scenario data, table-driven, domain assertions, DSL.

| Area | Tests |
|---|---|
| `domain/footage.map_to_timeline` | Table-driven: one clip trimmed in the middle; two clips of the same asset reordered; a gap; a word straddling a cut (midpoint rule); touching silences merge; a pending layer is recorded. Extend the test DSL with an index builder, e.g. `index("a1").said(s(1), s(2), "hello there").silence(s(2), s(3)).shot(0, s(5), "desk")`. |
| `media/analysis/*` parsers | Table-driven over captured FFmpeg stderr snippets (kept inline in the test): `parse_silences`, `parse_cuts`, `build_shots` (merge short, split long, contiguity), `to_transcript`. |
| Media tests (`@pytest.mark.media`) | Real FFmpeg on lavfi input. A sine with two 1 s silent gaps (`aevalsrc` with `between()`) checks silences ±50 ms. Three solid colours concatenated check cuts ±1 frame. A real frame grab returns a JPEG. |
| `agent/footage_log` | Formatting, tie order, budget fallbacks (transcript dropped, then truncated), pending lines. |
| `agent/perception` | `get_transcript`/`find_in_transcript` on DSL indexes. `view_frames` with a fake `FrameSource` records the requested (asset, source_ms) pairs; gap frames; `view_limit`. |
| `agent/loop` | With `FakeLLMClient`: `view_frames` produces a tool message plus exactly one image user message; image retention after 3 view calls; perception errors go back to the model; the saved group contains only operations. |
| Jobs and API (integration) | Upload creates 4 `pending` rows and an analyze job. With a fake transcriber and fake LLM: all layers `ready`; a transcriber exception gives that layer `failed` and the job `failed` with details; captions `skipped` when shots fail; `/analyze` re-runs only failed layers; `409` while running; restart recovery sets `running` to `failed`. |

### 4.12 Implementation steps

Each step is one goldfish session, ends with `make lint typecheck test` green, and updates the AGENTS.md of every directory it touches.

1. **Index infrastructure and silences.** §4.1 models (not the mapping yet), §4.2 migration and models, §4.3 `silences.py`, §4.4 job, start on upload, re-analyze endpoint and recovery, §4.5 `AssetOut.analysis` and `/index`. The other three layers run as stubs that set `skipped` "not implemented yet"; step 2 and 4 replace them.
2. **Transcript.** `transcript.py`, the faster-whisper dependency, the Docker volume and the settings.
3. **Agent sees the log.** `map_to_timeline`, `footage_log.py`, `system_v2.md`, `get_transcript`, `find_in_transcript`, the perception plumbing in the loop (no images yet), `load_indexes`.
4. **Shots and captions.** `shots.py`, `captions.py`, the optional `tools` in `LLMClient`.
5. **Look tools and model switch.** `view_frames`, `FrameSource`, image messages and retention, the new defaults, the evals (§4.9), the results files, and the model decision.
6. **Frontend badges.** §4.10.

### 4.13 Acceptance criteria

- **A1.** Uploading an asset creates its analysis rows and job. Within about 1× its duration plus a minute, all layers are `ready` (or `skipped` for no audio) for a 1-minute 1080p file on the dev machine.
- **A2.** `GET /assets/{id}/index` returns silences, a word-timed transcript, contiguous shots, and captions.
- **A3.** The agent's system prompt contains the footage log in timeline times; editing the timeline changes the times on the next request.
- **A4.** `view_frames` returns labeled frames for clip times and labels gaps. The model receives the images. Older image batches are dropped after two.
- **A5.** Both evals pass with the chosen model; reports are in `plans/results/`.
- **A6.** The library shows Indexing / Indexed / Index failed + Retry; Retry re-runs only the failed layers.
- **A7.** No test needs the network, an LLM, or a Whisper model download. `npm run check`, `make lint typecheck test` and CI stay green.

### 4.14 `remove_ranges` (added during implementation)

A 60 s talking-head video has 20-40 pauses and fillers. Two splits and a delete per range would mean 60-120 tool calls (the limit is 16), and small models make mistakes over long tool chains. So range removal is one operation (`operations/remove_ranges.py`):
- Params: `ranges: [{start_ms, end_ms}]` (1-500, timeline ms of the document *before* the call), `ripple: bool = true`.
- Ranges are merged when they overlap, touch, or are less than one frame apart (the last since DECISIONS 065). A range edge less than one frame inside a clip snaps to that clip's edge, so no piece shorter than a frame is ever left.
- Cuts run left to right. With ripple, each range shifts everything that starts at or after its end left by its length (the simple sync-lock rule; text starting inside a range stays). Without ripple, gaps stay.
- Only a clip split in two gets a new id (its right piece), so new ids follow timeline order.
- Error `nothing_to_remove` when every range starts at or after the end of the project.
- The v2 prompt tells the agent to use it for silences, fillers, and sections.

## 5. Risks and open points

| Risk | Mitigation |
|---|---|
| Whisper competes for CPU with exports on the same machine | `analyze_concurrency=1`, `whisper_cpu_threads=4` of 6. Move analysis to a worker later (the same job interface). |
| First transcription is slow (model download) | The volume persists it. Document it in `backend/AGENTS.md`. |
| `gemma4-12b` is weaker at multi-step editing than `qwen3-small` | The text regression eval gates the switch; fallback order in §4.9. |
| NRP vision latency (measured 40–260 s per video-sized request) | The agent sends small frame batches (≤ 8 × 384 px), not videos. The timeout rises to 300 s. |
| Long videos (1 h+): many shots and a huge transcript | `caption_max_shots`, prompt budget, transcript tools. Revisit when real long footage shows up. |
| Captions are only as good as 4 frames per shot | `view_frames` exists for verification. The prompt says to verify before visual cuts. |
| Non-English speech | Whisper auto-detects; `find_in_transcript` normalizes simply (lowercase, strip punctuation). Accented letters are kept. |

New open decisions to add to [open-decisions.md](../open-decisions.md):
- **B7.** Index retention and re-analysis when an analyzer `VERSION` changes. For now: manual `force` re-analysis only.
- **D7.** A transcript panel / transcript-based editing UI. For now: none.


## 6. Implementation notes (2026-11-12)

Where the code differs from the design above, and why.

| # | Change | Reason |
|---|---|---|
| I1 | Added `remove_ranges` (§4.14) | Without it, "cut the silences" needs far more tool calls than the 16-call limit allows. |
| I2 | Captions send **4 separate images** in one message instead of a tiled 2×2 JPEG | Reuses `grab_frame`, with no `xstack` filter graph to maintain. Models handle multiple images well. |
| I3 | `POST /assets/{id}/analyze` returns `202 {job_id}` (`JobAccepted`), not the full `JobOut` | Consistent with `/agent` and `/exports`. With no options it re-runs failed **and** never-analyzed layers (assets uploaded before this sprint), and returns `422 nothing_to_analyze` when there are none. |
| I4 | Whisper receives float samples read from the WAV (`read_wav`), not a file path | faster-whisper 1.2.1 decodes paths with PyAV and passes `metadata_errors`, which PyAV 19 removed. The first real transcription failed with a `TypeError`. |
| I5 | Startup recovery fails analysis rows that are `pending` **or** `running` | Jobs left `queued` are failed by `fail_interrupted_jobs`, so their `pending` rows would otherwise show "Indexing…" forever. |
| I6 | `FakeLLMClient(script, fallback=...)` | The test harness's vision model answers any number of caption calls. |
| I7 | `run_agent` defaults are now 16 calls / 300 s, matching the settings | The eval and tests call it directly. |
| I8 | Footage-eval fixtures are **synthetic** (`scripts/make_eval_fixtures.py`) | Exact ground truth, reproducible with no recording needed. Speech comes from macOS `say` (with exact pauses and fillers). The event clip is generated shots in which a white square falls at 12.0 s. Real recorded footage should replace them (scripts/AGENTS.md). |
| I9 | `frontend/.prettierignore` skips `**/*.md` | Prettier rejected the AGENTS.md house style (no blank line after headings), which would have failed CI. This predates the sprint. |
| I10 | The polling check for "any asset indexing" is duplicated in `editor/model/assets.ts` and `library/indexState.ts` | `editor/model` must not import a feature (lint-enforced boundary). The logic is two lines. |

Measured on the dev machine (Docker on Apple silicon, 6 CPUs):
- Indexing a 29 s talk took about 30 s for the whole job, including the first Whisper model load. Re-transcribing alone took 13 s.
- Silences matched the true pauses to within about 50 ms. Shots on the generated clip matched exactly.
- Captions were sensible. One missed the motion inside its shot, which `view_frames` is there to catch.

Evaluation results: see §7.

## 7. Evaluation results (2026-11-12): model switch not made

| Eval | Model | Result | Report |
|---|---|---|---|
| Text regression (10 cases) | `gemma4-12b` | **PASS** 49/50, but slow: case 9 median 129 s, one timeout | [agent-eval-2026-11-12-gemma4-12b.md](../results/agent-eval-2026-11-12-gemma4-12b.md) |
| Text regression (10 cases) | `qwen3-small` | **PASS** 50/50 | [agent-eval-2026-11-12-qwen3-small-sprint3.md](../results/agent-eval-2026-11-12-qwen3-small-sprint3.md) |
| Footage (F1-F6) | `gemma4-12b` | **FAIL**: F3, F4, F6 pass; F1, F2, F5 fail | [footage-eval-2026-11-12-gemma4-12b.md](../results/footage-eval-2026-11-12-gemma4-12b.md) |

Per §4.9, `LLM_AGENT_MODEL` stays `qwen3-small`.

**Follow-up (2026-12-01):** fixed by [plan 06](06-agent-footage-fixes.md): `view_frames` is offered only with `LLM_AGENT_VISION=true`; F1 and F2 now pass 5/5 with and without vision ([results](06-agent-footage-fixes.md#7-results-2026-12-01)). F5 remains a gap.

**Open problem (historical):** `qwen3-small` is text-only, but `view_frames` is offered to it. If it calls `view_frames`, the image message makes the request fail. This must be fixed before relying on the agent with indexed footage: either offer `view_frames` only to a vision-capable model, or switch models after the failures below are fixed.

First reading of the failures (not yet investigated):
- **F1 "cut all the silences":** the agent cut from SAID boundaries, not the SILENCE ranges. Whisper's first filler word starts early, absorbing about 400 ms of the pause, so the remainder is left behind.
- **F2 "remove the ums and uhs":** Whisper transcribed "Uh" as "Ah", so the filler was never found.
- **F5 "split when the square starts falling":** it timed out or split at a shot cut after 3-5 `view_frames` calls, and the shot's caption said the square was "stationary".
