import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { render, screen, waitFor } from '@testing-library/react'
import { MemoryRouter, Route, Routes } from 'react-router-dom'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { api } from '@/api/client'
import { QueuePage } from './Queue'

function renderQueue() {
  const client = new QueryClient({ defaultOptions: { queries: { retry: false } } })
  return render(
    <QueryClientProvider client={client}>
      <MemoryRouter initialEntries={['/queue']}>
        <Routes>
          <Route path="/queue" element={<QueuePage />} />
          <Route path="/play/:id" element={<p>playing</p>} />
        </Routes>
      </MemoryRouter>
    </QueryClientProvider>,
  )
}

const waiting = { queued: true, waited_s: 3.2, window: 100, bot_in_s: 4.8, match_id: null }

describe('QueuePage', () => {
  afterEach(() => vi.restoreAllMocks())

  it('joins once and shows how long until a bot is offered', async () => {
    const join = vi.spyOn(api, 'joinQueue').mockResolvedValue(waiting)
    vi.spyOn(api, 'pollQueue').mockResolvedValue(waiting)
    renderQueue()
    expect(await screen.findByText(/searching for 3s · rating window ±100 · a bot joins in 5s/i)).toBeInTheDocument()
    expect(join).toHaveBeenCalledOnce()
  })

  it('goes to the match as soon as the matchmaker pairs you', async () => {
    vi.spyOn(api, 'joinQueue').mockResolvedValue(waiting)
    vi.spyOn(api, 'pollQueue').mockResolvedValue({ ...waiting, queued: false, match_id: 42 })
    renderQueue()
    await waitFor(() => expect(screen.getByText('playing')).toBeInTheDocument())
  })
})
