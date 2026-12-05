import { audioPlan, endMs, sceneAt, type ProjectDocument } from '@editor/compositor'
import { describe, expect, it } from 'vitest'

import type { Asset } from '@/shared/api/types'

import { PlaybackClock } from './clock'
import { driftAction } from './drift'
import { previewInput } from './facts'
import { previewFrame } from './frames'
import { poolPlan } from './pool'
import { stallDecision } from './stall'

const clip = (id: string, assetId: string, start: number, duration: number) => ({
  id,
  asset_id: assetId,
  timeline_start_ms: start,
  source_in_ms: 0,
  source_out_ms: duration,
})

const video = {
  id: 'video',
  kind: 'video',
  hidden: false,
  muted: false,
  name: 'Video',
  locked: false,
  sync_lock: false,
} as const

const doc: ProjectDocument = {
  schema_version: 2,
  settings: { width: 960, height: 540, fps: 60 },
  tracks: [{ ...video, clips: [clip('first', 'asset-1', 0, 1000), clip('second', 'asset-2', 1000, 1000)] }],
}

const facts = {
  has_video: true,
  has_audio: true,
  rate_num: 60,
  rate_den: 1,
  frame_count: 120,
  width: 960,
  height: 540,
}
const asset = (id: string, status: 'ready' | 'pending'): Asset => ({
  id,
  original_filename: id,
  project_id: 'project',
  size_bytes: 1,
  duration_ms: 2000,
  fps: 60,
  width: 960,
  height: 540,
  has_video: true,
  has_audio: true,
  created_at: '',
  analysis: {},
  media: { proxy: status },
  preview_facts: status === 'ready' ? facts : null,
})

describe('preview planning', () => {
  it.each([
    [983, 59, 'first'],
    [992, 60, 'second'],
    [1000, 60, 'second'],
    [1017, 61, 'second'],
  ] as const)('selects one common clip at %i ms', (ms, frame, clipId) => {
    const n = previewFrame(doc, ms)
    const input = previewInput(doc, [asset('asset-1', 'ready'), asset('asset-2', 'ready')], new Set())
    expect(n).toBe(frame)
    expect(sceneAt(input.playableDoc, n, input.facts)).toMatchObject([{ clipId }])
    expect(poolPlan(input.playableDoc, n, ms).slots.find((slot) => slot.active)?.clipId).toBe(clipId)
    const sample = n * 800
    expect(
      audioPlan(input.playableDoc, input.facts).entries.find(
        (entry) => entry.startSample <= sample && sample < entry.startSample + entry.lengthSamples,
      )?.clipId,
    ).toBe(clipId)
  })

  it('omits pending sound without shortening transport', () => {
    const music: ProjectDocument = {
      ...doc,
      tracks: [
        ...doc.tracks,
        { ...video, id: 'audio', name: 'Music', kind: 'audio', clips: [clip('music', 'song', 10000, 5000)] },
      ],
    }
    const input = previewInput(music, [asset('asset-1', 'ready'), asset('song', 'pending')], new Set())
    expect(input.unavailable.get('song')?.status).toBe('preparing')
    expect(input.unavailable.get('asset-2')?.status).toBe('missing')
    expect(audioPlan(input.playableDoc, input.facts).entries.map((entry) => entry.clipId)).toEqual(['first'])
    expect(endMs(music)).toBe(15000)
    expect(previewFrame(music, 15000)).toBe(899)
    expect(poolPlan(input.playableDoc, 700, 11700).slots).toEqual([])
  })

  it('preloads only one upcoming clip per track', () => {
    expect(poolPlan(doc, -1, 0).slots.map((slot) => slot.clipId)).toEqual(['first'])
  })

  it('holds and resumes project time across a stall', () => {
    let now = 200
    const clock = new PlaybackClock(() => now)
    clock.start(1000)
    now = 300
    clock.hold()
    now = 1500
    expect(clock.ms()).toBe(1100)
    clock.resume()
    now = 1550
    expect(clock.ms()).toBe(1150)
  })
})

const track = (id: string, kind: 'video' | 'audio', clips: ReturnType<typeof clip>[]) => ({
  ...video,
  id,
  kind,
  name: id,
  clips,
})

