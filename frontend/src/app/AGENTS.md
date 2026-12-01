# src/app/

## Purpose
Application shell: providers, router, route error page.

## Contents
- `Providers.tsx`: QueryClientProvider, TooltipProvider, Toaster. Accepts a `client` for tests.
- `queryClient.ts`: defaults (no retry on 4xx, no refetch on focus).
- `router.tsx`: `/` → projects; `/projects/:projectId` → editor (lazy-loaded chunk, with a hydrate fallback).
- `RouteError.tsx`: error element for both routes (shows ApiError messages).

## How it fits in
Imported only by `src/main.tsx`. Features never import `app/`.
