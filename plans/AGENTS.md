# plans/ — rules for humans and agents

This folder holds the design for Prompt Arena. Read [00-high-level-plan.md](00-high-level-plan.md) first: it has the locked decisions table (D1…), and that table **overrides** any other text in any plan.

## Layout

```text
plans/
  AGENTS.md                this file
  00-high-level-plan.md    pitch, architecture, decisions table, index of every plan
  NN-topic.md              active plans: not started, in progress, or partly done
  completed/NN-topic.md    plans that are fully implemented
  results/<name>-YYYY-MM-DD.md   measured results (evals, probes, bake-offs), never edited after the run
```

## Rules

1. **Plans before code.** Don't implement a feature that has no plan. If the work needs a design change, update the plan first (or in the same change), then build.
2. **Numbers are permanent.** A plan keeps its `NN` forever: never renumber, never reuse a number. A new plan gets the next free number, which is currently `18`.
3. **One topic per plan.** Each plan opens with a `Parent:` line linking `00`, then the plans it depends on. Cite other plans by number (`07`, `16` §5) and link them with relative paths.
4. **Decisions go in `00`.**
   - Anything that changes scope, the stack, or game rules becomes a new row in the `00` decisions table (`D12`, …), with the tradeoff accepted.
   - Unresolved questions are marked `OPEN` inline and listed in `00`'s "Still open" line.
   - When a decision is made, add the decision row and strike through or replace the `OPEN` marker. Don't delete the reasoning.
5. **Status blocks.** When work on a plan starts or lands, add a quote block under the title:

   ```markdown
   > **Status YYYY-MM-DD: implemented** (what shipped). Deviations from this plan:
   > - what changed and why
   > Not yet: what's left, with the plan that will cover it
   ```

   Record deviations honestly. The plan text stays as the original design, and the status block says how reality differs.
6. **When to move a plan to `completed/`.**
   - Move it when everything in it is built, tested, and merged, or when the leftover items are explicitly handed to another plan in its status block.
   - A plan with real "Not yet" items stays active. For example, `13` still has T4, T7, T9 and T12 open.
   - When you move a file:
     - fix every link to it (`grep -rn "NN-topic" ..`);
     - fix the links inside it so they point to `../`;
     - leave its number and filename unchanged.
7. **Acceptance criteria are checkboxes.** Tick `- [x]` only after verifying the item in the running app or tests, and note the evidence in parentheses (for example "measured 1.6–3.1s", "API test").
8. **Results are evidence.** Every number quoted in a plan or the README must come from a file in `results/` or from a test. Name result files with the date of the run. Re-running means writing a new file, not overwriting the old one. State the sample size and any caveats inside the file.
9. **Never put secrets in plans.** That covers API keys, tokens, and passwords other than throwaway demo accounts. The NRP key lives only in `.env`, which is gitignored.
10. **Keep `00`'s index current.** Every plan, active or completed, is linked from the "Low-level plans" line in `00` with its correct path.
11. **Write for a cold reader.** Assume the reader has no conversation history:
    - use concrete numbers, endpoints, table names, and test descriptions over prose;
    - explain any abbreviation the first time it appears in a plan.

## Current state (2026-10-27, after the M3 build)

Built and verified on `user/mseelige/poc`, not merged yet. Per rule 6, plans move to `completed/` once merged.

| Plan | State |
| --- | --- |
| [01 M2 slice](completed/01-m2-vertical-slice.md) | completed. One box is still unticked: CI hasn't been confirmed green on GitLab. |
| [12 Creative judge](completed/12-creative-mode-judge.md) | completed |
| 02, 03, 04, 05, 07, 08, 09, 10, 11, 13 | implemented. Each has a status block listing its deviations and anything left. |
| [06 Task generation](06-task-generation-pipeline.md) | implemented. Live runs are in `results/generation-2026-10-27.md`. |
| [14 Evaluation](14-evaluation.md) | harness and blind labeling built. E4–E6 need human labels and E9 needs real human games. |
| [15 Testing/CI/deploy](15-testing-ci-deploy.md) | CI, Compose smoke test, and the prod override are built. Running it on the UMD VM needs access. A Playwright suite in CI is not built. |
| [16 M3 live battle](16-m3-live-battle.md) | steps 0–6 done. Step 7 has everything except the Playwright suite in CI. |
| [17 Ranked task bank](17-ranked-task-bank.md) | implemented, with 6/10 tasks playable. The human 5:00 timing check is still open. |
