import type { Asset } from '@/shared/api/types'

/** Footage index layers in the order the backend builds them (plans/03 §4.10). */
export const LAYERS = ['silences', 'transcript', 'shots', 'captions'] as const

const LAYER_LABELS: Record<(typeof LAYERS)[number], string> = {
  silences: 'Silences',
  transcript: 'Transcript',
  shots: 'Shots',
  captions: 'Captions',
}

export type IndexState = 'indexing' | 'indexed' | 'failed'
type Analysis = Asset['analysis']

/** One state for the whole index: any failure wins, then any work in progress. Ready and
 * skipped (e.g. no audio) both count as done. Missing layers count as pending. */
export function indexState(analysis: Analysis): IndexState {
  const statuses = LAYERS.map((layer) => analysis[layer] ?? 'pending')
  if (statuses.includes('failed')) return 'failed'
  if (statuses.some((status) => status === 'pending' || status === 'running')) return 'indexing'
  return 'indexed'
}

/** "Silences: ready · Transcript: indexing · …" for the badge tooltip. */
export function describeIndex(analysis: Analysis): string {
  return LAYERS.map((layer) => {
    const status = analysis[layer] ?? 'pending'
    const shown = status === 'pending' || status === 'running' ? 'indexing' : status
    return `${LAYER_LABELS[layer]}: ${shown}`
  }).join(' · ')
}
