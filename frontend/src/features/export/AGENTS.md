# src/features/export/

## Purpose
Export the project to MP4 and download it.

## Contents
- `ExportDialog.tsx`: start an export job, progress bar from `job.progress`, download link, recent exports (`GET /projects/{id}/jobs`). Disabled with a tooltip for empty projects. Always exports the saved project; while an agent review is open the description says so (plan 09).

The export dialog lists blocked assets from readiness errors and explains renderer connection and media failures.
