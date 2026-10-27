import { render, screen } from '@testing-library/react'
import { MemoryRouter } from 'react-router-dom'
import { describe, expect, it } from 'vitest'
import type { Match } from '@/api/client'
import { MatchResults } from './Results'

const base: Match = {
  id: 1,
  status: 'complete',
  mode: 'practice',
  executor_model: 'qwen3-small',
  task: { id: 1, title: 'Invoice → JSON', category: 'extraction', difficulty: 2, instructions: '', samples: [], hidden_case_count: 2 },
  prompt: 'my prompt',
  prompt_chars: 9,
  final_score: 0.5,
  results: [
    { case_number: 1, input: 'a', expected: '{"x":1}', output: '{"x":1}', score: 1, error: null, latency_ms: 800 },
    { case_number: 2, input: 'b', expected: '{"x":2}', output: null, score: 0, error: 'timeout', latency_ms: 45000 },
  ],
}

const renderMatch = (match: Match) =>
  render(
    <MemoryRouter>
      <MatchResults match={match} />
    </MemoryRouter>,
  )

describe('MatchResults', () => {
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
    const { container } = renderMatch({
      ...base,
      results: [{ ...base.results[0], output: xss, score: 0 }],
    })
    expect(screen.getByText(xss)).toBeInTheDocument()
    expect(container.querySelector('img')).toBeNull()
  })
})
