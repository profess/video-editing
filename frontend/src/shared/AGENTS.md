# src/shared/

## Purpose
Code with no feature knowledge: API access, domain types, utilities, hooks, and the shadcn UI kit.

## Contents
- `api/client.ts`: openapi-fetch client, `ApiError`, `unwrap()`, `assetFileUrl()`, `assetProxyUrl()`, `exportDownloadUrl()`. The only network access besides `api/upload.ts`.
- `api/upload.ts`: XHR upload with progress (fetch has no upload progress).
- `api/types.ts`: generated domain types, typed operation builder, timeline row order, clip/text timing helpers, and typed agent results.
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
