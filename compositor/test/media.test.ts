/// <reference types="node" />
import { readFileSync } from 'node:fs'

import { afterEach, expect, it, vi } from 'vitest'

import { demuxRanged, demuxWhole, keyframeAtOrBefore } from '../src/media'

const bytes = readFileSync(new URL('./fixtures/tiny.mp4', import.meta.url))
const serve = vi.fn(async (_url: unknown, options?: RequestInit) => {
  const range = new Headers(options?.headers).get('Range')
  if (!range) return new Response(bytes)
  const [, first, last] = /^bytes=(\d+)-(\d+)$/.exec(range)!
  const start = Number(first)
  const end = Math.min(Number(last) + 1, bytes.length)
  return new Response(bytes.subarray(start, end), {
    status: 206,
    headers: { 'Content-Range': `bytes ${start}-${end - 1}/${bytes.length}` },
  })
})

afterEach(() => vi.unstubAllGlobals())

it('reads the same sample table from a prefix and from the whole MP4', async () => {
  vi.stubGlobal('fetch', serve)
  const ranged = await demuxRanged('asset')
  const whole = await demuxWhole('asset')
  expect(ranged.samples).toEqual(whole.samples)
  expect(ranged.samples).toHaveLength(10)
  expect(keyframeAtOrBefore(ranged.samples, 490_000)).toBe(0)
  expect(keyframeAtOrBefore(ranged.samples, 500_000)).toBe(5)
  vi.stubGlobal('EncodedVideoChunk', class {
    readonly init: EncodedVideoChunkInit
    constructor(init: EncodedVideoChunkInit) { this.init = init }
  })
  expect(await ranged.chunks(3, 7)).toEqual(await whole.chunks(3, 7))
  const end = ranged.samples[6]!
  expect(serve).toHaveBeenLastCalledWith('asset', expect.objectContaining({
    headers: { Range: `bytes=${ranged.samples[3]!.offset}-${end.offset + end.size - 1}` },
  }))
})

it('rejects an unbounded reply to a bounded range request', async () => {
  await expect(demuxRanged('asset', async () => new Response(bytes))).rejects.toMatchObject({
    code: 'media_unavailable',
  })
})

it('reports an interrupted range fetch as unavailable media', async () => {
  const fetchRange = vi.fn<typeof fetch>().mockImplementationOnce(serve).mockRejectedValueOnce(new Error('connection closed'))
  const track = await demuxRanged('asset', fetchRange)
  await expect(track.chunks(3, 7)).rejects.toMatchObject({ code: 'media_unavailable' })
})
