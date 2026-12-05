import { ApiError } from '@/shared/api/client'

/** Plain-language explanations of agent job and request failure codes (backend plan §7.2, plan 09). */
export function agentErrorMessage(code: string | undefined): string {
  switch (code) {
    case 'version_conflict':
      return 'The project was edited while the agent was working, so nothing was saved. Try again.'
    case 'timeout':
      return 'The agent took too long and stopped. Nothing was changed. Try a simpler request.'
    case 'step_limit':
      return 'The agent could not finish within its step limit. Nothing was changed.'
    case 'llm_error':
      return 'The language model could not be reached. Nothing was changed.'
    case 'interrupted':
      return 'The server restarted while the agent was working. Nothing was changed.'
    case 'proposal_too_large':
      return 'The proposal is too large to review. Nothing was changed. Try a smaller request.'
    case 'proposal_unsupported':
      return 'This proposal was made by an older version of the app and can’t be applied. Re-run it.'
    case 'proposal_replay_failed':
      return 'This proposal can’t be applied. Nothing was changed. Re-run it.'
    case 'revise_not_allowed':
      return 'The earlier proposal was applied; send a new request instead.'
    default:
      return 'The agent failed. Nothing was changed.'
  }
}

/** The toast for a rejected agent request (submit, Revise, Re-run, Retry). */
export function agentRequestErrorMessage(error: unknown): string {
  if (error instanceof ApiError && error.code === 'revise_not_allowed') return agentErrorMessage(error.code)
  return error instanceof Error ? error.message : 'The request failed'
}
