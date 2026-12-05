import path from 'node:path'
import { readFileSync, rmSync, writeFileSync } from 'node:fs'

import { frameAt, sceneAt } from '@editor/compositor'
import { expect, test, type Page, type Locator, type APIResponse } from '@playwright/test'

import type { Asset, Operation, Project } from '../src/shared/api/types'

import { FIXTURE_DIRECTORY, inBackend } from './global-setup'

async function data<T>(response: APIResponse): Promise<T> {
  expect(response.ok(), await response.text()).toBe(true)
  return (await response.json()) as T
}

async function project(page: Page, fps: number) {
  return data<Project>(
    await page.request.post('/api/projects', {
      data: { name: `preview e2e ${Date.now()}`, width: 640, height: 360, fps },
    }),
  )
}

async function readyAsset(page: Page, id: string, filename: string) {
  const url = `/api/projects/${id}/assets`
  const created = await data<Asset>(
    await page.request.post(url, {
      multipart: {
        file: {
          name: filename,
          mimeType: filename.endsWith('.m4a') ? 'audio/mp4' : 'video/mp4',
          buffer: readFileSync(path.join(FIXTURE_DIRECTORY, filename)),
        },
      },
    }),
  )
  await expect
    .poll(
      async () => {
        const asset = await data<Asset>(await page.request.get(`/api/assets/${created.id}`))
        return asset.preview_facts !== null && asset.media.intermediate === 'ready'
      },
      { timeout: 25_000 },
    )
    .toBe(true)
  return data<Asset>(await page.request.get(`/api/assets/${created.id}`))
}

async function edit(page: Page, p: Project, operations: Operation[]) {
  const result = await data<Pick<Project, 'version' | 'document'>>(
    await page.request.post(`/api/projects/${p.id}/operations`, {
      data: { base_version: p.version, operations },
    }),
  )
  return { ...p, ...result }
}

function addClip(
  asset: Asset,
  timeline_start_ms: number,
  source_out_ms: number,
  track_id?: string,
): Operation {
  return { op: 'add_clip', params: { asset_id: asset.id, timeline_start_ms, source_out_ms, track_id } }
}

const stage = (page: Page) => page.getByLabel('Preview', { exact: true })

async function bars(canvas: Locator): Promise<number> {
  return canvas.evaluate((element: HTMLCanvasElement) => {
    const ctx = element.getContext('2d')!
    let number = 0
    for (let i = 0; i < 16; i++) {
      number =
        number * 2 +
        Number(
          ctx.getImageData(Math.floor(((i + 0.5) * element.width) / 16), Math.floor(element.height / 4), 1, 1)
            .data[0]! >= 128,
        )
    }
    return number
  })
}

async function proxyFile(page: Page, asset: Asset, filename: string): Promise<string> {
  const response = await page.request.get(`/api/assets/${asset.id}/proxy`)
  expect(response.ok()).toBe(true)
  const file = path.join(FIXTURE_DIRECTORY, filename)
  writeFileSync(file, await response.body())
  return file
}

function normalizedNumbers(filename: string): number[] {
  const bytes = inBackend(
    [
      'ffmpeg',
      '-v',
      'error',
      '-i',
      `/data/e2e/${filename}`,
      '-vf',
      'scale=32:4:flags=neighbor,format=gray',
      '-f',
      'rawvideo',
      '-',
    ],
    true,
  )
  const width = 32
  const height = 4
  return Array.from({ length: bytes.length / (width * height) }, (_, frame) => {
    let number = 0
    for (let bit = 0; bit < 16; bit++) {
      number = number * 2 + Number(bytes[frame * width * height + width + bit * 2 + 1]! >= 128)
    }
    return number
  })
}

