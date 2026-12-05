/**
 * The editor's shared model, importable by every editor feature (timeline, preview, agent…).
 * Kept separate from `@/features/editor` (the page) so features never import the page and
 * no import cycle can form.
 */
export { type DragPreview, type ReviewView, type Selection, useEditorStore } from './store'
export {
  reportEditError,
  useEditProject,
  useProject,
  useProjectDocument,
  useUndoRedo,
  VIEW_ONLY_MESSAGE,
} from './project'
export { useAssets } from './assets'
export { isJobActive, useJob, useProjectJobs } from './jobs'
export { useUploadRules } from './uploadRules'
export {
  agentResultOf,
  reviewableProposal,
  reviewStatus,
  SUPPORTED_PROPOSAL_FORMATS,
  type AgentResultView,
  type ReviewableProposal,
  type ReviewStatus,
} from './agentResult'
export { diffDocuments, type ChangeKind, type DocumentChange } from './diffDocuments'
export {
  closeAppliedReview,
  settleOnDocument,
  useApplyProposal,
  useDisplayedDocument,
  useDisplayedSourceSync,
  useIsProposedView,
  type ApplyOutcome,
} from './review'
