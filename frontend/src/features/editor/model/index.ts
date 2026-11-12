/**
 * The editor's shared model, importable by every editor feature (timeline, preview, agent…).
 * Kept separate from `@/features/editor` (the page) so features never import the page and
 * no import cycle can form.
 */
export { type DragPreview, type Selection, useEditorStore } from './store'
export { reportEditError, useEditProject, useProject, useProjectDocument, useUndoRedo } from './project'
export { useAssets } from './assets'
export { isJobActive, useJob, useProjectJobs } from './jobs'
