import { validateRequest } from '../src/validate'

const facts = { rate_num: 30, rate_den: 1, frame_count: 60, width: 1920, height: 1080, has_video: true, has_audio: true }
const clip = (id: string, asset: string) => ({ id, asset_id: asset, timeline_start_ms: 0, source_in_ms: 0, source_out_ms: 2000 })

function request(overrides: Record<string, unknown> = {}, tracks?: unknown[]) {
  return {
    document: {
      schema_version: 2,
      settings: { width: 1920, height: 1080, fps: 30 },
      tracks: tracks ?? [{ id: 'v', name: 'Main', locked: false, sync_lock: true, kind: 'video', clips: [clip('c1', 'a1')] }],
    },
    assets: { a1: { ...facts, video_url: 'http://b/v', audio_url: 'http://b/a' } },
    output: { upload_url: 'http://b/out' },
    ...overrides,
  }
}

it('accepts a valid request', () => {
  expect(validateRequest(request(), 600_000).ok).toBe(true)
})

it.each([
  ['not an object', 'x', 'invalid_request'],
  ['missing asset facts', request({ assets: {} }), 'invalid_request'],
  ['video asset without a url', request({ assets: { a1: { ...facts } } }), 'invalid_request'],
  ['zero frame count', request({ assets: { a1: { ...facts, frame_count: 0, video_url: 'u' } } }), 'invalid_request'],
  ['no upload url', request({ output: {} }), 'invalid_request'],
  ['empty project', request({}, [{ id: 'v', name: 'Main', locked: false, sync_lock: true, kind: 'video', clips: [] }]), 'invalid_request'],
  [
    'audio clip without an audio url',
    request({ assets: { m: { ...facts, has_video: false } } }, [
      { id: 'v', name: 'Main', locked: false, sync_lock: true, kind: 'video', clips: [] },
      { id: 'au', name: 'Audio', locked: false, sync_lock: true, kind: 'audio', clips: [clip('m1', 'm')] },
    ]),
    'invalid_request',
  ],
])('rejects %s', (_name, body, code) => {
  const result = validateRequest(body, 600_000)
  expect(result.ok).toBe(false)
  if (!result.ok) expect(result.code).toBe(code)
})

it('rejects projects over the length cap', () => {
  const result = validateRequest(request(), 1000)
  expect(result).toMatchObject({ ok: false, code: 'too_long' })
})
