# 09: Agent plan mode (review before apply)

Status: **draft for design discussion** (2026-12-04). Not goldfish-tested. Every row in §6 is a recommendation the user has not confirmed. Research behind it: §3. Revisits open decision **B5** ("Agent beyond the POC: stateless, all-or-nothing, apply immediately").

Read first: root [AGENTS.md](../AGENTS.md); [backend/AGENTS.md](../backend/AGENTS.md) (Agent, Agentic editing); `backend/app/agent/AGENTS.md`, `app/jobs/AGENTS.md`, `app/services/AGENTS.md`, `app/api/AGENTS.md`; [frontend/AGENTS.md](../frontend/AGENTS.md); `frontend/src/features/{agent,preview,timeline,history}/AGENTS.md`, `features/editor/AGENTS.md`; [open-decisions.md](open-decisions.md) B5, D3.

## 1. Problem

Today every agent request is **applied immediately**: the agent job runs, then saves its edits as one undo group (`jobs/handlers.run_agent_job` → `services/edits.apply_group`). The user sees what happened only after it happened, and rejects it with undo.

That is fine for small, unambiguous requests ("split at 0:12"). It is a poor fit for large or interpretive ones:

- "Cut all the silences" or "remove the ums" can make dozens of cuts. The user wants to see and hear the result before committing to it, and today the only way to inspect it is to apply it, scrub, and undo.
- Interpretive requests ("tighten the intro", "delete the shot where the square falls") depend on assumptions the agent states only after acting. A wrong assumption costs an apply/undo round trip, and an undo after further manual edits is impossible without losing them.
- The agent and the user cannot work at the same time: a user edit during the run makes the save fail (`version_conflict`), and all agent work is lost (D3).
- There is no way to say "almost; but keep the pause after the joke" and get a revised result.

**Goal:** a mode where the agent **proposes** an edit, the user **reviews** it (reads the plan, sees the changes on the timeline, plays them in the preview), and then **applies**, **revises**, or **discards** it. What is applied must be exactly what was reviewed.

## 2. Technical plan

**Approach: dry-run proposals (preview, then apply).** The agent loop does not change: it already applies every tool call to an **in-memory copy** of the document and returns the operations it applied plus the resulting document (`AgentResult.applied`, `.document`). Plan mode simply **does not save** at the end. The job stores the proposal; a separate request applies it later through the same `apply_group` path, replaying the same ids, so the saved document equals the reviewed one.

