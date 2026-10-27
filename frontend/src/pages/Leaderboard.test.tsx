import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { render, screen, within } from '@testing-library/react'
import { MemoryRouter } from 'react-router-dom'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { api } from '@/api/client'
import { RatingChart } from '@/components/RatingChart'
import { HistoryPage } from './History'
import { LeaderboardPage } from './Leaderboard'

const wrap = (ui: React.ReactNode) =>
  render(
    <QueryClientProvider client={new QueryClient({ defaultOptions: { queries: { retry: false } } })}>
      <MemoryRouter>{ui}</MemoryRouter>
    </QueryClientProvider>,
  )

const row = (rank: number, username: string, rating: number) => ({
  rank,
  username,
  rating,
  games_played: 6,
  wins: 4,
  draws: 1,
  losses: 1,
})

describe('LeaderboardPage', () => {
  afterEach(() => vi.restoreAllMocks())

  it('ranks players and slots bots in as unranked reference lines', async () => {
    vi.spyOn(api, 'leaderboard').mockResolvedValue({
      players: [row(1, 'alice', 1450), row(2, 'bob', 1210)],
      bots: [
        { username: 'bot_bronze', rating: 1000, level: 'bronze' },
        { username: 'bot_silver', rating: 1200, level: 'silver' },
        { username: 'bot_gold', rating: 1400, level: 'gold' },
      ],
      next_cursor: null,
      min_games: 5,
    })
    wrap(<LeaderboardPage />)
    const rows = (await screen.findAllByRole('row')).slice(1).map((r) => within(r).getAllByRole('cell')[1].textContent)
    expect(rows).toEqual(['alice', 'bot_gold bot', 'bob', 'bot_silver bot', 'bot_bronze bot'])
  })

  it('says so when nobody qualifies yet', async () => {
    vi.spyOn(api, 'leaderboard').mockResolvedValue({ players: [], bots: [], next_cursor: null, min_games: 5 })
    wrap(<LeaderboardPage />)
    expect(await screen.findByText(/nobody has played 5 ranked games yet/i)).toBeInTheDocument()
  })
})

describe('RatingChart', () => {
  it('summarises the series for screen readers and keeps a data table', () => {
    render(
      <RatingChart
        start={1200}
        points={[
          { match_id: 3, rating: 1220, at: '2026-10-27T12:00:00Z' },
          { match_id: 5, rating: 1205, at: '2026-10-27T12:10:00Z' },
        ]}
      />,
    )
    expect(screen.getByRole('img', { name: 'Rating from 1200 to 1205 over 2 rated matches' })).toBeInTheDocument()
    expect(within(screen.getByRole('table')).getAllByRole('row')).toHaveLength(3)
  })
})

describe('HistoryPage', () => {
  afterEach(() => vi.restoreAllMocks())

  it('lists matches with the rating change signed', async () => {
    vi.spyOn(api, 'myMatches').mockResolvedValue([
      {
        id: 9,
        mode: 'ranked',
        status: 'complete',
        task_title: 'Address → JSON',
        started_at: '2026-10-27T12:00:00Z',
        result: 'win',
        final_score: 1,
        elo_delta: 10,
        opponent: 'bot_silver',
        opponent_is_bot: true,
      },
    ])
    wrap(<HistoryPage />)
    expect(await screen.findByText('+10')).toBeInTheDocument()
    expect(screen.getByText('Ranked')).toBeInTheDocument()
  })
})

describe('LeaderboardPage (new deployment)', () => {
  afterEach(() => vi.restoreAllMocks())

  it('still shows the bots as reference lines when nobody qualifies yet', async () => {
    vi.spyOn(api, 'leaderboard').mockResolvedValue({
      players: [],
      bots: [{ username: 'bot_silver', rating: 1200, level: 'silver' }],
      next_cursor: null,
      min_games: 5,
    })
    wrap(<LeaderboardPage />)
    expect(await screen.findByText(/nobody has played 5 ranked games yet/i)).toBeInTheDocument()
    expect(screen.getByText('bot_silver')).toBeInTheDocument()
  })
})
