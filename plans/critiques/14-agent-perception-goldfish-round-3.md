# Goldfish review of plan 14, round 3

| Field | Value |
|---|---|
| Plan | [14-agent-perception](../completed/14-agent-perception.md) |
| Date | 2026-12-22 |
| Reviewed revision | uncommitted; SHA-1 of the file `dc1a8ab4bdff3960232a6868f0327d9d7fd8d029` |
| Scope | what changed after [round 2](14-agent-perception-goldfish-round-2.md): §2.2, §4.2a, §4.3, §4.5, §4.6, §4.8, §5 |
| Reviewer | a new subagent without the design discussion |
| Verdict | **passed**: nothing blocking, 1 should fix, 3 nits |
| Resolution | all 4 findings worked into the spec afterwards. Finding 1 uses the replacement rule that the reviewer had replayed; it was replayed once more on both indexes of `talk.mp4` (4 lost words before, 0 after) |

The report follows as the reviewer wrote it.

**Reviewed file:** `/Users/markseeliger/Desktop/Coding/video-editing/desktop/desktop/plans/14-agent-perception.md`, SHA-1 `dc1a8ab4bdff3960232a6868f0327d9d7fd8d029`. It was unchanged when I finished.

**Method:**
- Read-only in the repository, nothing built, no language or vision model called.
- I replayed `correct_word_starts`, `map_to_timeline` and all of §4.6 in a scratch script, on uncut material and after cutting every silence.
- Inputs were `data/eval/talk.index.json`, the leftover C++ index of `talk.mp4`, and hand-made transcripts for the retake examples in §4.8.
- I also spoke the `retakes.mp4` script and a second script with `say`, made quieter copies of `talk.mp4`, and ran the existing `desktop/build/app/editor-cli analyze` on all of them. Those transcripts are real Whisper output, not imitations.

**Not checked:** L1's captions (the C++ index has fake ones), and how the agent model behaves in any case.

## Findings

### Blocking

None.

### Should fix

**1. §4.2a, steps 1 and 2: quiet speech is moved seconds away from where it was said.** *(replayed on real C++ transcripts)*

"Silence" means below −35 dB, so quiet speech can lie inside one. Whisper still transcribes it with good times. The rule takes a silence if its *middle* falls in the word's span, and never checks that the silence *ends* near the word. The word then jumps to the end of the silence, and step 3 pushes the following words along behind it.

| Input | Result with the spec's rule |
|---|---|
| `talk.mp4` with 8.5–13.7 s lowered by 34 dB, as if spoken away from the microphone | Stored silence is 7320–15004. "it makes every video feel faster." moves from 11540–13440 to 15004–15364, at 60 ms per word. The loud "Okay," after it is pushed to 15364, 360 ms late |
| Whole file 34 dB quieter | One silence, 0–28834. 38 words from "okay so" on are placed after the end of the file, so `map_to_timeline` drops them even on uncut material |
| Whole file 32 dB quieter | 29 words start more than 100 ms after their own real end |
| Hand-made: "tricks." ends late, at 7960, with silence 7320–8569 | "tricks." moves across the whole pause to 8569 |

**Failing scenario:** someone speaks a sentence quietly. `find_in_transcript`, `get_transcript` and `cut_in_word`, which use correct times today, then point at the wrong place. Cutting "okay so" clips its first 360 ms.

**Why this isn't blocking:** the rule is unambiguous and right for recordings at normal level. "Cut the silences" already removes such quiet speech today. It is close to the line, though, because step A would make existing tools worse on these files.

**Suggested fix:** replace steps 1 and 2 with: "Take the silences that **end** after the end of the word before and at most 100 ms after the end of this word. If there are any and the last one ends after the word's start, the word starts where it ends." Step 3 stays.

I replayed this version:
- It gives identical results on the C++ index of `talk`, on `retakes`, on the second script, and on `talk` at −24 and −28 dB. No words are lost there after silence cuts.
- No word is moved past its own end in any of the quiet files.
- "Okay," gets 15004 in the first example, and "tricks." stays where it is.

Add a unit test with several words inside one long silence. The planned test "a silence that ends after the word" should then expect no change if the silence ends more than 100 ms after it.

