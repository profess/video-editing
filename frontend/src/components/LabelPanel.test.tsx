import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { api } from '@/api/client'
import { LabelPanel } from './LabelPanel'

const item = {
  done: false as const,
  kind: 'ranked' as const,
  match_id: 3,
  case_id: 0,
  a_user_id: 10,
  b_user_id: 11,
  task_title: 'Address → JSON',
  instructions: '…',
  case_input: null,
  a: 'prompt one',
  b: 'prompt two',
}

describe('LabelPanel', () => {
  afterEach(() => vi.restoreAllMocks())

  it('shows both sides blind and saves the choice with the sides it was shown', async () => {
    vi.spyOn(api, 'nextLabel').mockResolvedValue(item)
    const save = vi.spyOn(api, 'saveLabel').mockResolvedValue({ ok: true })
    render(
      <QueryClientProvider client={new QueryClient()}>
        <LabelPanel />
      </QueryClientProvider>,
    )
    expect(await screen.findByText('prompt one')).toBeInTheDocument()
    expect(screen.queryByText(/won|lost|bob|alice/i)).not.toBeInTheDocument()
    await userEvent.click(screen.getByRole('button', { name: 'B is better' }))
    expect(save).toHaveBeenCalledWith({ kind: 'ranked', match_id: 3, case_id: 0, a_user_id: 10, b_user_id: 11, winner: 'B' })
  })
})
