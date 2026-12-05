# src/shared/

## Purpose
Code with no feature knowledge: API access, domain types, utilities, hooks, and the shadcn UI kit.

## Contents
- `api/client.ts`: openapi-fetch client, `ApiError`, `unwrap()`, `assetFileUrl()`, `assetProxyUrl()`, `exportDownloadUrl()`. The only network access besides `api/upload.ts`.
- `api/upload.ts`: XHR upload with progress (fetch has no upload progress).
- `api/types.ts`: domain types re-exported from the generated schema; `op()` builder; document helpers (`videoClips` = main track, `textItems` = default (topmost) overlay track, `clipEnd`, `documentDuration` over all tracks, `isTrackShownOnTimeline` (the one rule for which tracks the A4 timeline draws, shared by `videoClips`/`textItems` and plan 09's changes list), agent result types (`AppliedAgentResult`, `ProposalAgentResult`, `Proposal`, `AgentMode`), …). Document v2 (plans/07-a1) with audio tracks and `Asset.has_video` (plans/07-a2); the UI shows only those two tracks until step A5 (audio tracks are ignored by the UI).
- `api/queryKeys.ts`: every TanStack Query key, including the global upload rules. `api/types.ts` re-exports `UploadRules`.
- `api/schema.d.ts`: **generated** (`npm run gen:api`), never edit. Last regenerated for A2 (audio tracks, `has_video`, `/capabilities`).
- `lib/time.ts`: `Ms`, frame maths mirroring the backend renderer (`frameAt`, `snapToFrame`, `minDuration`), `formatTime`/`formatShort`/`parseTime`.
- `lib/describe.ts`: human-readable operation summaries (agent panel, history).
- `lib/utils.ts`: `cn()`.
- `hooks/useHotkeys.ts`: global shortcuts (`mod` = ⌘/Ctrl), ignored while typing, in dialogs, and on focused sliders (`isTyping`, tested), so a slider's own arrow keys never also step frames.
- `hooks/useElementSize.ts`: ResizeObserver size.
- `ui/`: **generated** shadcn components (radix-nova). Avoid hand edits; the one intentional edit is `sonner.tsx` using a fixed dark theme (no next-themes).

## How it fits in
Everything may import `shared/`; `shared/` imports nothing from `features/` or `app/` (lint-enforced).