1. **Mode on the request.** `POST /projects/{id}/agent` gains `mode: "apply" | "propose"` (default `"apply"`, today's behavior). In the UI the modes are called **Normal** (`apply`) and **Plan** (`propose`); the user switches with **Shift+Tab**, as in Claude Code (§2.1).
2. **Propose = run without saving.** In `"propose"` mode the job finishes with `result.proposal = {base_version, operations, document_after, created_ids}` and `result.version = base_version`. No history row is written. The project is untouched.
3. **Plan text.** In propose mode the system prompt adds a rule: begin the reply with a short numbered plan ("1. Cut 14 silences (total 23.4 s) …"), then the assumptions. The reply is shown above the changes.
4. **Review in the editor.** The agent panel shows the plan, a readable list of the proposed operations, and three actions: **Apply**, **Revise**, **Discard**. While a proposal is open:
   - the **timeline** shows the proposed document (`document_after`) as a ghost layer over the current one, marking removed ranges and changed or new items;
   - the **preview** can switch between "Current" and "Proposed": the playback engine already takes the document as a parameter (`usePlaybackEngine(doc, …)`), and preview is composed client-side from proxies, so the proposal plays without saving or rendering anything.
5. **Apply.** `POST /jobs/{job_id}/apply` → `apply_group(..., base_version=proposal.base_version, actor="agent", agent_job_id=job_id)` with the proposal's operations and replayed ids. One undo group, exactly as today. The job result records `applied_version`. A second apply is rejected (`proposal_already_applied`).
6. **Stale proposals.** If the project changed since `base_version`, apply answers **409 `version_conflict`** and nothing is saved, as for any edit. The panel marks the proposal **Out of date** and offers **Re-run** (same prompt, new base). Proposals are never rebased automatically: the agent's times refer to the old document.
7. **Revise.** "Revise" sends a follow-up prompt as a new propose-mode job on the **current** document, with the previous request, plan, and operations summarized in the prompt ("Previous proposal: … The user's feedback: keep the pause after the joke."). The agent stays stateless (no stored conversation), so B5 changes only by this one structured follow-up.
8. **Discard.** Client-side only: the proposal is closed and nothing is written. Unapplied proposals live as long as their job row.

### 2.1 Switching modes: Shift+Tab

The user switches between **Normal** and **Plan** with **Shift+Tab**, the same key Claude Code uses to cycle its modes.

- **Where it works:** only while the agent request box (`aria-label="Agent request"` in `AgentPanel.tsx`) has focus, handled in its existing `onKeyDown` next to ⌘/Ctrl+Enter: `event.key === 'Tab' && event.shiftKey` (no other modifier) → `event.preventDefault()` and switch to the next mode. It is **not** a global hotkey (`shared/hooks/useHotkeys.ts` is not used for it): in a browser, Shift+Tab is the standard key for moving focus backward, and taking it over everywhere would break keyboard navigation in the timeline, inspector and dialogs.
- **Cycle order:** Normal → Plan → Normal. Written as a cycle over an ordered list of modes, so a later mode slots in without changing the key.
- **Always visible and clickable:** a mode indicator sits in the hint row under the request box, where "⌘ Enter to send" is today: a small segmented control **Normal | Plan** (shadcn `ToggleGroup`, single selection) followed by the hint "<Kbd>⇧</Kbd><Kbd>Tab</Kbd> to switch". Mouse users click it; keyboard users can also reach it with Tab.
- **Feedback:** switching updates the control and announces "Plan mode: changes are proposed for review" / "Normal mode: changes are applied right away" in a polite `aria-live` region. In Plan mode the request box shows a distinct accent border and the submit button reads **Propose** instead of **Send**.
- **Persistence:** the chosen mode is kept in `localStorage` (key `agentMode`) and restored on load; default Normal (P9-b). The mode is read when a request is **sent**; switching while a request runs does not affect it.
- **Shortcuts dialog:** `features/editor/ShortcutsDialog.tsx` lists "Shift+Tab: switch agent mode (Normal / Plan), in the agent request box".
- **Accessibility:** this is not a keyboard trap (WCAG 2.1.2): Tab still moves focus forward out of the box, and the segmented control offers the same switch without the shortcut. Backward focus from the request box is lost only while that box has focus; Tab to the control, or click elsewhere, restores normal navigation.

### What "plan mode" means here (and what it does not)

In coding agents (Claude Code, Cursor) plan mode is **read-only research followed by a written plan**, and a second phase executes it. Here, the agent's "edits" are already side-effect free until saved, so the useful equivalent is to let the agent **really perform** the edit on a copy and show the result. The written plan is still produced (item 3), but the user approves the **result**, not a promise of one.

## 3. Alternatives

Research summary (2026-12-04). Coding agents: Claude Code and Cursor both offer a plan mode where the agent researches without editing, produces an editable plan, and executes after approval ([Cursor docs](https://cursor.com/docs/agent/plan-mode), [Cursor blog](https://cursor.com/blog/plan-mode), [Armin Ronacher, "What is plan mode?"](https://lucumr.pocoo.org/2025/12/17/what-is-plan-mode/), [DataCamp tutorial](https://www.datacamp.com/tutorial/claude-code-plan-mode)). Agent architectures: plan-and-execute writes the step list first and replans at checkpoints; ReAct decides after each action; hybrids are common ([Atlan comparison](https://atlan.com/know/ai-agent/react-vs-plan-and-execute-agent-architecture/), [Pre-Act](https://arxiv.org/pdf/2505.09970)); agents do not always follow the plans they declare ([arXiv 2609.38108](https://arxiv.org/pdf/2609.38108)). Approval gates: LangGraph pauses a graph at a tool call with `interrupt()` and resumes with approve/edit/reject, which needs persisted graph state ([LangChain HITL docs](https://docs.langchain.com/oss/python/langgraph/add-human-in-the-loop)). Video editors: Descript's Underlord added an automatic review step after each editing turn plus rollback ([Descript changelog](https://feedback.descript.com/changelog), [Underlord help](https://help.descript.com/hc/en-us/articles/36803785502221-Underlord-beta-Your-AI-co-editor-in-Descript)); a practitioner post argues agents should show a preview of the intervals they will remove and then apply exactly that proposal ([HackerNoon, transactional editing interfaces](https://hackernoon.com/designing-transactional-editing-interfaces-for-ai-agents), [Flavio Copes](https://flaviocopes.com/creator-tools-for-agents/)); invideo and ChatCut rely on the editable timeline itself as the review surface ([invideo FAQ](https://invideo.io/faq/can-i-manually-change-edits-made-by-an-ai-editing-agent/)). No shipped video tool found offers per-edit accept/reject.

| Alternative | How it would work | Why it lost (for v1) |
|---|---|---|
| **A. Plan-then-execute** (Claude Code / Cursor style) | Phase 1: the agent gets only read and perception tools and writes a numbered plan; the user edits or approves it. Phase 2: a second run executes the plan with edit tools. | Two model runs per request (our median single run is 10-30 s). The user approves a description, not the result, and the executing run may deviate from the plan. Plans in prose are a poor fit for "which 14 silences": the user wants to see and hear them. Useful later for very large multi-step requests (see open point O3). |
| **B. Step-gated approval** (LangGraph `interrupt` style) | Pause the agent before each edit tool call; the user approves, edits, or rejects each call. | A request makes up to 16 model calls; per-call approval means many interruptions and a paused job that must persist the conversation across requests (our jobs run in-process and are stateless). Approving `remove_ranges` call by call is not meaningful to users. |
| **C. Apply immediately, review after** (today, Descript-style) | Keep applying; improve the "what changed" summary and undo. | Already what we have. Does not let the user hear the result before committing, and loses agent work when the user edits during the run. Kept as the default `"apply"` mode. |
| **D. Per-edit accept/reject inside one proposal** | Show each operation (or each cut range) with a checkbox; apply only the selected ones. | Operations in a group depend on each other (ids created by a split, ripple shifts). Safe only for independent pieces, e.g. the ranges of a single `remove_ranges` call, which are times in the base document. Deferred to a follow-up (O1); the proposal format allows it. |
| **E. Proposal as a branch/copy of the project** | Save the proposal as a hidden project version the user can open and edit. | Needs version branching in persistence and history. Too heavy; the document snapshot in the job result is enough to review. |

## 4. Detailed implementation (sketch, to be completed after the design discussion)

| Where | Change |
|---|---|
| `app/api/schemas.py`, `api/jobs.py` | `AgentRequest.mode: Literal["apply", "propose"] = "apply"`; job input stores it. New `POST /jobs/{job_id}/apply` (agent jobs in propose mode that succeeded; 404 otherwise; 409 `version_conflict`; 409 `proposal_already_applied`) → `{version, document}` like `POST /operations`. |
| `app/jobs/handlers.py` | `run_agent_job`: in propose mode skip `apply_group`; return `proposal = {base_version, operations, created_ids, document_after}`. A small service function (e.g. `services/agent_proposals.apply_proposal`) does the apply with replayed ids and records `applied_version` in the job's result. |
| `app/agent/loop.py`, `prompts/system_v2.md` | A `{mode}` placeholder: in propose mode, "Begin your reply with a short numbered plan of what you did, then your assumptions." Revise prompts include the previous request, reply and operations (bounded). |
| `app/db` | No schema change: proposals live in `jobs.result` (JSON). Possibly a size cap on `document_after` (open point O4). |
| `frontend/src/features/agent/` | Mode switch per §2.1: `agentMode.ts` (pure: `MODES = ['normal', 'plan'] as const`, `nextMode(mode)`, `toRequestMode(mode)` → `apply`/`propose`, `loadMode()`/`saveMode()` over `localStorage`), Shift+Tab in the request box's `onKeyDown`, `ToggleGroup` indicator, `aria-live` announcement, Propose/Send label; proposal card (plan, operation list, Apply / Revise / Discard, Out of date + Re-run). |
| `frontend/src/features/editor/model/` | Store: `openProposal: {jobId, document} \| null`, `previewSource: 'current' \| 'proposed'`. |
| `frontend/src/features/timeline/` | Ghost rendering of `document_after` against the current document (removed ranges hatched, new/changed items outlined). Pure diff helper `diffDocuments(before, after)` with a table test. |
| `frontend/src/features/preview/` | Plays `openProposal.document` when `previewSource === 'proposed'`. No engine change. |
| Tests | Backend: propose mode writes no history and leaves `version`; apply equals the proposed document (ids replayed); stale → 409; double apply → 409; apply-mode unchanged. Frontend: `nextMode` / `toRequestMode` table; Shift+Tab in the request box switches mode and does not move focus, while Shift+Tab elsewhere (e.g. on the Send button) still moves focus backward; Shift+Ctrl/Alt/Meta+Tab is ignored; the stored mode is restored on mount; the request carries `mode: "propose"` in Plan mode; diff helper table; proposal card states; preview switches document. Eval: run `eval_agent.py` cases in propose mode and check `document_after` (same checks), plus "plan present" in the reply. |
| Docs | agent, jobs, api, services AGENTS.md; frontend agent (Shift+Tab is scoped to the request box, never global), timeline, preview, editor AGENTS.md; `open-decisions.md` B5. |

## 5. Acceptance criteria (draft)

- With focus in the agent request box, Shift+Tab switches between Normal and Plan, and the visible mode indicator updates; Shift+Tab anywhere else keeps moving focus backward.
- In Plan mode, an agent request changes nothing in the project or its history until **Apply**.
- After Apply, the project document equals the reviewed `document_after` exactly (same ids), saved as one agent undo group.
- The proposal can be played in the preview and seen on the timeline before applying.
- A proposal made stale by any edit cannot be applied; the user is offered Re-run.
- Revise produces a new proposal that reflects the feedback (eval case: "cut all the silences" → revise "keep the pause before 'okay so'").
- `"apply"` mode behaves exactly as today; existing agent and footage evals do not regress.

## 6. Decisions to discuss

| # | Decision | Recommendation | Source |
|---|---|---|---|
| P9-a | Approach | Dry-run proposals: the agent edits a copy; the user reviews the result and applies it (§2) | *(rec.)* |
| P9-b | Default mode | Keep Normal (`apply`) as the default; Plan is chosen in the agent panel and remembered per browser | *(rec.)* |
| P9-h | Switching modes | Shift+Tab in the agent request box cycles Normal → Plan, as in Claude Code; scoped to that box (not global) because Shift+Tab is the browser's backward-focus key; a clickable Normal / Plan control shows the mode | user, 2026-12-04 (Shift+Tab); scoping and control *(rec.)* |
| P9-c | Where proposals live | In the agent job's `result` JSON; no new table | *(rec.)* |
| P9-d | Stale proposals | Never rebased; 409 and Re-run | *(rec.)* |
| P9-e | Revise | New propose-mode job on the current document with the previous request, plan and operations in the prompt; agent stays stateless | *(rec.)* |
| P9-f | Partial accept | Not in v1 (O1) | *(rec.)* |
| P9-g | Plan text | Required at the start of the reply in propose mode | *(rec.)* |

### Open points

- **O1. Partial accept.** Per-range toggles for a single `remove_ranges` proposal are safe (its ranges are base-document times). General per-operation accept is not. Worth a follow-up plan if users ask for it.
- **O2. Auto-propose.** Should large edits (e.g. more than N cuts, or more than X s removed) default to review even in apply mode?
- **O3. Plan-first for long requests.** For multi-step requests ("make a 60 s highlight reel with titles"), a plan-then-execute phase (alternative A) may still help; revisit when such requests exist.
- **O4. Proposal size.** `document_after` is a full document per proposal; fine for current projects, but cap or drop it after apply if job rows grow.
- **O5. Agent while the user edits.** Propose mode removes the D3 conflict for the *run* (nothing is saved), but the proposal goes stale on any edit. Rebasing proposals that touch disjoint parts of the timeline is possible later.
