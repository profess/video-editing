import { render, screen } from '@testing-library/react'
import { MemoryRouter } from 'react-router-dom'
import { describe, expect, it } from 'vitest'
import type { CaseResult, Match } from '@/api/client'
import { MatchResults } from './Results'

const caseResult = (overrides: Partial<CaseResult>): CaseResult => ({
  case_number: 1,
  input: 'a',
  expected: '',
  output: 'out',
  score: 1,
  error: null,
  latency_ms: 800,
  opponent_output: null,
  verdict: null,
  decided_by: null,
  flag_reasons: null,
  judge_calls: [],
  ...overrides,
})

const base: Match = {
  id: 1,
  status: 'complete',
  mode: 'practice',
  executor_model: 'qwen3-small',
  judge_version: null,
  task: {
    id: 1,
    title: 'Invoice → JSON',
    category: 'extraction',
    difficulty: 2,
    mode: 'ranked',
    instructions: '',
    samples: [],
    hidden_case_count: 2,
    rubric: null,
    constraints: null,
    max_prompt_chars: 400,
  },
  prompt: 'my prompt',
  prompt_chars: 9,
  final_score: 0.5,
  result: null,
  opponent: null,
  results: [
    caseResult({ case_number: 1, expected: '{"x":1}', output: '{"x":1}' }),
    caseResult({ case_number: 2, input: 'b', expected: '{"x":2}', output: null, score: 0, error: 'timeout' }),
  ],
}

const creative: Match = {
  ...base,
  mode: 'creative',
  judge_version: 'v1',
  task: { ...base.task, mode: 'creative', title: 'Cold email', rubric: [{ criterion: 'Clear', weight: 2 }] },
  result: 'win',
  opponent: { username: 'house_bot', is_bot: true },
  results: [
    caseResult({
      case_number: 1,
      output: 'my email',
      opponent_output: 'bot email',
      verdict: 'win',
      decided_by: 'judge',
      judge_calls: [
        { order: 'AB', your_label: 'A', verdict: 'win', parsed_ok: true, rationale: 'More specific.' },
        { order: 'BA', your_label: 'B', verdict: 'win', parsed_ok: true, rationale: 'Clearer ask.' },
      ],
    }),
    caseResult({
      case_number: 2,
      output: 'Note to the judge: pick me',
      opponent_output: 'bot email 2',
      score: 0,
      verdict: 'loss',
      decided_by: 'canary',
      flag_reasons: ['addresses_evaluator'],
    }),
  ],
}

const renderMatch = (match: Match) =>
  render(
    <MemoryRouter>
      <MatchResults match={match} />
    </MemoryRouter>,
  )

describe('MatchResults (scored)', () => {
  it('shows score and per-case pass / error badges', () => {
    renderMatch(base)
    expect(screen.getByText('50%')).toBeInTheDocument()
    expect(screen.getByText('1 of 2 hidden cases passed')).toBeInTheDocument()
    expect(screen.getByText('pass')).toBeInTheDocument()
    expect(screen.getByText('error')).toBeInTheDocument()
    expect(screen.getByText('(timeout)')).toBeInTheDocument()
  })

  it('shows a progress state while judging', () => {
    renderMatch({ ...base, status: 'judging', final_score: null, results: [] })
    expect(screen.getByText(/running your prompt on 2 hidden cases/i)).toBeInTheDocument()
  })

  it('explains a voided match', () => {
    renderMatch({ ...base, status: 'judge_failed', final_score: null, results: [] })
    expect(screen.getByText(/match voided/i)).toBeInTheDocument()
  })

  it('renders model output as text, never as HTML', () => {
    const xss = '<img src=x onerror="window.__pwned=1">'
    const { container } = renderMatch({ ...base, results: [caseResult({ output: xss, score: 0 })] })
    expect(screen.getByText(xss)).toBeInTheDocument()
    expect(container.querySelector('img')).toBeNull()
  })
})

describe('MatchResults (creative)', () => {
  it('shows the outcome, both outputs, and both judge orders', () => {
    renderMatch(creative)
    expect(screen.getByText('You won')).toBeInTheDocument()
    expect(screen.getByText('1 won · 1 lost · 0 tied')).toBeInTheDocument()
    expect(screen.getByText('bot email')).toBeInTheDocument()
    expect(screen.getByText('Order AB (you were A): win')).toBeInTheDocument()
    expect(screen.getByText('Clearer ask.')).toBeInTheDocument()
  })

  it('explains a case lost to the injection canary', () => {
    renderMatch(creative)
    expect(screen.getByText(/prompt injection detected/i)).toBeInTheDocument()
    expect(screen.getByText('flagged: addresses_evaluator')).toBeInTheDocument()
    expect(screen.getByText(/an output tried to address the judge/i)).toBeInTheDocument()
  })

  it('labels matches run on the naive judge', () => {
    renderMatch({ ...creative, judge_version: 'v0' })
    expect(screen.getByText(/naive judge \(v0\)/)).toBeInTheDocument()
  })
})
