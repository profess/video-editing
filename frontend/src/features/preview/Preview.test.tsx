/**
 * The preview stage (spec 07-a4 §4.6): one labelled canvas, availability status beside it, and no
 * media elements while paused (paused frames come from the decoder, not a `<video>`).
 */
import { screen } from '@testing-library/react'
import { vi } from 'vitest'

import { asset, audioAsset, project, s } from '@/test/builders'
import { renderWithProviders } from '@/test/render'
import { fakeBackend } from '@/test/server'

import { Preview } from './Preview'

const FACTS = {
  has_video: true,
  has_audio: true,
  rate_num: 30,
  rate_den: 1,
  frame_count: 150,
  width: 1920,
  height: 1080,
}

it('draws on one canvas and names each unavailable proxy beside it', async () => {
  const ready = asset('ready', s(5), { preview_facts: FACTS })
  const pending = asset('pending', s(5), { media: { proxy: 'pending', intermediate: 'pending' } })
  const failed = audioAsset('song', s(5), { media: { proxy: 'failed', intermediate: 'failed' } })
  const { doc } = project().clip('c1', ready).clip('c2', pending).clip('c3', failed).build()
  fakeBackend(doc, [ready, pending, failed])
  vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null) // jsdom has no 2D canvas

  const { container } = renderWithProviders(<Preview projectId="p1" />)

  expect(await screen.findByLabelText('Preview')).toBeInstanceOf(HTMLCanvasElement)
  expect(await screen.findByText('pending.mp4: Preparing preview…')).toBeVisible()
  expect(screen.getByText('song.m4a: Preview failed')).toBeVisible()
  expect(screen.queryByText(/ready\.mp4:/)).toBeNull()
  expect(screen.getByText('0:00.000 / 0:15.000')).toBeVisible() // unavailable clips keep their time
  expect(container.querySelector('video, audio')).toBeNull()
})
