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

### I-3

Agent shouldnt mention anything that reveals implementation details of app

### I-4: Find when something is visible

**Captured:** 2026-12-26. From [plan 15](15-long-videos.md), case G4: "Delete the part where a white square falls", 0 of 5 runs.

**Why it fails:** The agent only knows what a shot shows, not when in the shot it happens. Shots are up to 10 s long, and the square falls for 5 s across the border between two of them. The agent finds the right place by the descriptions, then cuts one or both shots whole: either part of the square stays, or 15 s too much is gone. It could look closer with `view_frames`, and the prompt tells it to, but it never did in these runs.

**Idea:** a tool that takes a description and a time range, looks at the frames itself and returns the start and end. Related to I-001.

### I-5: Topics of a long video

**Captured:** 2026-12-26. From [plan 15](15-long-videos.md), case G5: "Keep only the part about cutting an interview", 2 of 5 runs.

**Why it fails:** Nothing the agent sees says where a topic begins and ends. The outline shows only the first words of every 2 minutes, and a search finds the sentence that names the topic, not the minutes that follow. In the failed runs the agent took what it found for the whole part and kept 1 to 5 seconds of 10 minutes. To get it right, it has to search for where the next topic begins, which takes several steps, and it often skips them.

**Idea:** a language model divides the transcript into topics once, while indexing, each with a title and its start and end. The agent then reads the range instead of guessing it (plan 15 §4.10).

### I-6: Show how many tokens the agent uses

**Spec:** [plan 30](30-agent-progress.md).

**Captured:** 2026-12-29. User idea.

**Idea:** while the agent is thinking, the panel shows "Used 12,345 tokens", and the number goes up as it works. That is the whole first version.

**Where it goes:** next to "Agent is working… 12 s" and "Drafting a proposal… 12 s" in `src/app/qml/conversation/AgentTurn.qml`.

**What is missing:** `src/model/chat_client.cpp` ignores the `usage` that OpenAI-compatible servers send with each answer. `LlmResponse` has to carry it, `run_agent` has to add it up and report it after each model call, and `AgentController` has to pass it to the window, as it does with `elapsedSeconds`.

**Open questions:**

1. The exact count only comes when a model call ends, so the number jumps about 3 times per request (the median). Is that dynamic enough, or should it count up smoothly to each new value? Counting during a call needs streamed answers, which the client doesn't have.
2. Does it count everything sent and received, or show cached tokens apart? Each call sends the conversation again, so the sum is much higher than the text the user sees: about 50,000 for a small edit.
3. What does it show if the server sends no `usage`: nothing, or an estimate marked as one?

**Later:** the total stays visible when the agent is done, totals per project, tokens per successful edit in the evaluations, a limit.

### I-7: Show what the agent is doing

**Spec:** [plan 30](30-agent-progress.md) covers the current step only. The list of steps, failed requests, error texts and Markdown are still ideas.

**Captured:** 2026-12-29. User idea: "right now we don't really know what's going on".

**What is wrong today:** while the agent works, the panel shows a spinner and the seconds, nothing else. A montage request ran for minutes and then timed out; until then it looked the same as one that was going well. The specific gaps:

- Nobody can tell a slow model from a stuck one, or which step the agent is on.
- A failed request leaves no trace: the steps it did finish are dropped and the request isn't saved.
- Errors show the server's raw JSON, for example for a wrong key (HTTP 401).
- The panel doesn't say which model and server answered. The user thought it was Claude while it was still NRP.
- Answers show Markdown as raw text (`**bold**`).

**Idea:** a live list of steps in plain words, such as "Looked for highlights in minecraft.mp4", "Read the beats of the song", "Placed 12 clips", and "Waiting for the model… 14 s" for the current one. In order of use for the effort:

1. The live steps, with the time each took. They stay, folded, under the finished answer.
2. Failed and stopped requests stay in the conversation, with the steps they got through and where they ended.
3. Errors in plain words, with what to do ("The key was refused. Check it in Settings"). The raw text is behind "Details".
4. The model's name on each answer, and Markdown drawn as formatting.

**Where it goes:** the steps in `src/app/qml/conversation/AgentTurn.qml`; the messages in `explain()` in `src/app/conversation/agent_controller.cpp`.

**What is missing:** `run_agent` (`src/agent/agent_loop.cpp`) says nothing until it ends. It needs a callback before and after each model call and each tool call, passed to the window's thread by `AgentController`. `src/operations/describe.*` already puts edits into plain words; the read-only tools need the same. `AgentFailed` already carries what was done in `so_far`, but the controller drops it.

**Open questions:**

1. Should the timeline show the edits as they happen, or only when the agent is done? Showing them live must keep the single undo step, and a failed request must leave the project as it was.
2. After a failure, can the user keep the finished steps, or continue from them?
3. Is the agent's own text between steps shown, or only the steps?
4. Are the steps saved in the project file, or only kept while the app is open?

**Related:** I-6 (tokens) needs the same callback, so build them together. [Plan 20](20-faster-montages.md) makes the waiting shorter; this makes it understandable.
