# src/features/export/

## Purpose
Export the project to MP4 and download it.

## Contents
- `ExportDialog.tsx`: start an export job, progress bar from `job.progress`, download link, recent exports (`GET /projects/{id}/jobs`). Disabled with a tooltip for empty projects.
