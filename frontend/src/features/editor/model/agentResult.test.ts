import type { Job, ProposalAgentResult } from '@/shared/api/types'
import { project, asset, s } from '@/test/builders'
import { job } from '@/test/server'

import { agentResultOf, reviewStatus } from './agentResult'

const { doc } = project()
  .clip('c1', asset('a1', s(10)))
  .build()
const proposal = (format: number, base_version = 2) => ({
  format,
  base_version,
  operations: [],
  document_before: doc,
  document_after: doc,
})
const succeeded = (result: Record<string, unknown>, overrides: Partial<Job> = {}): Job =>
  job({ id: 'j1', status: 'succeeded', result: result as Job['result'], ...overrides })

it.each<[string, Job | undefined, string | null]>([
  ['no job yet', undefined, null],
  ['running', job({ id: 'j1', status: 'running' }), null],
  ['an export job', succeeded({ version: 2 }, { kind: 'export' }), null],
  [
    'a result without kind (before plan 09)',
    succeeded({ reply: 'x', operations: [], version: 2 }),
    'applied',
  ],
  ['an applied result', succeeded({ kind: 'applied', reply: 'x', operations: [], version: 2 }), 'applied'],
  ['a format-1 proposal', succeeded({ kind: 'proposal', reply: 'x', proposal: proposal(1) }), 'proposal'],
  ['a no-edit proposal', succeeded({ kind: 'proposal', reply: 'x', proposal: null }), 'proposal'],
  [
    'an unknown proposal format',
    succeeded({ kind: 'proposal', reply: 'x', proposal: proposal(2) }),
    'proposal_unsupported',
  ],
])('agentResultOf: %s', (_, input, kind) => {
  expect(agentResultOf(input)?.kind ?? null).toBe(kind)
})

it('keeps the reply of an unsupported proposal', () => {
  expect(agentResultOf(succeeded({ kind: 'proposal', reply: 'Cut it.', proposal: proposal(9) }))).toEqual({
    kind: 'proposal_unsupported',
    reply: 'Cut it.',
  })
})

const result = (applied_version: number | null): ProposalAgentResult => ({
  kind: 'proposal',
  reply: 'x',
  llm_calls: 1,
  looked_at: [],
  proposal: proposal(1, 3),
  applied_version,
})

it.each<[string, ProposalAgentResult, number, string]>([
  ['same version', result(null), 3, 'current'],
  ['project edited since', result(null), 4, 'out_of_date'],
  ['cache behind the proposal', result(null), 2, 'behind'],
  ['applied, even after later edits', result(4), 9, 'applied'],
])('reviewStatus: %s', (_, input, version, status) => {
  expect(reviewStatus(input, version)).toBe(status)
})
