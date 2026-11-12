import { QueryClient } from '@tanstack/react-query'
import { render, waitFor, type RenderResult } from '@testing-library/react'
import type { ReactElement } from 'react'
import { MemoryRouter } from 'react-router'
import { expect } from 'vitest'

import { Providers } from '@/app/Providers'
import type { Operation } from '@/shared/api/types'

import type { FakeBackend } from './server'

export function renderWithProviders(ui: ReactElement): RenderResult & { queryClient: QueryClient } {
  const queryClient = new QueryClient({ defaultOptions: { queries: { retry: false, staleTime: Infinity } } })
  const result = render(
    <Providers client={queryClient}>
      <MemoryRouter>{ui}</MemoryRouter>
    </Providers>,
  )
  return { ...result, queryClient }
}

/** Domain assertion: the last committed group equals `operations` (waits for it to arrive). */
export async function expectCommitted(backend: FakeBackend, operations: Operation[]): Promise<void> {
  await waitFor(() => expect(backend.committed.at(-1)).toEqual(operations))
}
