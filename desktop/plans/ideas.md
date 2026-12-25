# Idea inbox

A place to capture rough ideas before designing a feature. Entries are proposals, not implementation instructions or approved decisions. Add new entries with a stable ID, date, the desired outcome and open questions. When an idea becomes a spec, keep the entry and link the spec.

## I-001: Let the editing agent investigate footage through a vision specialist

**Captured:** 2026-12-22  
**State:** captured; not designed or goldfish-tested  
**Related:** [plan 14: agent perception](completed/14-agent-perception.md)

### User idea

Let the editing/text agent and vision agent discuss footage over more turns. The editing agent should be able to ask follow-up questions, obtain more visual information and request transcript passages from specific times, rather than relying only on initial shot captions.

### Desired behavior

The editing agent can investigate until it has enough evidence for an edit. For example: “Find where the speaker picks up the camera,” followed by “Look more closely between 12 and 15 seconds,” and “Give me the transcript around that moment.” Answers should identify the asset and exact time ranges, with uncertainty stated.

### Initial engineering assessment — proposal, not a decision

- An on-demand vision-question tool is a promising way to let the editing agent ask focused follow-ups. Keep the editing agent responsible for the plan; the vision specialist returns observations and never edits the document.
- Transcript retrieval should read the stored Whisper transcript directly. Existing `get_transcript` already accepts a timeline interval; raw source-asset retrieval and re-transcribing uncertain intervals are separate capabilities to design.
- Longer exchanges need explicit call, time and context budgets, plus a stopping rule. More conversation alone does not establish accuracy.
- Frame samples can miss motion or a brief event. Evaluate whether follow-ups need denser sampling or actual video input, rather than assuming a few images are sufficient.
- Plan 14 explicitly defers a second-model `ask_about_frames` tool. This idea is a candidate follow-up; it does not silently expand that plan’s agreed scope.

### Questions before writing a spec

1. Which concrete editing requests fail with the current captions, frame tools and transcript retrieval?
2. Should the vision specialist retain conversation state, or receive a self-contained question plus selected evidence each time?
3. How should asset/source times and edited timeline times be identified and converted?
4. What evidence should trigger another question, a larger budget or a request for user clarification?
5. What improvement in successful edits justifies the extra latency and model cost?

**Next action:** collect three representative requests that need visual follow-up, with expected answers and time ranges.


### I-2

Make the CLI an actual CLI app, while still being able to edit the video

### I-3 Add Github Actions CI

Done in [plan 17](completed/17-github-actions.md).