### Nits

**2. §4.8, `desktop_agent.py`: what is saved for a failed run isn't fully covered.** *(source)*
- "Every run's request, document, reply and issues are saved", but a failed run raises `AgentFailed`. Its `details` hold only `operations` and `looked_at`.
- **Scenario:** a run ends with `step_limit`, and its file has no document or issues, although `editor-cli` returned both.
- **Fix:** say that `AgentFailed.details` also gets `document` and `issues`.

**3. §4.8: F7 has two agent runs but one file name.** *(source)*
- `run_once` calls the agent twice for F7, and the name is `<case>-<run>.json`.
- **Scenario:** the revision overwrites the proposal, or only one of them is counted in the issues per rule.
- **Fix:** "F7 saves both, as `F7-<run>.json` and `F7r-<run>.json`", or a list in one file.

**4. §4.6, step 3: a short first part of a take stays behind, and "Limits" doesn't mention it.** *(replayed)*
- **Scenario:** "the best camera [pause] is always the one you have." is followed by the full line without a pause. Only the second part is matched, because "the best camera" has 3 tokens. Cutting that range leaves "the best camera" before the good take.
- The text does say that shorter parts stay separate, so an implementer has no question.
- **Fix:** add to **Limits**: "a short part before a pause may stay, and is found as a false start when the tool runs again".

### What holds up

- **§4.2a on normal recordings:** the claim is true. In both `talk` indexes 4 words are lost after silence cuts without the correction, and 0 with it. For `retakes` it is 5 and 0, for the second script 8 and 0.
- **§4.6 on the real `retakes` transcript:**
  - All three pairs are found, uncut and after silence cuts, with no wrong pair.
  - If the first take of each pair is cut, at most 5 ms of it is left uncut, and 0 ms after silence cuts. No other line loses anything.
- **§4.6 on the second script:** the false start without punctuation and three takes with an "um" are found in both states. The two lines that aren't retakes are not paired. Whisper left out a repeated sentence there, which is the risk the recording test is meant to measure.
- **§4.8's hand-made examples:** all give the intended result. "The best camera is free" is now well defined, with a stretch of 5.
- **Overlapping cut ranges** can occur when a take begins with "um". `remove_ranges` merges them.
- **§4.5:** the upgrade fits `ProjectFile::open`. `copy_to` copies the whole database, so the brief and the format number come along.
- **§4.3:** `so_far` exists as described. I found no undefined case in matching new issues or in the review round.
- **§2.2 and §5:** both agree with the detailed sections.

## Round 2 findings

| # | Status | Note |
|---|---|---|
| 1 | resolved | Words, pairs and ranges are right after silence cuts. The fix introduced finding 1 above, for quiet speech |
| 2 | resolved | Shortest stretch, then earliest, gives one defined result |
| 3 | resolved | `eval_agent.py` and the demo chain are covered, with file names. Small leftovers: findings 2 and 3 |
| 4 | resolved | The caption model is a prerequisite of step B, and L1 stops if the caption lacks "square" |
| 5 | resolved | `ALTER TABLE` and the new number in one transaction, with a test |
| 6 | resolved | The range ends at the next phrase's first word that isn't a filler |
| 7 | resolved | "23 to 33 ms" |
| 8 | resolved | `issues` is also filled in `so_far` |
| 9 | resolved | The scripts write reports, a person sums up, and run folders carry the start time |
| 10 | resolved | Asset ids are written in full |

## Readiness

| Step | Ready | Open questions |
|---|---|---|
| A | **Yes** | None. Change the rule in §4.2a (finding 1) first, because every tool reads its result |
| B | **Yes**, once A is done and a working `LLM_VISION_MODEL` is set | None that stop the work. Findings 2 and 3 are choices the implementer can make |
| C | **Yes**, after B and plan 13 stage 7 | None |
| D | **Yes**, after C | None |
| E | **Yes**, after C and a passed recording test | None |

## Verdict: passed

There is no blocking finding, and all 10 findings of round 2 are resolved. Finding 1 should go into the spec before step A starts. It replaces two sentences and one test expectation, and I have replayed the replacement.
