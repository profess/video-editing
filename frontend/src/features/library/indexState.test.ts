import type { Asset } from '@/shared/api/types'

import { describeIndex, indexState, type IndexState } from './indexState'

type Analysis = Asset['analysis']
const all = (status: Analysis[string]): Analysis => ({
  silences: status,
  transcript: status,
  shots: status,
  captions: status,
})

it.each<[string, Analysis, IndexState]>([
  ['all ready', all('ready'), 'indexed'],
  ['skipped counts as done', { ...all('ready'), silences: 'skipped', transcript: 'skipped' }, 'indexed'],
  ['one layer running', { ...all('ready'), captions: 'running' }, 'indexing'],
  ['nothing started yet', all('pending'), 'indexing'],
  ['a missing layer is pending', { silences: 'ready', shots: 'ready', captions: 'ready' }, 'indexing'],
  ['a failure wins over work in progress', { ...all('running'), transcript: 'failed' }, 'failed'],
])('%s', (_, analysis, expected) => {
  expect(indexState(analysis)).toBe(expected)
})

it('describes every layer for the tooltip', () => {
  expect(describeIndex({ ...all('ready'), transcript: 'running', captions: 'failed' })).toBe(
    'Silences: ready · Transcript: indexing · Shots: ready · Captions: failed',
  )
})