for (const fixture of ['numbered-30', 'numbered-2997', 'numbered-vfr']) {
  test(`paused and scrubbed frames agree with the normalized ${fixture} proxy`, async ({ page }) => {
    const p = await project(page, 30)
    const reference = `oracle-${p.id}.mp4`
    try {
      const asset = await readyAsset(page, p.id, `${fixture}.mp4`)
      await proxyFile(page, asset, reference)
      const numbers = normalizedNumbers(reference)
      expect(numbers.length).toBe(asset.preview_facts?.frame_count)
      const added = await edit(page, p, [addClip(asset, 0, 2000)])
      const whole = added.document.tracks.find((track) => track.kind === 'video')!.clips[0]!
      // A cut at 1,000 ms: the right half's source frames are segment-relative (DECISIONS 018).
      const updated = await edit(page, added, [
        { op: 'split_clip', params: { clip_id: whole.id, at_ms: 1000 } },
      ])
      await page.goto(`/projects/${p.id}`)
      // The preview publishes frames before the asset list arrives (the clip counts as preparing
      // and draws black), so wait for the list (the library shares its query) before reading bars.
      await expect(page.getByLabel(`Asset ${fixture}.mp4`)).toBeVisible()
      const canvas = stage(page)
      const facts = { [asset.id]: asset.preview_facts! }
      await expect(canvas).toHaveAttribute('data-frame', '0')
      await expect.poll(() => bars(canvas)).toBe(numbers[0])
      const seekTimes: number[] = []
      for (const ms of [350, 1000, 1550]) {
        const seekStart = performance.now()
        await page.getByLabel('Timeline ruler').click({ position: { x: ms / 25, y: 10 } })
        const position = Number(
          await page.getByRole('slider', { name: 'Playhead' }).getAttribute('aria-valuenow'),
        )
        const n = frameAt(position, 30)
        const layer = sceneAt(updated.document, n, facts)[0]
        if (layer?.kind !== 'video') throw new Error('Expected a picture at the test position')
        await expect(canvas).toHaveAttribute('data-frame', String(n))
        seekTimes.push(performance.now() - seekStart)
        expect(await bars(canvas)).toBe(numbers[layer.sourceFrame])
      }
      const median = seekTimes.toSorted((a, b) => a - b)[1]!
      const expectFrame = async (n: number) => {
        const layer = sceneAt(updated.document, n, facts)[0]
        if (layer?.kind !== 'video') throw new Error(`Expected a picture at frame ${n}`)
        await expect(canvas).toHaveAttribute('data-frame', String(n))
        expect(await bars(canvas)).toBe(numbers[layer.sourceFrame])
      }
      // Both sides of the cut: frame 30 starts the right half, frame 29 ends the left half.
      await page.getByLabel('Timeline ruler').click({ position: { x: 1000 / 25, y: 10 } })
      await expectFrame(30)
      await page.getByRole('button', { name: 'Previous frame' }).click()
      await expectFrame(29)
      if (fixture === 'numbered-30') {
        // Plan 05 scrubbing (V3): the drawn frame follows the drag and is exact on release.
        const head = page.getByRole('slider', { name: 'Playhead' })
        const box = (await head.boundingBox())!
        const [x, y] = [box.x + box.width / 2, box.y + box.height / 2]
        await page.mouse.move(x, y)
        await page.mouse.down()
        await page.mouse.move(x + 12, y, { steps: 3 })
        await expect(canvas).not.toHaveAttribute('data-frame', '29')
        const during = Number(await canvas.getAttribute('data-frame'))
        await page.mouse.move(x + 24, y, { steps: 3 })
        await expect(canvas).not.toHaveAttribute('data-frame', String(during))
        await page.mouse.up()
        const released = frameAt(Number(await head.getAttribute('aria-valuenow')), 30)
        await expectFrame(released)
      }
      test.info().annotations.push({ type: 'warm paused seek median (ms)', description: String(median) })
      expect(median).toBeLessThanOrEqual(150)
      await page.getByRole('button', { name: 'Go to end' }).click()
      await expect(canvas).toHaveAttribute('data-frame', '59')
      const final = sceneAt(updated.document, 59, facts)[0]
      if (final?.kind !== 'video') throw new Error('Expected a picture in the last frame')
      expect(await bars(canvas)).toBe(numbers[final.sourceFrame])
    } finally {
      rmSync(path.join(FIXTURE_DIRECTORY, reference), { force: true })
      await page.request.delete(`/api/projects/${p.id}`)
    }
  })
}

