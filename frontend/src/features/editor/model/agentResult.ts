/**
 * Reading agent job results (plan 09 §4.1, P9-j). The generated `Job.result` type is
 * `AppliedAgentResult | ProposalAgentResult | Record<string, unknown> | null`, which a `kind`
 * check alone does not narrow, so every reader goes through `agentResultOf`.
 */
import type { AppliedAgentResult, Job, Proposal, ProposalAgentResult } from '@/shared/api/types'

/** Proposal formats this client can review. Changes in the same commit as the server's
 * `SUPPORTED_PROPOSAL_FORMATS` (backend `app/agent/results.py`). */
export const SUPPORTED_PROPOSAL_FORMATS: readonly number[] = [1]

export type UnsupportedProposal = { kind: 'proposal_unsupported'; reply: string }
export type AgentResultView = AppliedAgentResult | ProposalAgentResult | UnsupportedProposal

/**
 * The result of a succeeded agent job, or null (not an agent job, or no result yet).
 * Results without `kind` (written before plan 09) read as `applied`. A non-null proposal of a
 * format this client can't review reads as `proposal_unsupported`; a `proposal: null` result
 * stays `proposal` (reply only, no review card).
 */
export function agentResultOf(job: Job | undefined): AgentResultView | null {
  if (!job || job.kind !== 'agent' || job.status !== 'succeeded' || !job.result) return null
  const raw = job.result as Record<string, unknown>
  if (raw.kind === 'proposal') {
    const proposal = raw.proposal as { format?: unknown } | null | undefined
    if (proposal != null && !SUPPORTED_PROPOSAL_FORMATS.includes(proposal.format as number)) {
      return { kind: 'proposal_unsupported', reply: String(raw.reply ?? '') }
    }
    return raw as unknown as ProposalAgentResult
  }
  if (raw.kind === undefined || raw.kind === 'applied') {
    return { ...(raw as unknown as AppliedAgentResult), kind: 'applied' }
  }
  return null
}

/** A proposal result with something to review (non-null proposal of a supported format). */
export type ReviewableProposal = ProposalAgentResult & { proposal: Proposal }

export function reviewableProposal(job: Job | undefined): ReviewableProposal | null {
  const result = agentResultOf(job)
  return result?.kind === 'proposal' && result.proposal ? (result as ReviewableProposal) : null
}

export type ReviewStatus = 'applied' | 'out_of_date' | 'behind' | 'current'

/**
 * Where a proposal stands against the cached saved project (plan 09 §4.3): `behind` means the
 * cache is older than the proposal's base (refetch before deciding), `out_of_date` means the
 * project changed since the proposal was made.
 */
export function reviewStatus(result: ProposalAgentResult, projectVersion: number): ReviewStatus | null {
  if (!result.proposal) return null
  if (result.applied_version != null) return 'applied'
  if (projectVersion > result.proposal.base_version) return 'out_of_date'
  if (projectVersion < result.proposal.base_version) return 'behind'
  return 'current'
}
