import { screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'

import { useEditorStore } from '@/features/editor/model'
import { op } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'
import { expectCommitted, renderWithProviders } from '@/test/render'
import { fakeBackend } from '@/test/server'

import { Inspector } from './Inspector'

function setup() {
  const { doc, assets } = project()
    .clip('c1', asset('a1', s(15)))
    .text('t1', 'Intro', { at: 0, dur: s(3) })
    .build()
  const backend = fakeBackend(doc, assets)
  renderWithProviders(<Inspector projectId="p1" />)
  return backend
}

it('commits a time field once, on blur, snapped to a frame', async () => {
  const backend = setup()
  useEditorStore.getState().select({ kind: 'clip', id: 'c1' })
  const field = await screen.findByLabelText('Source out')
  await userEvent.clear(field)
  await userEvent.type(field, '10.009')
  expect(backend.committed).toEqual([])
  await userEvent.tab()
  await expectCommitted(backend, [op('trim_clip', { clip_id: 'c1', source_out_ms: 10017, ripple: true })])
  expect(backend.committed).toHaveLength(1)
})

it('rejects unparseable times without committing', async () => {
  const backend = setup()
  useEditorStore.getState().select({ kind: 'clip', id: 'c1' })
  const field = await screen.findByLabelText('Timeline start')
  await userEvent.clear(field)
  await userEvent.type(field, 'soon{Enter}')
  expect(field).toHaveAttribute('aria-invalid', 'true')
  expect(backend.committed).toEqual([])
})

it('edits text content on blur', async () => {
  const backend = setup()
  useEditorStore.getState().select({ kind: 'text', id: 't1' })
  const content = await screen.findByLabelText('Content')
  await userEvent.clear(content)
  await userEvent.type(content, 'Welcome')
  await userEvent.tab()
  await expectCommitted(backend, [op('update_text', { text_id: 't1', text: 'Welcome' })])
})

it('shows project settings when nothing is selected', async () => {
  setup()
  expect(await screen.findByText('1920×1080')).toBeInTheDocument()
  expect(screen.getByText('60 fps')).toBeInTheDocument()
})