test('a pending audio proxy leaves ready picture and the original transport available', async ({ page }) => {
  await page.addInitScript(() => {
    const gains: GainNode[] = []
    const createGain = AudioContext.prototype.createGain
    AudioContext.prototype.createGain = function (this: AudioContext) {
      const node = createGain.call(this)
      gains.push(node)
      return node
    }
    Object.defineProperty(window, 'previewTestGains', { value: gains })
  })
  const gainValues = () =>
    page.evaluate(() => {
      const gains = (window as Window & { previewTestGains: GainNode[] }).previewTestGains
      return gains.map((gain) => gain.gain.value)
    })
  const p = await project(page, 30)
  try {
    const picture = await readyAsset(page, p.id, 'numbered-30.mp4')
    const audio = await readyAsset(page, p.id, 'preview-music.m4a')
    const layered = await edit(page, p, [{ op: 'add_track', params: { kind: 'audio', name: 'Music' } }])
    const track = layered.document.tracks.find((item) => item.kind === 'audio')!
    await edit(page, layered, [addClip(picture, 0, 5000), addClip(audio, 10000, 5000, track.id)])
    let ready = false
    await page.route(`**/api/projects/${p.id}/assets`, async (route) => {
      const response = await route.fetch()
      const assets = (await response.json()) as Asset[]
      await route.fulfill({
        response,
        json: assets.map((asset) =>
          asset.id === audio.id && !ready
            ? { ...asset, media: { ...asset.media, proxy: 'pending' }, preview_facts: null }
            : asset,
        ),
      })
    })
    await page.goto(`/projects/${p.id}`)
    await expect(page.getByText('preview-music.m4a: Preparing preview…')).toBeVisible()
    await expect(stage(page)).toHaveAttribute('data-frame', '0')
    await page.getByRole('button', { name: 'Play', exact: true }).click()
    await expect.poll(async () => Number(await stage(page).getAttribute('data-frame'))).toBeGreaterThan(10)
    await page.getByRole('slider', { name: 'Playhead' }).press('End')
    await expect(page.getByRole('slider', { name: 'Playhead' })).toHaveAttribute('aria-valuenow', '15000')
    await expect(page.getByRole('button', { name: 'Play', exact: true })).toBeVisible()
    await page.getByLabel('Timeline ruler').click({ position: { x: 440, y: 10 } })
    await page.getByRole('button', { name: 'Play', exact: true }).click()
    ready = true
    await expect(page.getByText('preview-music.m4a: Preparing preview…')).toHaveCount(0)
    const media = page.locator('audio')
    await expect(media).toHaveCount(1)
    await expect
      .poll(() => media.evaluate((element: HTMLAudioElement) => element.currentTime))
      .toBeGreaterThan(1)
    expect((await gainValues())[0]).toBe(1)
    expect((await gainValues()).at(-1)).toBe(1)
    await page.getByRole('button', { name: 'Pause', exact: true }).click()
    expect((await gainValues())[0]).toBe(0)
    expect((await gainValues()).at(-1)).toBe(0)
  } finally {
    await page.request.delete(`/api/projects/${p.id}`)
  }
})