describe('pool plan', () => {
  it('shares one element across a continuous split and keys a discontinuous clip apart', () => {
    const split: ProjectDocument = {
      ...doc,
      tracks: [
        track('v', 'video', [
          clip('left', 'asset-1', 0, 500),
          { ...clip('right', 'asset-1', 500, 500), source_in_ms: 500, source_out_ms: 1000 },
          { ...clip('jump', 'asset-1', 1000, 500), source_in_ms: 3000, source_out_ms: 3500 },
        ]),
      ],
    }
    expect(poolPlan(split, 10, 167).slots.map(({ key, clipId }) => [key, clipId])).toEqual([['left', 'left']])
    expect(poolPlan(split, 40, 667).slots.map(({ key, clipId, active }) => [key, clipId, active])).toEqual([
      ['left', 'right', true],
      ['jump', 'jump', false],
    ])
  })

  it.each([
    [30, ['v1', 'v2', 'v3', 'v4', 'v5', 'v6'], ['v7']],
    [600, [], []],
  ])('at frame %i keeps six of seven stacked layers live and overflows the rest', (n, kept, overflow) => {
    const many: ProjectDocument = {
      ...doc,
      tracks: Array.from({ length: 7 }, (_, i) =>
        track(`t${i + 1}`, 'video', [clip(`v${i + 1}`, `a${i + 1}`, 0, 1000)]),
      ),
    }
    const plan = poolPlan(many, n, (n * 1000) / 60)
    expect(plan.slots.map((slot) => slot.clipId)).toEqual(kept)
    expect([...plan.overflow]).toEqual(overflow)
  })

  it('orders preloads by start frame after active slots, with audio as an audio element', () => {
    const mixed: ProjectDocument = {
      ...doc,
      tracks: [
        track('v', 'video', [clip('now', 'a', 0, 1000), clip('later', 'b', 1500, 500)]),
        track('m', 'audio', [clip('music', 'song', 1200, 1000)]),
      ],
    }
    expect(
      poolPlan(mixed, 30, 500).slots.map(({ clipId, element, active, seekMs }) => [
        clipId,
        element,
        active,
        seekMs,
      ]),
    ).toEqual([
      ['now', 'video', true, 500],
      ['music', 'audio', false, 0],
      ['later', 'video', false, 0],
    ])
  })
})

describe('availability', () => {
  it.each([
    ['before the asset list loads', undefined, 'preparing'],
    ['when the proxy failed', [{ ...asset('asset-2', 'pending'), media: { proxy: 'failed' } }], 'failed'],
    ['when the asset is gone', [], 'missing'],
  ] as const)('marks an upper clip unavailable %s and keeps the lower picture', (_name, upper, status) => {
    const layered: ProjectDocument = {
      ...doc,
      tracks: [
        track('lower', 'video', [clip('base', 'asset-1', 0, 1000)]),
        track('upper', 'video', [clip('top', 'asset-2', 0, 1000)]),
      ],
    }
    const assets = upper === undefined ? undefined : [asset('asset-1', 'ready'), ...upper]
    const input = previewInput(layered, assets as Asset[] | undefined, new Set())
    expect(input.unavailable.get('asset-2')?.status).toBe(status)
    if (assets) expect(sceneAt(input.playableDoc, 10, input.facts)).toMatchObject([{ clipId: 'base' }])
  })

  it('treats a proxy that failed to load in the browser as failed', () => {
    const input = previewInput(
      doc,
      [asset('asset-1', 'ready'), asset('asset-2', 'ready')],
      new Set(['asset-2']),
    )
    expect(input.unavailable.get('asset-2')?.status).toBe('failed')
    expect(Object.keys(input.facts)).toEqual(['asset-1'])
  })
})

describe('drift and stalls', () => {
  it.each([
    [1000, 1000, false, 'ok'],
    [1000, 1100, false, 'ok'],
    [1000, 1101, false, 'reseek'],
    [1000, 850, false, 'reseek'],
    [1000, 0, true, 'hold'],
  ] as const)('expected %i ms, element %i ms, seeking %s -> %s', (expected, element, seeking, action) => {
    expect(driftAction(expected, element, seeking)).toBe(action)
  })

  it.each([
    [[4, 3], null, 0, { hold: false, stalledSinceMs: null }],
    [[4, 2], null, 50, { hold: false, stalledSinceMs: 50 }],
    [[4, 2], 50, 150, { hold: false, stalledSinceMs: 50 }],
    [[4, 2], 50, 151, { hold: true, stalledSinceMs: 50 }],
    [[4, 4], 50, 500, { hold: false, stalledSinceMs: null }],
    [[], 50, 500, { hold: false, stalledSinceMs: null }],
  ])('ready states %j stalled since %s at %i', (states, since, now, decision) => {
    expect(stallDecision(states, since, now)).toEqual(decision)
  })
})

it('honors mute during solo and restores the other tracks when solo clears', () => {
  const layered: ProjectDocument = {
    ...doc,
    tracks: [
      ...doc.tracks,
      { ...video, id: 'upper', muted: true, clips: [clip('upper-clip', 'asset-2', 0, 1000)] },
    ],
  }
  const assets = [asset('asset-1', 'ready'), asset('asset-2', 'ready')]
  const soloed = previewInput(layered, assets, new Set(), ['upper'])
  expect(sceneAt(soloed.playableDoc, 0, soloed.facts)).toMatchObject([{ clipId: 'upper-clip' }])
  expect(audioPlan(soloed.playableDoc, soloed.facts).entries).toEqual([])
  expect(previewFrame(layered, 2000)).toBe(119)

  const cleared = previewInput(layered, assets, new Set(), [])
  expect(sceneAt(cleared.playableDoc, 0, cleared.facts)).toMatchObject([
    { clipId: 'first' },
    { clipId: 'upper-clip' },
  ])
  expect(audioPlan(cleared.playableDoc, cleared.facts).entries.map((entry) => entry.clipId)).toEqual([
    'first',
    'second',
  ])
})