test('upper video, exposed lower picture, and text match the compositor export', async ({ page }) => {
  const p = await project(page, 30)
  const filename = `parity-${p.id}.mp4`
  try {
    const lower = await readyAsset(page, p.id, 'numbered-30.mp4')
    const upper = await readyAsset(page, p.id, 'preview-blue.mp4')
    const tracks = await edit(page, p, [{ op: 'add_track', params: { kind: 'video', name: 'Upper' } }])
    const upperTrack = tracks.document.tracks.find((track) => track.name === 'Upper')!
    const updated = await edit(page, tracks, [
      addClip(lower, 0, 1000),
      addClip(upper, 0, 1000, upperTrack.id),
      {
        op: 'add_text',
        params: {
          text: 'A4',
          timeline_start_ms: 0,
          duration_ms: 1000,
          style: { font_size: 56, position: 'bottom', color: '#FFFF00', background: true },
        },
      },
    ])
    await page.goto(`/projects/${p.id}`)
    const canvas = stage(page)
    await expect(canvas).toHaveAttribute('data-frame', '0')
    const readPixels = () =>
      canvas.evaluate((element: HTMLCanvasElement) => {
        const context = element.getContext('2d')!
        return [0.1, 0.5].map((x) =>
          Array.from(
            context
              .getImageData(Math.floor(element.width * x), Math.floor(element.height * 0.25), 1, 1)
              .data.slice(0, 3),
          ),
        )
      })
    await expect.poll(async () => (await readPixels())[1]![2]).toBeGreaterThan(200)
    const titleCoverage = () =>
      canvas.evaluate((element: HTMLCanvasElement) => {
        const y = Math.floor(element.height * 0.65)
        const pixels = element.getContext('2d')!.getImageData(0, y, element.width, element.height - y).data
        let count = 0
        for (let i = 0; i < pixels.length; i += 4) {
          if (pixels[i]! > 180 && pixels[i + 1]! > 180 && pixels[i + 2]! < 100) count++
        }
        return count / (element.width * element.height)
      })
    await expect.poll(titleCoverage).toBeGreaterThan(0.001)
    const previewTitle = await titleCoverage()
    const pixels = await readPixels()
    const job = await data<{ job_id: string }>(
      await page.request.post(`/api/projects/${p.id}/exports`, {
        data: { base_version: updated.version },
      }),
    )
    await expect
      .poll(
        async () => {
          const result = await data<{ status: string; error?: unknown }>(
            await page.request.get(`/api/jobs/${job.job_id}`),
          )
          if (result.status === 'failed') throw new Error(JSON.stringify(result.error))
          return result.status
        },
        { timeout: 60_000 },
      )
      .toBe('succeeded')
    const output = await page.request.get(`/api/jobs/${job.job_id}/output`)
    expect(output.ok()).toBe(true)
    writeFileSync(path.join(FIXTURE_DIRECTORY, filename), await output.body())
    const rgb = inBackend(
      [
        'ffmpeg',
        '-v',
        'error',
        '-i',
        `/data/e2e/${filename}`,
        '-frames:v',
        '1',
        '-pix_fmt',
        'rgb24',
        '-f',
        'rawvideo',
        '-',
      ],
      true,
    )
    let exportTitle = 0
    for (let i = Math.floor(360 * 0.65) * 640 * 3; i < rgb.length; i += 3) {
      if (rgb[i]! > 180 && rgb[i + 1]! > 180 && rgb[i + 2]! < 100) exportTitle++
    }
    expect(exportTitle).toBeGreaterThan(0)
    expect(Math.abs(previewTitle - exportTitle / (640 * 360))).toBeLessThan(0.003)
    for (const [i, x] of [0.1, 0.5].entries()) {
      const offset = (90 * 640 + Math.floor(640 * x)) * 3
      pixels[i]!.forEach((value, channel) =>
        expect(Math.abs(value - rgb[offset + channel]!)).toBeLessThanOrEqual(16),
      )
    }
  } finally {
    rmSync(path.join(FIXTURE_DIRECTORY, filename), { force: true })
    await page.request.delete(`/api/projects/${p.id}`)
  }
})

test('two-layer playback presents the expected 60 fps pictures', async ({ page }) => {
  const p = await project(page, 60)
  try {
    const asset = await readyAsset(page, p.id, 'numbered-60.mp4')
    const layered = await edit(page, p, [{ op: 'add_track', params: { kind: 'video', name: 'Upper' } }])
    const top = layered.document.tracks.find((track) => track.name === 'Upper')!
    await edit(page, layered, [addClip(asset, 0, 4000), addClip(asset, 0, 4000, top.id)])
    await page.goto(`/projects/${p.id}`)
    const canvas = stage(page)
    await expect(canvas).toHaveAttribute('data-frame', '0')
    await page.getByRole('button', { name: 'Play', exact: true }).click()
    const samples = await canvas.evaluate(
      (element: HTMLCanvasElement) =>
        new Promise<{ frame: number; picture: number }[]>((resolve) => {
          const context = element.getContext('2d')!
          const frames = new Map<number, number>()
          const started = performance.now()
          function sample() {
            const frame = Number(element.dataset.frame)
            if (frame >= 60 && frame < 180 && !frames.has(frame)) {
              const row = context.getImageData(0, Math.floor(element.height / 4), element.width, 1).data
              let picture = 0
              for (let i = 0; i < 16; i++) {
                picture = picture * 2 + Number(row[Math.floor(((i + 0.5) * element.width) / 16) * 4]! >= 128)
              }
              frames.set(frame, picture)
            }
            if (frame >= 180 || performance.now() - started > 8000) {
              resolve([...frames].map(([frameNumber, picture]) => ({ frame: frameNumber, picture })))
            } else requestAnimationFrame(sample)
          }
          requestAnimationFrame(sample)
        }),
    )
    const coverage =
      new Set(samples.map(({ picture }) => picture).filter((n) => n >= 60 && n < 180)).size / 120
    const drift = samples.map(({ frame, picture }) => Math.abs(frame - picture)).toSorted((a, b) => a - b)
    const median = drift[Math.floor(drift.length / 2)]
    test.info().annotations.push({
      type: 'playback measurement',
      description: `coverage ${coverage}; median drift ${median}`,
    })
    expect(coverage).toBeGreaterThanOrEqual(0.9)
    expect(median).toBeLessThanOrEqual(1)
  } finally {
    await page.request.delete(`/api/projects/${p.id}`)
  }
})
